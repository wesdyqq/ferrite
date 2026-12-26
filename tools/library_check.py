"""Host and SDL checks; run from the project root after make sim."""
from pathlib import Path
from tempfile import TemporaryDirectory
from subprocess import check_output
from time import monotonic
import os
import io
import struct
import wave
from mutagen.wave import WAVE
from mutagen.id3 import APIC, TALB, TPE1, TRCK
from PIL import Image
from library import build, RECORD, mosaic


def simulate(root, keys, frames=200, *options):
    log = check_output(['build/sim/engine/platform/sim/echo_sim', '--headless',
                        '--internal', root, '--system-dir', root, '--frames', str(frames),
                        '--keys', keys, *options], env={**os.environ, 'FERRITE_TRACE':'1'}, text=True)
    print(log[-350:], flush=True)
    assert 'failed=1' not in log
    return log


def check(root, cache):
    colors = ['red', 'green', 'blue', 'yellow', 'cyan', 'orange']
    for i, color in enumerate(colors):
        d = root/f'Album {i}'
        d.mkdir()
        Image.new('RGB',(42,42),color).save(d/'cover.png')
        for j in range(2):
            with wave.open(str(d/f'{j}.wav'),'wb') as audio:
                audio.setparams((2,2,44100,0,'NONE',''))
                audio.writeframes(bytes(44100*4*2))
    def update():
        return build(root,cache=cache)
    assert update()==(12,0)
    index = root/'.ferrite/albums.bin'
    timestamp = index.stat().st_mtime_ns
    assert update()==(0,0) and timestamp==index.stat().st_mtime_ns
    raw=index.read_bytes()
    assert struct.unpack_from('<4sIIII',raw)==(b'FAL2',6,12,156,1)
    assert RECORD.unpack_from(raw,20)[2:]==(2,0,0)
    for n in range(5):
        pixels = mosaic([Image.new('RGB',(40,40),c).tobytes() for c in colors[:n]])
        assert len(pixels)==3200
        if n: assert len({pixels[x:x+2] for x in (0,40,1600,1640)})==n
    bmp=Path('build/albums.bmp')
    simulate(root,'up,play,down,up',160,'--screenshot',bmp)
    im=Image.open(bmp)
    im.save('build/albums.png')
    assert im.getpixel((54,85))[0]>220
    log=simulate(root,'up,play,menu:long,play,down,play',215)
    assert 'Album 1/0.wav' in log
    for f in root.glob('state*.bin'):
        f.unlink()
    log=simulate(root,'up,play,up,play',260)
    assert 'Album 5/0.wav' in log and 'Album 5/1.wav' in log
    log=simulate(root,'menu,up,play,down:held,up:long',540)
    assert log.count('screen=14')>25
    for keys in ('power:held','power,power:held'):
        log=simulate(root,keys,340)
        assert 'power down at' in log and 'save pos=495 ' in log
    log=simulate(root,'power:held,power:held,menu,down,power:held',1050,'--charging')
    assert log.count('power down at')==2 and 'cmd=15 dark=0' in log
    (root/'Album 0/0.wav').unlink()
    (root/'Album 1/0.wav').write_bytes(b'broken')
    (root/'Album 2/bad.mp3').write_bytes(b'broken')
    assert update()==(2,1)
    index.write_bytes(b'bad')
    simulate(root,'menu,up,play,play')
    assert update()==(0,0) and index.stat().st_size>16


def tagged(root,cache):
    root.mkdir()
    # Repeated red, four distinct tiles, a fifth unique image, then broken
    # artwork. File names deliberately reverse the track-number order.
    colors=['red','red','green','blue','yellow','magenta',None]
    for i,color in enumerate(colors):
        path=root/f'{len(colors)-i}.wav'
        with wave.open(str(path),'wb') as audio:
            audio.setparams((2,2,44100,0,'NONE',''))
        song=WAVE(path)
        song.add_tags()
        song.tags.add(TALB(encoding=3,text='Сигнал'))
        song.tags.add(TPE1(encoding=3,text='Север'))
        song.tags.add(TRCK(encoding=3,text=str(i+1)))
        data=io.BytesIO()
        if color:
            Image.new('RGB',(40,40),color).save(data,'PNG')
        song.tags.add(APIC(encoding=3,mime='image/png',type=3,data=data.getvalue() or b'bad'))
        song.save()
    assert build(root,cache=cache)==(7,0)
    raw=(root/'.ferrite/albums.bin').read_bytes()
    album,artist,n,first,cover=RECORD.unpack_from(raw,20)
    assert album.rstrip(b'\0').decode()=='Сигнал' and artist.rstrip(b'\0').decode()=='Север'
    assert (n,first,cover)==(7,0,0)
    offset=20+2*RECORD.size+8*4
    expected=mosaic([Image.new('RGB',(40,40),color).tobytes() for color in colors[1:5]])
    assert raw[offset:offset+3200]==expected


if __name__=='__main__':
    start=monotonic()
    with TemporaryDirectory() as d:
        root=Path(d)/'Music'
        root.mkdir()
        check(root,Path(d)/'cache')
        tagged(Path(d)/'tags',Path(d)/'cache')
    print(f'OK {monotonic()-start:.2f}s ETA 0')
