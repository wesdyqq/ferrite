"""Lower a proved Rattle crate's MIR to LLVM IR for Cortex-M3 or the SDL host.

Rattle proves its goals against MIR's semantics, and its own verified backend only
targets x86-64 Linux. This translator is the trusted step between that MIR and LLVM.
It accepts a small, explicit subset and refuses everything else:

* scalars (bool, 8..64-bit integers, usize/isize at the target's pointer width),
  pointers, fixed arrays behind pointers, and the core slice and range structs;
* assignments, stores, loads and address computation through array elements,
  slice elements (`further`) and struct fields;
* `block`, `loop`, `exit`, `cond`, `switch`, `return`, `with_storage`;
* calls to the crate's own functions and to monomorphic instances of core functions
  whose bodies are themselves in this subset.

Strict MIR arithmetic is undefined on overflow, so a proved crate never overflows there;
it lowers to `nsw`/`nuw`/`exact` flags. Wrapping arithmetic lowers to plain LLVM arithmetic.
A strict shift's amount is below the width, so it lowers directly. Slices are passed to C as
a pointer and a length. Exported symbols are `rt_NAME`.
"""

from pathlib import Path
import re
import sys

WIRE = b"rattle 178810e5606b0129 mir\n\n"
INT = ["u8", "u16", "u32", "u64", "u128", "i8", "i16", "i32", "i64", "i128"]
WIDTH = {"u8": 8, "u16": 16, "u32": 32, "u64": 64, "i8": 8, "i16": 16, "i32": 32, "i64": 64}
MODE = ["strict", "wrapping", "saturating", "any_nan"]
BIN = ["add", "sub", "mul", "div", "rem", "min", "max", "minimum", "maximum", "copysign", "and",
       "or", "xor", "nand", "shl", "shr", "rotl", "rotr", "pdep", "pext", "clmul",
       "eq", "ne", "lt", "le", "gt", "ge", "cmp3"]
BIN_MODE = {0, 1, 2, 3, 4, 5, 6, 7, 8, 14, 15}
UN = ["neg", "not", "abs", "clz", "ctz", "popcount", "bswap", "bitreverse", "isnan",
      "canonical", "sqrt", "towhole"]

# Core items that the subset names by layout. Their ids are checked against their names.
SLICES = {"core::slice::RefSlice", "core::slice::MutSlice"}
RANGE = "core::ops::range::Range"


class Refused(ValueError):
    pass


class R:
    def __init__(self, b):
        self.b, self.i = bytes(b), 0

    def take(self, n):
        if self.i + n > len(self.b):
            raise Refused("truncated MIR")
        v = self.b[self.i:self.i + n]
        self.i += n
        return v

    def byte(self):
        return self.take(1)[0]

    def le(self, n):
        return int.from_bytes(self.take(n), "little")

    def u32(self):
        f = self.byte()
        return self.le(4) if f == 255 else f

    def u64(self):
        return self.le(8)

    def u128(self):
        t = self.byte()
        if t == 0:
            return self.u32()
        if t == 1:
            return self.u64()
        if t == 2:
            lo = self.u64()
            return lo + (self.u64() << 64)
        raise Refused("u128 tag")

    def end(self):
        if self.i != len(self.b):
            raise Refused(f"{len(self.b) - self.i} unconsumed bytes")

    def list(self, f):
        n = self.u32()
        if n == 0:
            return []
        sub = R(self.take(self.le(4)))
        out = [f(sub) for _ in range(n - 1)]
        sub.end()
        return out


# ---- MIR decoding, following compiler/mir/src (derive(Pack) tag order).

def ty(r):
    t = r.byte()
    if t == 0: return ("unit",)
    if t == 1: return ("bool",)
    if t == 2: return ("int", "usize")
    if t == 3: return ("int", "isize")
    if t in (4, 5): return ("ptr",)
    if t == 6:
        k = r.byte()
        if INT[k] in ("u128", "i128"):
            raise Refused("128-bit integers")
        return ("int", INT[k])
    if t in (7, 8): return ("float",)
    if t == 9: return ("term", r.u32())
    raise Refused(f"type tag {t}")


