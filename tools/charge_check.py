"""Use the adjacent EchoEmu bench to exercise the actual cold-start gate."""
from pathlib import Path
from subprocess import check_output
from tempfile import TemporaryDirectory
from time import monotonic
from unittest.mock import patch
from unicorn import UC_HOOK_CODE
from echoemu.hardware import GeneralRegisters
from board_probe import BOARD, DEVICE, DeviceImage, EmmcCard, Machine, DISK_BYTES, create_disk

start=monotonic()
image=DeviceImage(DEVICE/'HIFIEC90.IMG')
nm=check_output(['llvm-nm',BOARD/'echo_device.elf'],text=True)
symbols={s[2]:int(s[0],16) for line in nm.splitlines() if len(s:=line.split())==3}
original=GeneralRegisters.access
limit=350_000_000


def report(fraction):
    elapsed=monotonic()-start
    eta=f'{elapsed*(1-fraction)/fraction:.2f}s' if fraction else 'пока неизвестно'
    status=f'{int(fraction*2)}/2 {fraction:.1%} {elapsed:.2f}s ETA: {eta}'
    Path('build/charge-progress.txt').write_text(status)
    print(status,flush=True)
    return True


def exercise(f, manual):
    # First 200M instructions on VBUS alone, then Power or unplug.
    events=[(200_000_000,'gpio',2,0x120)] if manual else []
    m=Machine(image,native_steps=True,card=EmmcCard(f,DISK_BYTES),inputs=events,
              adc_levels={0:820,1:1023},gpio_levels={0:0x2800,2:0x100},gpio_panel=True)
    def vbus(dev,off,size,value):
        if off==0xe8 and value is None:
            return 2 if manual or m.native_gate.count<200_000_000 else 0
        return original(dev,off,size,value)
    def stop(uc,pc,size,sym):
        m.stop(sym,'gate')
    for sym in ('board_display_start','board_power_cut','device_fault_entry','board_panic_show'):
        pc=symbols[sym]
        m.uc.hook_add(UC_HOOK_CODE,stop,sym,begin=pc,end=pc)
    with patch.object(GeneralRegisters,'access',vbus):
        r=m.run(limit,service=lambda machine: report((manual+machine.count/limit)/2),
                service_period=50_000_000)
    print(r,flush=True)
    assert not m.panel.count
    assert r.reason==('board_display_start' if manual else 'board_power_cut')
    assert r.instructions>=(290_000_000 if manual else 200_000_000)


report(0)
with TemporaryDirectory() as d:
    disk=Path(d)/'gate.emmc'
    create_disk(image,disk)
    for manual in (False,True):
        with disk.open('rb') as f:
            exercise(f,manual)
        report((manual+1)/2)
