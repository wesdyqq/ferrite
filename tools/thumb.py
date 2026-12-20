"""Lower a restricted Rattle MIR unit to LLVM IR. No source parsing or host ABI."""

from pathlib import Path
import re
import sys


class Reader:
    def __init__(self, data):
        self.data = memoryview(data)

    def take(self, n):
        if len(self.data) < n:
            raise ValueError("truncated MIR")
        part, self.data = self.data[:n], self.data[n:]
        return bytes(part)

    def number(self, size=1):
        return int.from_bytes(self.take(size), "little")

    def index(self):
        first = self.number()
        return self.number(4) if first == 255 else first

    def expect(self, data):
        if self.take(len(data)) != data:
            raise ValueError(f"unsupported MIR layout, expected {data!r}")

    def end(self):
        if self.data:
            raise ValueError(f"{len(self.data)} unconsumed MIR bytes")

    def sequence(self):
        # compiler/mir/src/raw.rt: count + 1 and byte length, or a single zero.
        n = self.index()
        if not n:
            return 0, Reader(b"")
        return n - 1, Reader(self.take(self.number(4)))

    def ty(self):
        tag = self.number()
        if tag == 6:
            self.expect(b"\x02")
            return "i32"
        if tag in (0, 1, 2, 4, 5):
            # The frontend reserves scratch locals, including pointers. Never
            # lower these host-specific types, even when their size looks right.
            return "i1" if tag == 1 else None
        raise ValueError(f"unsupported MIR type {tag}")

    def types(self):
        n, data = self.sequence()
        types = [data.ty() for _ in range(n)]
        data.end()
        return types


class Function:
    def __init__(self, name, data):
        data.expect(b"\0\0")  # no generics
        args = data.types()
        if any(t != "i32" for t in args) or data.ty() != "i32":
            raise ValueError("only u32 parameters and return values supported")
        self.types = args + data.types()
        data.expect(b"\0")  # Entry::Start
        params = ", ".join(f"i32 %a{i}" for i in range(len(args)))
        self.lines = [f"define i32 @{name}({params}) minsize nounwind {{"]
        for i, ty in enumerate(self.types):
            if ty:
                self.emit(f"%p{i} = alloca {ty}")
            if i < len(args):
                self.emit(f"store i32 %a{i}, ptr %p{i}")
        if not self.body(data):
            raise ValueError("missing return")
        data.end()
        self.lines.append("}")

    def emit(self, line):
        self.lines.append("  " + line)

    def temp(self, expr):
        name = f"%v{len(self.lines)}"
        self.emit(f"{name} = {expr}")
        return name

    def operand(self, data, ty):
        tag = data.number()
        if tag == 0:
            i = data.index()
            if self.types[i] == ty:
                return self.temp(f"load {ty}, ptr %p{i}")
        elif tag == 1 and data.ty() == ty:
            value = data.number(8)
            if value < (1 << int(ty[1:])):
                return str(value)
        raise ValueError(f"invalid operand for {ty}")

    def assign(self, data):
        i, tag = data.index(), data.number()
        ty = self.types[i]
        if tag == 0 and ty:
            value = self.operand(data, ty)
        elif tag == 2 and ty == "i32":
            op = data.number()
            if op not in (0, 1, 2) or data.number() != 0 or data.ty() != "i32":
                raise ValueError(f"unsupported u32 operation {op}")
            a, b = self.operand(data, "i32"), self.operand(data, "i32")
            value = self.temp(f"{('add', 'sub', 'mul')[op]} i32 {a}, {b}")
        elif tag == 2 and ty == "i1":
            op = data.number()
            if not 21 <= op <= 26 or data.ty() != "i32":
                raise ValueError(f"unsupported comparison {op}")
            pred = ("eq", "ne", "ult", "ule", "ugt", "uge")[op - 21]
            a, b = self.operand(data, "i32"), self.operand(data, "i32")
            value = self.temp(f"icmp {pred} i32 {a}, {b}")
        else:
            raise ValueError(f"unsupported rvalue {tag} for {ty}")
        self.emit(f"store {ty} {value}, ptr %p{i}")

    def body(self, stream):
        n, data = stream.sequence()
        returned = False
        for _ in range(n):
            if returned:
                raise ValueError("statement after terminator")
            tag = data.number()
            if tag == 0:
                self.assign(data)
            elif tag == 8:
                cond = self.operand(data, "i1")
                k = len(self.lines)
                self.emit(f"br i1 {cond}, label %yes{k}, label %no{k}")
                returned = True
                for branch in ("yes", "no"):
                    self.lines.append(f"{branch}{k}:")
                    if not self.body(data):
                        self.emit(f"br label %join{k}")
                        returned = False
                if not returned:
                    self.lines.append(f"join{k}:")
            elif tag == 13:
                self.emit("ret i32 " + self.operand(data, "i32"))
                returned = True
            else:
                raise ValueError(f"unsupported statement {tag}")
        data.end()
        return returned


def lower(raw):
    # Pin the compiler wire version and default limits. Consume only fresh
    # output from `rattle mir`, never user-supplied serialized units.
    unit = Reader(raw)
    unit.expect(b"rattle 178810e5606b0129 mir\n\n" + bytes(9))
    unit.take(8)  # header checksum
    unit.expect((128).to_bytes(4, "little"))
    unit.take(8)  # limits checksum
    count = unit.number()
    if not 0 < count < 128:
        raise ValueError("expected 1..127 functions")
    lines = ['target triple = "thumbv7m-none-eabi"']
    for _ in range(count):
        unit.take(8)  # item id
        name = unit.take(unit.number()).decode("ascii")
        if not re.fullmatch(r"ferrite::[A-Za-z_][A-Za-z_0-9]*", name):
            raise ValueError(f"unsupported symbol {name}")
        fn = Function(name.split("::")[1], Reader(unit.take(unit.number(4))))
        lines.extend(fn.lines)
    unit.expect(b"\0\0")  # no declarations or foreign functions
    unit.take(8)  # unit checksum
    unit.end()
    return "\n".join(lines) + "\n"


if __name__ == "__main__":
    Path(sys.argv[2]).write_text(lower(Path(sys.argv[1]).read_bytes()))
