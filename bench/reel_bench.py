"""Compare cold and repeated navigation using real decoder inputs on SDL."""
import os
from pathlib import Path
from statistics import median
from subprocess import check_output
import sys
from tempfile import TemporaryDirectory
from time import monotonic
import wave

from PIL import Image

start=monotonic()
print('0/12 0% 0s ETA: пока неизвестно',flush=True)
with TemporaryDirectory() as d:
    root=Path(d)/'audio'
    for i in range(12):
        album=root/str(i)
        album.mkdir(parents=True)
        with wave.open(str(album/'track.wav'),'wb') as audio:
            audio.setparams((2,2,44100,0,'NONE',''))
        pattern=bytes((x*7+y*13+i*19)%256 for y in range(256) for x in range(256))
        Image.frombytes('L',(256,256),pattern).convert('RGB').save(album/'cover.png')
    for j,build in enumerate((Path(sys.argv[1]),Path.cwd())):
        state=Path(d)/str(j)
        state.mkdir()
        times=[]
        for i in range(6):
            before=monotonic()
            log=check_output([build/'build/sim/engine/platform/sim/echo_sim','--headless',
                              '--internal',root,'--system-dir',state,'--frames','1150',
                              '--keys',('' if j else 'up,')+'play,down:held,up:held,down:held'],
                             text=True,env={**os.environ,'FERRITE_TRACE':'1'})
            times.append(monotonic()-before)
            n=log.count('art begin')
            assert log.count('screen=14')>80 and 'error=1' not in log
            done=j*6+i+1
            elapsed=monotonic()-start
            print(f'{done}/12 {done/12:.0%} {elapsed:.2f}s ETA ~{elapsed*(12-done)/done:.2f}s '
                  f'decodes={n} scans={log.count("index tracks=")}',flush=True)
            if j and i>=2:
                assert n==0 and 'index tracks=' not in log
        print(build,'cold ms',round(times[0]*1000,2),'warm median/max ms',
              round(median(times[1:])*1000,2),round(max(times[1:])*1000,2),flush=True)