def term(r):
    t = r.byte()
    if t == 0: return ("Type", ty(r))
    if t == 1: return ("FixedArray", ty(r), r.u64())
    if t == 2: return ("FixedSimd", ty(r), r.u32())
    if t == 3: return ("MaybeUninit", ty(r))
    if t == 4: return ("Named", r.u64(), r.list(R.u32))
    if t == 5: return ("Const", r.u64())
    if t == 6: return ("Array", r.u32(), r.u32())
    if t == 7: return ("Simd", r.u32(), r.u32())
    if t == 8: return ("Impl", r.u64(), r.list(R.u32))
    if t == 9: return ("Part", r.u32(), r.u32())
    if t == 10: return ("Apply", r.u32(), r.list(R.u32))
    raise Refused(f"term tag {t}")


def operand(r):
    t = r.byte()
    if t == 0: return ("local", r.u32())
    if t == 1: return ("const", ty(r), r.u64())
    if t == 2: return ("const", ty(r), r.u128())
    raise Refused(f"operand tag {t}")


def projection(r):
    t = r.byte()
    if t == 0: return ("field", r.u32(), r.u32())
    if t == 1: return ("element", operand(r))
    if t == 2: return ("further", operand(r))
    if t == 3: return ("unaligned",)
    raise Refused(f"projection tag {t}")


def place(r):
    return (operand(r), ty(r), r.list(projection))


def generic_arg(r):
    t = r.byte()
    if t == 0: return ("known", r.u32())
    raise Refused("generic arguments from tables")


def funref(r):
    t = r.byte()
    if t == 0: return (r.u64(), r.list(generic_arg))
    raise Refused("method, indirect or C calls")


def unop(r):
    t = r.byte()
    if t in (2, 10): return (UN[t], MODE[r.byte()])
    if t == 11: raise Refused("to_whole")
    return (UN[t], None)


def binop(r):
    t = r.byte()
    if t in BIN_MODE: return (BIN[t], MODE[r.byte()])
    return (BIN[t], None)


def rvalue(r):
    t = r.byte()
    if t == 0: return ("op", operand(r))
    if t == 1: return ("unary", unop(r), ty(r), operand(r))
    if t == 2: return ("binary", binop(r), ty(r), operand(r), operand(r))
    if t == 4: return ("cast", ty(r), ty(r), operand(r))
    if t == 5: return ("trunc", ty(r), ty(r), operand(r))
    if t == 10: return ("construct", ty(r), r.u32(), r.list(operand))
    if t == 11: return ("extract", operand(r), r.u32(), r.u32())
    if t == 13: return ("load", place(r))
    if t == 14: return ("address", place(r))
    if t == 20: return ("const_value", r.u32())
    if t == 25: return ("static", r.u64())
    raise Refused(f"rvalue tag {t}")


def body(r):
    return r.list(statement)


def arm(r):
    return (r.list(R.u128), body(r))


def statement(r):
    t = r.byte()
    if t == 0: return ("assign", r.u32(), rvalue(r))
    if t == 1: return ("store", place(r), operand(r))
    if t == 4: return ("call", r.u32(), funref(r), r.list(operand))
    if t == 6: return ("storage", r.u32(), ty(r), body(r))
    if t == 8: return ("cond", operand(r), body(r), body(r))
    if t == 9: return ("switch", operand(r), r.list(arm), body(r))
    if t == 10: return ("block", body(r))
    if t == 11: return ("loop", body(r))
    if t == 12: return ("exit", r.u32())
    if t == 13: return ("return", operand(r))
    if t == 14: return ("label", r.u32())
    if t == 15: return ("abort", r.byte())
    if t == 16: return ("unreachable",)
    raise Refused(f"statement tag {t}")


def function(r):
    params = r.u32()
    terms = r.list(term)
    fn = dict(generics=(params, terms), params=r.list(ty), result=ty(r), vars=r.list(ty))
    if r.byte() != 0:
        raise Refused("coroutine entry")
    fn["body"] = body(r)
    r.end()
    return fn


def constant(r):
    t = r.byte()
    if t == 0:
        return ("scalar", ty(r), r.u128())
    if t == 1:
        cty, variant = ty(r), r.u32()
        n = r.u32()
        if n == 0:
            return ("aggregate", cty, variant, [])
        sub = R(r.take(r.le(4)))
        if n == 1:
            return ("bytes", cty, sub.b)
        items = [constant(sub) for _ in range(n - 1)]
        sub.end()
        return ("aggregate", cty, variant, items)
    raise Refused(f"constant tag {t}")


