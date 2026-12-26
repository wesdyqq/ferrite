"""Reproduce the headless SDL splash at its 16 ms virtual clock cadence."""
from pathlib import Path
from subprocess import run, DEVNULL
from tempfile import TemporaryDirectory
from time import monotonic
from PIL import Image

frames=[]
start=monotonic()
with TemporaryDirectory() as d:
    path=Path(d)/'frame.bmp'
    for i in range(52):
        run(['build/sim/engine/platform/sim/echo_sim','--headless','--frames',str(i+1),
             '--system-dir',d,'--screenshot',path],stdout=DEVNULL,check=True)
        with Image.open(path) as frame:
            frames.append(frame.convert('RGB').resize((640,340),Image.Resampling.NEAREST))
        elapsed=monotonic()-start
        print(f'{i+1}/53 {(i+1)/53:.1%} {elapsed:.2f}s ETA ~{elapsed*(52-i)/(i+1):.2f}s',flush=True)
    delays=[10*(round((i+1)*1.6)-round(i*1.6)) for i in range(52)]
    frames[0].save('build/boot-preview.gif',save_all=True,append_images=frames[1:],
                   duration=delays,loop=0)
    with Image.open('build/boot-preview.gif') as check:
        assert check.n_frames>=45
print(f'53/53 100% {monotonic()-start:.2f}s ETA 0')
