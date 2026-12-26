"""Exercise the actual player scan on both mounts via headless SDL."""
import os
from pathlib import Path
from subprocess import check_output
from tempfile import TemporaryDirectory
from time import monotonic

start=monotonic()
print('0/4 0% 0s ETA: пока неизвестно',flush=True)
with TemporaryDirectory() as d:
    root=Path(d)
    wav=bytes.fromhex('524946462400000057415645666d7420100000000100020044ac000010b10200040010006461746100000000')
    (root/'fixture').write_bytes(wav)
    for i in range(1000):
        album=root/('internal' if i<500 else 'card')/str(i)
        album.mkdir(parents=True)
        for j in range(10):
            os.link(root/'fixture',album/f'{j}.wav')
    print(f'1/4 25% {monotonic()-start:.2f}s ETA: пока неизвестно',flush=True)
    cache=root/'index.bin'
    for i,stage in enumerate(('cold','warm','delta'),2):
        if stage=='delta':
            song=root/'card/950/8.wav'
            song.unlink()
            song.write_bytes(wav+b'x')
        before=monotonic()
        log=check_output(['build/sim/engine/platform/sim/echo_sim','--headless','--frames','2500',
                          '--keys','up,play,play:long' if stage=='delta' else 'up,play',
                          '--internal',root/'internal','--card',root/'card',
                          '--system-dir',root],env={**os.environ,'FERRITE_TRACE':'1'},text=True)
        if stage=='warm':
            assert 'index tracks=' not in log and 'art begin' not in log,log[-500:]
            assert cache.stat().st_mtime_ns==stamp
        else:
            assert 'index tracks=10000 albums=1000 artists=1 error=0' in log, log[-500:]
        if stage=='delta':
            assert cache.stat().st_mtime_ns!=stamp
        stamp=cache.stat().st_mtime_ns
        elapsed=monotonic()-start
        print(f'{stage} {monotonic()-before:.3f}s {cache.stat().st_size} bytes; '
              f'{i}/4 {i*25}% {elapsed:.2f}s ETA ~{elapsed*(4-i)/i:.2f}s',flush=True)
