"""Compare the Rattle leaf emitter with LLVM and run both in Cortex-M mode."""
from pathlib import Path
from subprocess import check_output, run
from random import Random
from struct import pack
from tempfile import TemporaryDirectory
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_MODE_MCLASS, UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_LR, UC_ARM_REG_SP

words=list(map(int,check_output(['visual/bazel-bin/thumb/emit']).split()))
assert len(words)==3
rng=Random(42)
edges=[0,1,2,0x7fffffff,0x80000000,0xffffffff]
pairs=[(a,b) for a in edges for b in edges]+[(rng.getrandbits(32),rng.getrandbits(32)) for _ in range(1000)]

def check(code,fn):
    uc=Uc(UC_ARCH_ARM,UC_MODE_THUMB|UC_MODE_MCLASS)
    uc.mem_map(0x1000,4096)
    uc.mem_write(0x1000,code)
    count=[]
    uc.hook_add(UC_HOOK_CODE,lambda _,pc,*args: count.append(pc))
    for a,b in pairs:
        uc.reg_write(UC_ARM_REG_R0,a)
        uc.reg_write(UC_ARM_REG_R1,b)
        uc.reg_write(UC_ARM_REG_LR,0x1801)
        uc.reg_write(UC_ARM_REG_SP,0x1ff0)
        uc.emu_start(0x1001,0x1800,count=10)
        assert uc.reg_read(UC_ARM_REG_R0)==fn(a,b)&0xffffffff
        assert uc.reg_read(UC_ARM_REG_SP)==0x1ff0
    return len(code),len(count)/len(pairs)

with TemporaryDirectory() as d:
    obj=Path(d)/'op.o'
    blob=Path(d)/'op.bin'
    for word,op,fn in zip(words,['add','sub','mul'],[int.__add__,int.__sub__,int.__mul__]):
        ir=f'define i32 @leaf(i32 %a,i32 %b) {{ %v = {op} i32 %a,%b ret i32 %v }}'
        run(['llc','-mtriple=thumbv7m-none-eabi','-mcpu=cortex-m3','-O2','-filetype=obj',
             '-o',obj],input=ir.encode(),check=True)
        run(['llvm-objcopy','-O','binary','-j','.text',obj,blob],check=True)
        print(op,len(pairs),'pairs; bytes, instructions/call:',
              'Rattle',check(pack('<I',word),fn),'LLVM',check(blob.read_bytes(),fn))