def declaration(r):
    t = r.byte()
    if t != 3:
        return None
    sid, terms, sty, init = r.u64(), r.list(term), ty(r), constant(r)
    writable = r.byte()
    r.end()
    return dict(id=sid, terms=terms, ty=sty, init=init, writable=writable)


def read_unit(raw):
    if not raw.startswith(WIRE):
        raise Refused("not a MIR unit of the pinned compiler")
    r = R(raw[len(WIRE):])
    r.take(9)
    r.take(8)
    if r.le(4) != 128:
        raise Refused("unexpected type depth limit")
    r.take(8)
    functions, declarations, names = {}, {}, {}
    for _ in range(r.u32()):
        iid, name = r.u64(), r.take(r.byte()).decode()
        functions[iid] = (name, r.take(r.le(4)))
        names[iid] = name
    for _ in range(r.u32()):
        iid, name = r.u64(), r.take(r.byte()).decode()
        declarations[iid] = (name, r.take(r.le(4)))
        names[iid] = name
    return functions, declarations, names


# ---- Lowering.

class Module:
    def __init__(self, crate, core, pointer_bits, triple):
        self.word = f"i{pointer_bits}"
        self.bits = pointer_bits
        self.triple = triple
        self.crate_fns, self.crate_decls, names = read_unit(crate)
        self.core_fns, self.core_decls, core_names = read_unit(core)
        self.names = {**core_names, **names}
        self.lines = [f'target triple = "{triple}"']
        self.done = {}
        self.queue = []
        self.statics = {}

    def resolve(self, t, terms):
        """A MIR type with terms resolved, as ('int', k) / ('ptr',) / ('slice', elem) / ..."""
        if t[0] != "term":
            if t[0] == "int" and t[1] in ("usize", "isize"):
                return ("int", ("u" if t[1] == "usize" else "i") + str(self.bits))
            if t[0] == "float":
                raise Refused("floats")
            return t
        if t[1] >= len(terms):
            raise Refused("term out of range")
        return self.term_type(terms[t[1]], terms)

    def term_type(self, tm, terms):
        kind = tm[0]
        if kind == "Type":
            return self.resolve(tm[1], terms)
        if kind == "Resolved":
            return tm[1]
        if kind == "FixedArray":
            return ("array", self.resolve(tm[1], terms), tm[2])
        if kind == "Array":
            length = terms[tm[2]]
            if length[0] != "Const":
                raise Refused("array length")
            return ("array", self.term_type(terms[tm[1]], terms), length[1])
        if kind == "Named":
            name = self.names.get(tm[1], "")
            if name in SLICES and len(tm[2]) == 1:
                return ("slice", self.term_type(terms[tm[2][0]], terms))
            if name == RANGE and len(tm[2]) == 1:
                return ("range", self.term_type(terms[tm[2][0]], terms))
            raise Refused(f"type {name or hex(tm[1])}")
        raise Refused(f"term {kind}")

    def ll(self, t):
        k = t[0]
        if k == "int":
            return f"i{WIDTH[t[1]]}"
        if k == "bool":
            return "i1"
        if k == "ptr":
            return "ptr"
        if k == "unit":
            return None
        if k == "array":
            return f"[{t[2]} x {self.ll(t[1])}]"
        if k in ("slice", "range"):
            inner = "ptr" if k == "slice" else self.ll(t[1])
            return f"{{ {inner}, {self.word} }}"
        raise Refused(f"type {t}")

    def instance(self, fid, args):
        key = (fid, tuple(args))
        if key in self.done:
            return self.done[key]
        source = self.crate_fns.get(fid) or self.core_fns.get(fid)
        if not source:
            raise Refused(f"no body for {self.names.get(fid, hex(fid))}")
        name, raw = source
        crate = fid in self.crate_fns
        short = name.split("::")[-1]
        if crate and not args and fid in self.exports:
            symbol = f"rt_{short}"
        else:
            symbol = "rt." + re.sub(r"[^A-Za-z0-9_.]", "_", name) + (f".{len(self.done)}" if args else "")
        self.done[key] = symbol
        self.queue.append((symbol, fid, args, crate))
        return symbol

    def static(self, sid):
        if sid in self.statics:
            return self.statics[sid]
        source = self.crate_decls.get(sid) or self.core_decls.get(sid)
        if not source:
            raise Refused("unknown static")
        decl = declaration(R(source[1]))
        if decl is None or decl["writable"]:
            raise Refused("only read-only statics")
        terms = decl["terms"]
        sty = self.resolve(decl["ty"], terms)
        if sty[0] != "array" or sty[1][0] != "int":
            raise Refused("statics must be integer arrays")
        init = decl["init"]
        width = WIDTH[sty[1][1]]
        if init[0] == "bytes":
            data = init[2]
            step = width // 8
            values = [int.from_bytes(data[i:i + step], "little") for i in range(0, len(data), step)]
        elif init[0] == "aggregate":
            values = []
            for item in init[3]:
                if item[0] != "scalar":
                    raise Refused("nested static")
                values.append(item[2])
        else:
            raise Refused("static initializer")
        if len(values) != sty[2]:
            raise Refused("static length")
        name = f"@static.{len(self.statics)}"
        elem = self.ll(sty[1])
        body = ", ".join(f"{elem} {v}" for v in values)
        self.lines.append(f"{name} = internal unnamed_addr constant {self.ll(sty)} [{body}], align 4")
        self.statics[sid] = name
        return name

    def run(self, exported):
        for fid in exported:
            self.instance(fid, [])
        while self.queue:
            symbol, fid, args, crate = self.queue.pop()
            source = (self.crate_fns.get(fid) or self.core_fns.get(fid))[1]
            Lowering(self, symbol, function(R(source)), args, symbol.startswith("rt_")).emit()
        return "\n".join(self.lines) + "\n"


