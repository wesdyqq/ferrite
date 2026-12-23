"""Run the C and Rattle visual code as Cortex-M3 Thumb-2 in Unicorn, on identical inputs.

Counts executed instructions, the measure EchoEmu's budget uses, and compares every output
byte, so this is also translation validation of the ARM object against the C oracle.
Usage: cycles.py bench.elf
"""
import random
import struct
import subprocess
import sys
from math import sin, tau
from time import monotonic

from unicorn import UC_ARCH_ARM, UC_HOOK_CODE, UC_MODE_MCLASS, UC_MODE_THUMB, Uc
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1,
                               UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_R4, UC_ARM_REG_SP)

ELF = sys.argv[1]
NM = subprocess.check_output(["llvm-nm", ELF], text=True)
SYM = {l.split()[2]: int(l.split()[0], 16) for l in NM.splitlines() if len(l.split()) == 3}
DATA, STACK = 0x20000000, 0x20100000


def load():
    uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
    uc.mem_map(0x0, 0x100000)
    uc.mem_map(DATA, 0x100000)
    subprocess.check_call(["llvm-objcopy", "-O", "binary", ELF, "/tmp/opencode/vis/bench.bin"])
    with open("/tmp/opencode/vis/bench.bin", "rb") as f:
        image = f.read()
    if len(image) > 0x100000 - 0x10000:
        raise RuntimeError("image too large")
    uc.mem_write(0x10000, image)
    return uc


uc = load()
count = [0]
uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: count.__setitem__(0, count[0] + 1))


def call(name, *args):
    regs = [UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3]
    sp = STACK - 0x100
    extra = list(args[4:])
    sp -= 4 * len(extra)
    for i, v in enumerate(extra):
        uc.mem_write(sp + 4 * i, struct.pack("<I", v & 0xffffffff))
    for r, v in zip(regs, args):
        uc.reg_write(r, v & 0xffffffff)
    uc.reg_write(UC_ARM_REG_SP, sp)
    uc.reg_write(UC_ARM_REG_R4, SYM[name] | 1)
    count[0] = 0
    uc.emu_start(SYM["_start"] | 1, SYM["_start"] + 2, count=50_000_000)
    pc = uc.reg_read(UC_ARM_REG_PC)
    if pc != SYM["_start"] + 2:
        raise RuntimeError(f"{name} stopped at {pc:#x}")
    return uc.reg_read(UC_ARM_REG_R0), count[0] - 1


def put(addr, data):
    uc.mem_write(addr, bytes(data))


def get(addr, n):
    return bytes(uc.mem_read(addr, n))


A, B, PCM, STATE, WAVE, FIELD, LIGHT, HASH, TEXT, MONO, PEND = (DATA + k * 0x8000 for k in range(11))
rng = random.Random(5)
start = monotonic()
results = {}


def tally(name, c, r):
    results.setdefault(name, [0, 0, 0])
    results[name][0] += c
    results[name][1] += r
    results[name][2] += 1


def progress(done, total):
    e = monotonic() - start
    eta = "ETA: пока неизвестно" if not done else f"ETA {e * (total - done) / done:.1f}s"
    print(f"{done}/{total} {100 * done / total:.0f}%, {e:.1f}s, {eta}", flush=True)


TOTAL = 5
progress(0, TOTAL)

# 1. The visualizer: one frame per call, as draw_scope runs it, over varied PCM.
call("c_reset_scope")
put(STATE, bytes(64))
put(WAVE, bytes(640))
clock = 1000
for frame in range(60):
    f1, f2 = rng.uniform(40, 12000), rng.uniform(40, 12000)
    amp = [0, 30000, rng.randint(0, 32767)][frame % 3]
    pcm = b"".join(struct.pack("<hh", int(amp * sin(tau * f1 * k / 44100)),
                               int(amp * sin(tau * f2 * k / 44100))) for k in range(512))
    clock += 17
    call("c_set_clock", clock)
    put(PCM, pcm)
    _, c = call("c_advance_wave", PCM, clock)
    put(PCM, pcm)
    _, r = call("rt_advance", PCM, 1024, STATE, 16, WAVE, 320, 17)
    if get(WAVE, 640) != get(SYM["c_wave"], 640):
        sys.exit(f"MISMATCH wave at frame {frame}")
    tally("visualizer frame (FFT + bands + curve)", c, r)
