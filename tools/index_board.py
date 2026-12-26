"""Use the ARM firmware and a writable synthetic FAT32 eMMC, without a host index."""
from pathlib import Path
from struct import pack_into
from subprocess import check_output
from tempfile import TemporaryDirectory
from time import monotonic
import wave
from unicorn import UC_HOOK_CODE
from board_probe import (BOARD, DEVICE, DeviceImage, EmmcCard, Machine, PcmCapture,
                         DISK_BYTES, USER_MBR_LBA, create_disk, volume)
from PIL import Image

start=monotonic()
def report(line):
    Path('build/index-progress.txt').write_text(line+'\n')
    print(line,flush=True)

report('0/1 0% 0s ETA: пока неизвестно')
image=DeviceImage(DEVICE/'HIFIEC90.IMG')
elf=BOARD/'echo_device.elf'
symbols={s[2]:int(s[0],16) for line in check_output(['llvm-nm',elf],text=True).splitlines()
         if len(s:=line.split())==3}
with TemporaryDirectory() as d:
    disk=Path(d)/'index.emmc'
    song=Path(d)/'test.wav'
    with wave.open(str(song),'wb') as audio:
        audio.setparams((2,2,44100,0,'NONE',''))
        audio.writeframes(bytes(44100*4))
    create_disk(image,disk)
    mbr=bytearray(512)
    mbr[450]=11
    pack_into('<II',mbr,454,64,0x100000)
    mbr[510:]=b'\x55\xaa'
    with disk.open('r+b') as f:
        f.seek(USER_MBR_LBA*512)
        f.write(mbr)
        volume(f,song)
    events=[(110_000_000,'gpio',2,256)]
    for t,adc in [(180,30),(204,260),(270,260)]:
        events.extend([(t*10**6,'adc',1,adc),((t+7)*10**6,'adc',1,1023)])
    with disk.open('rb') as f:
        card=EmmcCard(f,DISK_BYTES,writable=True)
        m=Machine(image,native_steps=True,card=card,inputs=events,gpio_panel=True,
                  adc_levels={0:820,1:1023},gpio_levels={0:0x2800,2:0x120},audio_capture=PcmCapture())
        asm=check_output(['llvm-objdump','-d','--mcpu=cortex-m3',elf],text=True)
        for line in asm.splitlines():
            if line.split()[1:]==['bf40','sev']:
                m.observe_sev(int(line.split(':')[0],16))
        def hook(uc,pc,size,name):
            print(name,m.native_gate.count,flush=True)
            if name not in ('scan_job','index_write'):
                m.stop(name,'index test')
        for name in ('scan_job','index_write','hal_audio_play','board_panic_show','device_fault_entry'):
            addr=symbols[name]
            m.uc.hook_add(UC_HOOK_CODE,hook,name,begin=addr,end=addr)
        def progress(machine):
            t=monotonic()-start
            p=min(.99,machine.count/380e6)
            report(f'0/1 {p:.1%} {t:.1f}s ETA ~{t*(1-p)/p:.1f}s')
            return True
        result=m.run(380_000_000,service=progress,service_period=20_000_000)
        Image.frombytes('RGB',(320,170),m.panel.rgb()).save('build/index-board.png')
        values=[int.from_bytes(m.uc.mem_read(symbols[k],4),'little') for k in ('songs','albums','artists')]
        print(result,values,len(card.changed))
        assert result.reason=='hal_audio_play' and values==[1,1,1] and card.changed
        assert all(64<=lba-USER_MBR_LBA<64+0x100000 for lba in card.changed)
report(f'1/1 100% {monotonic()-start:.1f}s ETA 0')
