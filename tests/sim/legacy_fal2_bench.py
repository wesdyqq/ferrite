"""Synthetic metadata workload; no copyrighted media or physical device needed."""
from pathlib import Path
from tempfile import TemporaryDirectory
from time import monotonic
from legacy_fal2 import build
from statistics import median
import os

start=monotonic()
with TemporaryDirectory() as d:
    root=Path(d)/'drive'
    cache=Path(d)/'cache'
    root.mkdir()
    fixture=Path(d)/'empty.wav'
    fixture.write_bytes(bytes.fromhex('524946462400000057415645666d7420100000000100020044ac000010b10200040010006461746100000000'))
    for i in range(1000):
        folder=root/str(i)
        folder.mkdir()
        for j in range(10):
            os.link(fixture,folder/f'{j}.wav')
    times={s:[] for s in ('initial','warm','delta')}
    for i in range(5):
        if i:
            for f in cache.glob('*.sqlite'):
                f.unlink()
        for stage in times:
            if stage=='delta':
                song=root/'1/0.wav'
                song.unlink()
                song.write_bytes(fixture.read_bytes()+bytes(i+1))
            before=monotonic()
            changed,deleted=build(root,cache=cache)
            times[stage].append(monotonic()-before)
            assert changed=={'initial':10000,'warm':0,'delta':1}[stage]
        elapsed=monotonic()-start
        print(f'{i+1}/5 {(i+1)*20}% {elapsed:.2f}s ETA ~{elapsed*(4-i)/(i+1):.2f}s',flush=True)
    for key,v in times.items():
        print(key,'p50',round(median(v),4),'max',round(max(v),4))
    print('bytes',(root/'.ferrite/albums.bin').stat().st_size)