progress(1, TOTAL)

# 2. Rasterizing the curve into the 38-row window, 4 strips of 10 rows.
for top in range(20, 70, 10):
    put(A, bytes(6400))
    put(B, bytes(6400))
    _, c = call("c_wave_rows", A, top, 10)
    _, r = call("rt_wave_rows", B, 3200, top, 10, SYM["c_wave"], 320, 25, 38)
    if get(A, 6400) != get(B, 6400):
        sys.exit(f"MISMATCH wave rows at {top}")
    tally("visualizer strip (10 rows)", c, r)
progress(2, TOTAL)

# 3. Fills: a full strip clear and assorted UI boxes.
for (x, y, w, h) in [(0, 0, 320, 10)] * 20 + [(rng.randint(-5, 300), rng.randint(-3, 12), rng.randint(0, 330), rng.randint(0, 12)) for _ in range(200)]:
    col = rng.randint(0, 65535)
    put(A, bytes(6400))
    put(B, bytes(6400))
    _, c = call("c_fill", A, 0, x, y, w, h, col)
    _, r = call("rt_fill_rect", B, 3200, 0, 10, x, y, w, h, col)
    if get(A, 6400) != get(B, 6400):
        sys.exit(f"MISMATCH fill {x, y, w, h}")
    tally("strip clear (320x10)" if (x, y, w, h) == (0, 0, 320, 10) else "UI box", c, r)
progress(3, TOTAL)

# 4. Frame differencing and the boot screen.
put(HASH, bytes(680))
put(HASH + 0x1000, bytes(680))
for i in range(40):
    strip = bytes(rng.getrandbits(8) if i % 2 else 0 for _ in range(6400))
    y = (i % 17) * 10
    put(A, strip)
    c_out, c = call("c_changed", HASH, y, A)
    r_out, r = call("rt_changed_rows", HASH + 0x1000, 170, y, A, 3200, 10)
    if c_out != r_out or get(HASH, 680) != get(HASH + 0x1000, 680):
        sys.exit("MISMATCH frame diff")
    tally("frame diff (10 rows)", c, r)
_, _ = call("rt_distances", FIELD, 85 * 160)
for age in range(0, 850, 50):
    call("rt_boot_light", LIGHT, 184, age, 850)
    for y in range(0, 170, 10):
        put(A, bytes(6400))
        put(B, bytes(6400))
        _, c = call("c_boot_rows", A, y, FIELD, LIGHT)
        _, r = call("rt_boot_rows", B, 3200, y, 10, FIELD, 85 * 160, LIGHT, 184)
        if get(A, 6400) != get(B, 6400):
            sys.exit(f"MISMATCH boot at {age}, {y}")
        tally("boot strip (dithered waves)", c, r)
progress(4, TOTAL)

# 5. Text: a 10x20 line through a strip, ASCII and Cyrillic, clipped to 290 px.
mono10 = get(SYM["mono10"], 6000)
for label in ["Ferrite 0.5.0 Echo Mini", "Северный свет", "Track 01 - long title that is clipped by the end of the row", "a"]:
    s = label.encode() + b"\0"
    for top in (30, 40):
        put(TEXT, s)
        put(A, bytes(6400))
        put(B, bytes(6400))
        _, c = call("c_text", A, top, 40, 33, 290, 10, 0xffff, TEXT)
        _, r = call("rt_text", B, 3200, top, 40, 33, 290, 10, 0xffff, TEXT, len(s),
                    SYM["mono10"], 0, SYM["mono10"], 0x11e0, SYM["mono10"], 0,
                    0, 0, 0, 0, PEND, 128)
        if get(A, 6400) != get(B, 6400):
            sys.exit(f"MISMATCH text {label!r} at {top}")
        tally("text line (10x20, one strip)", c, r)
progress(5, TOTAL)

print(f"\n{'operation':40} {'C instr':>10} {'Rattle':>10} {'ratio':>7}")
for name, (c, r, n) in results.items():
    print(f"{name:40} {c / n:10.0f} {r / n:10.0f} {r / c:7.2f}")
print("All outputs identical between C and Rattle on Cortex-M3.")