class Lowering:
    def __init__(self, module, symbol, fn, args, exported):
        self.m, self.symbol, self.fn = module, symbol, fn
        count, terms = fn["generics"]
        if count != len(args):
            raise Refused(f"{symbol}: generic arity")
        self.terms = [("Resolved", a) for a in args] + terms
        self.types = [module.resolve(t, self.terms) if self.lowerable(t) else None
                      for t in fn["params"] + fn["vars"]]
        self.nparams = len(fn["params"])
        self.result = module.resolve(fn["result"], self.terms)
        self.out = []
        self.n = 0
        self.linkage = "" if exported else "internal "

    def lowerable(self, t):
        try:
            self.m.resolve(t, self.terms)
            return True
        except Refused:
            return False

    def local_type(self, i):
        t = self.types[i]
        if t is None:
            raise Refused(f"{self.symbol}: local {i} has an unsupported type")
        return t

    def fresh(self, prefix="v"):
        self.n += 1
        return f"%{prefix}{self.n}"

    def emit_line(self, s):
        self.out.append("  " + s)

    def label(self, name):
        self.out.append(f"{name[1:]}:")

    def tmp(self, expr):
        name = self.fresh()
        self.emit_line(f"{name} = {expr}")
        return name

    # Values. Every local lives in an alloca; LLVM's mem2reg removes them.
    def operand(self, op, want=None):
        if op[0] == "local":
            t = self.local_type(op[1])
            if want is not None and t != want:
                raise Refused(f"{self.symbol}: operand type {t} is not {want}")
            lt = self.m.ll(t)
            if lt is None:
                return t, "undef"
            return t, self.tmp(f"load {lt}, ptr %l{op[1]}")
        t = self.m.resolve(op[1], self.terms)
        if want is not None and t != want:
            raise Refused(f"{self.symbol}: constant type {t} is not {want}")
        if t[0] == "unit":
            return t, "undef"
        if t[0] == "bool":
            return t, "true" if op[2] else "false"
        if t[0] != "int":
            raise Refused("non-integer constant")
        w = WIDTH[t[1]]
        if op[2] >= 1 << w:
            raise Refused("constant out of range")
        value = op[2] - (1 << w) if t[1][0] == "i" and op[2] >> (w - 1) else op[2]
        return t, str(value)

    def store_local(self, i, t, value):
        lt = self.m.ll(self.local_type(i))
        if self.local_type(i) != t:
            raise Refused(f"{self.symbol}: assigning {t} to local {i} of {self.local_type(i)}")
        if lt is not None:
            self.emit_line(f"store {lt} {value}, ptr %l{i}")

    def address(self, pl):
        """The pointer to a place and the type of what it points at."""
        base, pty, projections = pl
        bt, ptr = self.operand(base)
        if bt != ("ptr",):
            raise Refused("place through a non-pointer")
        t = self.m.resolve(pty, self.terms)
        for p in projections:
            if p[0] == "element":
                if t[0] != "array":
                    raise Refused("element of a non-array")
                it, idx = self.operand(p[1], ("int", "u" + str(self.m.bits)))
                ptr = self.tmp(f"getelementptr inbounds {self.m.ll(t)}, ptr {ptr}, {self.m.word} 0, {self.m.word} {idx}")
                t = t[1]
            elif p[0] == "further":
                it, idx = self.operand(p[1], ("int", "u" + str(self.m.bits)))
                ptr = self.tmp(f"getelementptr inbounds {self.m.ll(t)}, ptr {ptr}, {self.m.word} {idx}")
            elif p[0] == "field":
                if p[1] != 0 or t[0] not in ("slice", "range"):
                    raise Refused("field projection")
                ptr = self.tmp(f"getelementptr inbounds {self.m.ll(t)}, ptr {ptr}, i32 0, i32 {p[2]}")
                t = ("ptr",) if t[0] == "slice" and p[2] == 0 else ("int", "u" + str(self.m.bits)) if p[2] else t[1]
            else:
                raise Refused("unaligned place")
        return ptr, t

    def rvalue(self, dest, rv):
        k = rv[0]
        want = self.local_type(dest)
        if k == "op":
            t, v = self.operand(rv[1])
            return t, v
        if k == "binary":
            return self.binary(rv, want)
        if k == "unary":
            (op, mode), t0, a = rv[1], self.m.resolve(rv[2], self.terms), rv[3]
            t, v = self.operand(a, t0)
            lt = self.m.ll(t)
            if op == "not":
                return t, self.tmp(f"xor {lt} {v}, -1")
            if op == "neg" and t[0] == "int" and t[1][0] == "i" and mode in (None, "strict"):
                return t, self.tmp(f"sub nsw {lt} 0, {v}")
            if op in ("ctz", "clz", "popcount", "bswap", "bitreverse"):
                name = {"ctz": "cttz", "clz": "ctlz", "popcount": "ctpop", "bswap": "bswap",
                        "bitreverse": "bitreverse"}[op]
                extra = ", i1 false" if op in ("ctz", "clz") else ""
                r = self.tmp(f"call {lt} @llvm.{name}.{lt}({lt} {v}{extra})")
                self.m.intrinsics.add(f"declare {lt} @llvm.{name}.{lt}({lt}{', i1' if extra else ''})")
                # The result has the operand's width in MIR; core truncates it to u32 itself.
                return t, r
            raise Refused(f"unary {op}")
        if k in ("cast", "trunc"):
            src, dst = self.m.resolve(rv[1], self.terms), self.m.resolve(rv[2], self.terms)
            t, v = self.operand(rv[3], src)
            return dst, self.convert(src, dst, v)
        if k == "construct":
            t = self.m.resolve(rv[1], self.terms)
            if t[0] not in ("slice", "range") or rv[2] != 0 or len(rv[3]) != 2:
                raise Refused("construct")
            lt = self.m.ll(t)
            acc = "undef"
            for i, op in enumerate(rv[3]):
                ft = ("ptr",) if t[0] == "slice" and i == 0 else ("int", "u" + str(self.m.bits)) if t[0] == "slice" else t[1]
                _, v = self.operand(op, ft)
                acc = self.tmp(f"insertvalue {lt} {acc}, {self.m.ll(ft)} {v}, {i}")
            return t, acc
        if k == "extract":
            t, v = self.operand(rv[1])
            if t[0] not in ("slice", "range") or rv[2] != 0:
                raise Refused("extract")
            ft = ("ptr",) if t[0] == "slice" and rv[3] == 0 else ("int", "u" + str(self.m.bits)) if t[0] == "slice" else t[1]
            return ft, self.tmp(f"extractvalue {self.m.ll(t)} {v}, {rv[3]}")
        if k == "load":
            ptr, t = self.address(rv[1])
            lt = self.m.ll(t)
            if t[0] not in ("int", "bool", "ptr", "slice", "range"):
                raise Refused("load of an aggregate")
            if t[0] == "bool":
                byte = self.tmp(f"load i8, ptr {ptr}")
                return t, self.tmp(f"trunc i8 {byte} to i1")
            return t, self.tmp(f"load {lt}, ptr {ptr}")
        if k == "address":
            ptr, _ = self.address(rv[1])
            return ("ptr",), ptr
        if k == "static":
            return ("ptr",), self.m.static(rv[1])
        if k == "const_value":
            tm = self.terms[rv[1]] if rv[1] < len(self.terms) else None
            if not tm or tm[0] != "Const" or tm[1] >= 1 << self.m.bits:
                raise Refused("const value")
            return ("int", "u" + str(self.m.bits)), str(tm[1])
        raise Refused(f"rvalue {k}")

    def convert(self, src, dst, v):
        if src == dst:
            return v
        if src[0] == "bool" and dst[0] == "int":
            return self.tmp(f"zext i1 {v} to {self.m.ll(dst)}")
        if src[0] != "int" or dst[0] != "int":
            raise Refused(f"cast {src} -> {dst}")
        a, b = WIDTH[src[1]], WIDTH[dst[1]]
        if a == b:
            return v
        if a > b:
            return self.tmp(f"trunc i{a} {v} to i{b}")
        return self.tmp(f"{'sext' if src[1][0] == 'i' else 'zext'} i{a} {v} to i{b}")

    def binary(self, rv, want):
        (op, mode), t0 = rv[1], self.m.resolve(rv[2], self.terms)
        t, a = self.operand(rv[3], t0)
        if op in ("shl", "shr"):
            st, b = self.operand(rv[4])
            if st[0] != "int":
                raise Refused("shift amount")
            b = self.convert(st, t, b) if WIDTH[st[1]] != WIDTH[t[1]] else b
            if mode == "wrapping":
                b = self.tmp(f"and {self.m.ll(t)} {b}, {WIDTH[t[1]] - 1}")
            elif mode != "strict":
                raise Refused("shift mode")
        else:
            _, b = self.operand(rv[4], t)
        lt = self.m.ll(t)
        if t[0] == "bool":
            table = {"and": "and", "or": "or", "xor": "xor", "eq": "icmp eq", "ne": "icmp ne"}
            if op not in table:
                raise Refused(f"bool {op}")
            return ("bool",), self.tmp(f"{table[op]} i1 {a}, {b}")
        if t[0] != "int":
            raise Refused(f"binary on {t}")
        signed = t[1][0] == "i"
        if op in ("eq", "ne", "lt", "le", "gt", "ge"):
            pred = op if op in ("eq", "ne") else ("s" if signed else "u") + op
            return ("bool",), self.tmp(f"icmp {pred} {lt} {a}, {b}")
        if op in ("add", "sub", "mul"):
            if mode == "strict":
                flag = " nsw" if signed else " nuw"
            elif mode == "wrapping":
                flag = ""
            else:
                raise Refused(f"{mode} {op}")
            return t, self.tmp(f"{op}{flag} {lt} {a}, {b}")
        if op in ("div", "rem"):
            if mode != "strict":
                raise Refused(f"{mode} {op}")
            instr = ("s" if signed else "u") + op
            return t, self.tmp(f"{instr} {lt} {a}, {b}")
        if op in ("and", "or", "xor"):
            return t, self.tmp(f"{op} {lt} {a}, {b}")
        if op == "shl":
            return t, self.tmp(f"shl {lt} {a}, {b}")
        if op == "shr":
            return t, self.tmp(f"{'ashr' if signed else 'lshr'} {lt} {a}, {b}")
        if op in ("min", "max") and mode == "strict":
            pred = ("s" if signed else "u") + ("lt" if op == "min" else "gt")
            c = self.tmp(f"icmp {pred} {lt} {b}, {a}" if op == "min" else f"icmp {pred} {lt} {a}, {b}")
            return t, self.tmp(f"select i1 {c}, {lt} {b}, {lt} {a}" if op == "min" else f"select i1 {c}, {lt} {b}, {lt} {a}")
        raise Refused(f"binary {op}")

    # Control. `exit d` leaves the d-th enclosing block or repeats the d-th enclosing loop.
    def body(self, stmts, scopes):
        for s in stmts:
            if self.terminated:
                # Code after a jump is dead; MIR may still list it.
                self.label(self.fresh("dead"))
                self.terminated = False
            self.statement(s, scopes)

    def statement(self, s, scopes):
        k = s[0]
        if k == "assign":
            t, v = self.rvalue(s[1], s[2])
            self.store_local(s[1], t, v)
        elif k == "store":
            ptr, t = self.address(s[1])
            vt, v = self.operand(s[2])
            if vt != t:
                raise Refused(f"{self.symbol}: storing {vt} into {t}")
            if t[0] == "bool":
                v = self.tmp(f"zext i1 {v} to i8")
                self.emit_line(f"store i8 {v}, ptr {ptr}")
            elif self.m.ll(t) is not None:
                self.emit_line(f"store {self.m.ll(t)} {v}, ptr {ptr}")
        elif k == "call":
            dest, (fid, gargs), ops = s[1], s[2], s[3]
            resolved = []
            for g in gargs:
                resolved.append(self.m.term_type(self.terms[g[1]], self.terms))
            symbol = self.m.instance(fid, resolved)
            callee = self.m.crate_fns.get(fid) or self.m.core_fns.get(fid)
            sig = function(R(callee[1]))
            if sig["generics"][0] != len(resolved):
                raise Refused("generic arity")
            cterms = [("Resolved", a) for a in resolved] + sig["generics"][1]
            ptys = [self.m.resolve(p, cterms) for p in sig["params"]]
            rty = self.m.resolve(sig["result"], cterms)
            if len(ptys) != len(ops):
                raise Refused("call arity")
            args = []
            for pt, op in zip(ptys, ops):
                _, v = self.operand(op, pt)
                if self.m.ll(pt) is not None:
                    args.append(f"{self.m.ll(pt)} {v}")
            rl = self.m.ll(rty)
            if rl is None:
                self.emit_line(f"call void @{symbol}({', '.join(args)})")
                self.store_local(dest, rty, "undef")
            else:
                v = self.tmp(f"call {rl} @{symbol}({', '.join(args)})")
                self.store_local(dest, rty, v)
        elif k == "storage":
            t = self.m.resolve(s[2], self.terms)
            if self.local_type(s[1]) != ("ptr",):
                raise Refused("storage pointer")
            slot = self.fresh("stack")
            self.allocas.append(f"{slot} = alloca {self.m.ll(t)}, align 4")
            self.emit_line(f"store ptr {slot}, ptr %l{s[1]}")
            self.body(s[3], scopes)
        elif k == "cond":
            _, c = self.operand(s[1], ("bool",))
            yes, no, join = self.fresh("then"), self.fresh("else"), self.fresh("join")
            self.emit_line(f"br i1 {c}, label {yes}, label {no}")
            joined = False
            for target, b in ((yes, s[2]), (no, s[3])):
                self.label(target)
                self.terminated = False
                self.body(b, scopes)
                if not self.terminated:
                    self.emit_line(f"br label {join}")
                    joined = True
            self.label(join)
            self.terminated = not joined
            if self.terminated:
                self.emit_line("unreachable")
        elif k == "switch":
            t, v = self.operand(s[1])
            if t[0] != "int":
                raise Refused("switch on a non-integer")
            lt = self.m.ll(t)
            join, other = self.fresh("join"), self.fresh("otherwise")
            labels = [self.fresh("arm") for _ in s[2]]
            cases = []
            seen = set()
            for lab, (keys, _) in zip(labels, s[2]):
                for key in keys:
                    if key not in seen:
                        seen.add(key)
                        cases.append(f"{lt} {key}, label {lab}")
            self.emit_line(f"switch {lt} {v}, label {other} [ {' '.join(cases)} ]")
            joined = False
            for lab, b in list(zip(labels, [a[1] for a in s[2]])) + [(other, s[3])]:
                self.label(lab)
                self.terminated = False
                self.body(b, scopes)
                if not self.terminated:
                    self.emit_line(f"br label {join}")
                    joined = True
            self.label(join)
            self.terminated = not joined
            if self.terminated:
                self.emit_line("unreachable")
        elif k == "block":
            end = self.fresh("end")
            self.body(s[1], [("block", end)] + scopes)
            if not self.terminated:
                self.emit_line(f"br label {end}")
            self.label(end)
            self.terminated = False
        elif k == "loop":
            top = self.fresh("top")
            self.emit_line(f"br label {top}")
            self.label(top)
            self.terminated = False
            self.body(s[1], [("loop", top)] + scopes)
            if not self.terminated:
                self.emit_line(f"br label {top}")
            self.terminated = True
        elif k == "exit":
            if s[1] >= len(scopes):
                raise Refused("exit depth")
            self.emit_line(f"br label {scopes[s[1]][1]}")
            self.terminated = True
        elif k == "return":
            rl = self.m.ll(self.result)
            t, v = self.operand(s[1], self.result)
            self.emit_line(f"ret {rl} {v}" if rl else "ret void")
            self.terminated = True
        elif k == "label":
            pass
        elif k in ("abort", "unreachable"):
            # A proved total function reaches neither; trap if it ever does.
            self.emit_line("call void @llvm.trap()")
            self.emit_line("unreachable")
            self.terminated = True
        else:
            raise Refused(k)

    def emit(self):
        params = []
        rebuild = []
        for i in range(self.nparams):
            t = self.local_type(i)
            lt = self.m.ll(t)
            if lt is None:
                continue
            if self.linkage == "" and t[0] == "slice":
                # The C ABI: a slice is its pointer and its length.
                params += [f"ptr %a{i}.p", f"{self.m.word} %a{i}.n"]
                rebuild += [f"%a{i}.0 = insertvalue {lt} undef, ptr %a{i}.p, 0",
                            f"%a{i} = insertvalue {lt} %a{i}.0, {self.m.word} %a{i}.n, 1"]
            elif self.linkage == "" and t[0] == "bool":
                params.append(f"i1 zeroext %a{i}")
            elif self.linkage == "" and t[0] not in ("int", "ptr"):
                raise Refused(f"{self.symbol}: parameter {t} has no C form")
            else:
                params.append(f"{lt} %a{i}")
        rl = self.m.ll(self.result) or "void"
        self.allocas = []
        for i, t in enumerate(self.types):
            if t is not None and self.m.ll(t) is not None:
                self.allocas.append(f"%l{i} = alloca {self.m.ll(t)}, align 4")
        self.terminated = False
        stores = [f"store {self.m.ll(self.types[i])} %a{i}, ptr %l{i}" for i in range(self.nparams)
                  if self.m.ll(self.types[i]) is not None]
        self.body(self.fn["body"], [])
        if not self.terminated:
            raise Refused(f"{self.symbol}: missing return")
        # No libc on the board: keep loops as loops.
        header = f"define {self.linkage}{rl} @{self.symbol}({', '.join(params)}) nounwind \"no-builtins\" {{"
        lines = [header, "entry:"] + ["  " + r for r in rebuild] + ["  " + a for a in self.allocas] + ["  " + s for s in stores]
        lines += ["  br label %start", "start:"] + self.out + ["}"]
        self.m.lines.extend(lines)


