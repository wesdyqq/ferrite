"""Re-link existing SDL builds for host timing. Pass the baseline checkout as argv[1]."""
from pathlib import Path
from shlex import split
from subprocess import check_output,run
import sys
from tempfile import TemporaryDirectory
from time import monotonic
import wave
from library import build


def link(root):
    wd=root/'build/sim'
    cmd=split(check_output([Path('.venv/bin/ninja').resolve(),'-t','commands','echo_sim'],
                           cwd=wd,text=True).splitlines()[-1])
    cmd=cmd[cmd.index('/usr/bin/cc'):]
    cmd=cmd[:cmd.index('&&')]
    cmd=[x for x in cmd if '--dependency-file' not in x]
    out=wd/'profile'
    cmd[cmd.index('-o')+1]=str(out)
    wrappers=['-Wl,--wrap='+name for name in
              ('draw_boot','draw_halt','draw_view','sim_input_inject','hal_audio_play')]
    run(cmd[:1]+wrappers+[Path('tools/sim_trace.c').resolve()]+cmd[1:],cwd=wd,check=True)
    return out


def stats(label,values):
    if not values:
        return
    values.sort()
    print(label,len(values),'p50/p95/p99/max us:',
          *(values[(len(values)*p+99)//100-1] for p in (50,95,99,100)),
          'over 16.67ms',sum(v>16666 for v in values))


def bench(binary,keys,root):
    frames=[]
    for i in range(10):
        with TemporaryDirectory() as state:
            p=run([binary,'--headless','--frames','510','--keys',keys,'--internal',root,
                   '--system-dir',state],capture_output=True,check=True,text=True)
            rows=[s.split() for s in p.stderr.splitlines() if s.startswith(('view ','boot ','play ','halt '))]
            frames+=rows
    print(binary,keys)
    for event in ('boot','view','halt','play'):
        selected=[r for r in rows if r[0]==event]
        if selected:
            print(event,'virtual ms first/last:',selected[0][1],selected[-1][1])
        stats(event,[int(r[2]) for r in frames if r[0]==event])
    stats('tap release to view',[int(r[3]) for r in frames if r[0]=='view' and int(r[3])])


start=monotonic()
with TemporaryDirectory() as d:
    root=Path(d)/'audio'
    root.mkdir()
    for j in range(8):
        album=root/f'Album {j}'
        album.mkdir()
        for i in range(3):
            with wave.open(str(album/f'{i}.wav'),'wb') as w:
                w.setparams((2,2,44100,0,'NONE',''))
                w.writeframes(bytes(44100*4))
    build(root,cache=Path(d)/'cache')
    for i,base in enumerate((Path(sys.argv[1]).resolve(),Path.cwd())):
        binary=link(base)
        bench(binary,'play,play,play',root)
        bench(binary,'down,up,down,up,power,power:held',root)
        if i:
            bench(binary,'up,play,down:held,up:long',root)
        elapsed=monotonic()-start
        print(f'{i+1}/2 {(i+1)*50}% {elapsed:.2f}s ETA ~{elapsed*(1-i):.2f}s',flush=True)
