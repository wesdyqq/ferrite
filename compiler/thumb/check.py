"""Exercise the actual block bytes on Cortex-M and compare single ops with LLVM."""
from pathlib import Path
from subprocess import check_output, run
from random import Random
from struct import pack
from tempfile import TemporaryDirectory
from time import monotonic
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_MODE_MCLASS, UC_HOOK_CODE, UC_HOOK_MEM_WRITE
from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R12,
                               UC_ARM_REG_LR, UC_ARM_REG_SP, UC_ARM_REG_PC)

start=monotonic()
lines=check_output(['build/bazel-bin/compiler/thumb/emit']).splitlines()
words=list(map(int,lines[:3]))
blocks=[bytes(map(int,line.split())) for line in lines[3:]]
ops=['add','sub','mul']
def cases(prefix=()):
    yield prefix
    if len(prefix)<3:
        for i in range(3):
            yield from cases(prefix+(i,))
scripts=[*cases(),(2,)*64]
assert len(blocks)==len(scripts)==41
total=len(blocks)+len(words)
print(f'0/{total} 0% 0s ETA: пока неизвестно',flush=True)
def report(done,msg):
    elapsed=monotonic()-start
    print(f'{done}/{total} {done/total:.1%} {elapsed:.2f}s ETA ~{elapsed*(total-done)/done:.2f}s {msg}',flush=True)
rng=Random(42)
edges=[0,1,2,0x7fffffff,0x80000000,0xffffffff]
pairs=[(a,b) for a in edges for b in edges]+[(rng.getrandbits(32),rng.getrandbits(32)) for _ in range(1000)]

def check(code,script,exact):
    uc=Uc(UC_ARCH_ARM,UC_MODE_THUMB|UC_MODE_MCLASS)
    uc.mem_map(0x1000,4096)
    uc.mem_write(0x1000,code)
    trace=[]
    writes=[]
    uc.hook_add(UC_HOOK_CODE,lambda _,pc,*args: trace.append(pc))
    uc.hook_add(UC_HOOK_MEM_WRITE,lambda *args: writes.append(args[2]))
    saved={reg:rng.getrandbits(32) for reg in range(UC_ARM_REG_R1+1,UC_ARM_REG_R12+1)}
    saved.update({UC_ARM_REG_LR:0x1801,UC_ARM_REG_SP:0x1ff0})
    for reg,value in saved.items():
        uc.reg_write(reg,value)
    if exact:
        assert len(code)==2*len(script)+2 and code[-2:]==b'\x70\x47'
    strict=0
    for a,b in pairs:
        trace.clear()
        uc.reg_write(UC_ARM_REG_R0,a)
        uc.reg_write(UC_ARM_REG_R1,b)
        uc.emu_start(0x1001,0x1800,count=len(code)//2+1)
        x=a
        valid=True
        for op in script:
            x=(int.__add__,int.__sub__,int.__mul__)[op](x,b)
            valid &= 0<=x<=0xffffffff
            x &= 0xffffffff
        strict+=valid
        assert uc.reg_read(UC_ARM_REG_R0)==x, (script,a,b)
        assert uc.reg_read(UC_ARM_REG_PC)==0x1800 and not writes
        if exact:
            assert trace==list(range(0x1000,0x1000+len(code),2))
            assert uc.reg_read(UC_ARM_REG_R1)==b
            assert all(uc.reg_read(reg)==value for reg,value in saved.items())
        assert uc.reg_read(UC_ARM_REG_SP)==saved[UC_ARM_REG_SP]
    return strict

defined=0
for i,(script,code) in enumerate(zip(scripts,blocks),1):
    if len(script)==1:
        assert code==pack('<I',words[script[0]])
    defined+=check(code,script,True)
    report(i,f'{len(script)} ops, {len(code)} bytes')

with TemporaryDirectory() as d:
    obj=Path(d)/'op.o'
    blob=Path(d)/'op.bin'
    for i,op in enumerate(ops):
        ir=f'define i32 @leaf(i32 %a,i32 %b) {{ %v = {op} i32 %a,%b ret i32 %v }}'
        run(['llc','-mtriple=thumbv7m-none-eabi','-mcpu=cortex-m3','-O2','-filetype=obj',
             '-o',obj],input=ir.encode(),check=True)
        run(['llvm-objcopy','-O','binary','-j','.text',obj,blob],check=True)
        check(blob.read_bytes(),(i,),False)
        report(len(blocks)+i+1,f'LLVM {op}: {blob.stat().st_size} bytes')
print(f'OK: {len(blocks)*len(pairs)} wrapping executions, {defined} also defined under strict semantics')