def lower(crate, core, pointer_bits, triple, names):
    m = Module(crate, core, pointer_bits, triple)
    m.intrinsics = {"declare void @llvm.trap()"}
    by_name = {name: fid for fid, (name, _) in m.crate_fns.items()}
    missing = [n for n in names if n not in by_name]
    if missing:
        raise Refused(f"no such functions: {missing}")
    m.exports = {by_name[n] for n in names}
    shorts = [n.split("::")[-1] for n in names]
    if len(set(shorts)) != len(shorts):
        raise Refused("two exports share a name")
    text = m.run([by_name[n] for n in names])
    return text + "\n".join(sorted(m.intrinsics)) + "\n"


if __name__ == "__main__":
    if len(sys.argv) < 6 or sys.argv[3] not in ("arm", "host"):
        sys.exit("usage: compiler/llvm/visual.py CRATE.mir CORE.mir arm|host OUT.ll CRATE::PATH...")
    arm = sys.argv[3] == "arm"
    text = lower(Path(sys.argv[1]).read_bytes(), Path(sys.argv[2]).read_bytes(),
                 32 if arm else 64, "thumbv7m-none-eabi" if arm else "x86_64-unknown-linux-gnu",
                 sys.argv[5:])
    Path(sys.argv[4]).write_text(text)
