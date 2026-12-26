"""Host and SDL checks; run from the project root after make sim."""
from pathlib import Path
from tempfile import TemporaryDirectory
from subprocess import check_output
from time import monotonic
import os
import re
import io
import struct
import wave
from mutagen.wave import WAVE
from mutagen.id3 import APIC, TALB, TPE1, TRCK
from PIL import Image
from legacy_fal2 import build, RECORD, mosaic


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
    bmp=Path('build/albums.bmp')
    # Stay in the main menu. The background worker must fill all six slots,
    # including the one outside the visible five-album window.
    log=simulate(root,'down,up',350,'--screenshot',Path('build/menu.bmp'))
    assert 'index tracks=12 albums=6 artists=1 error=0' in log
    assert not (root/'.ferrite/albums.bin').exists()
    cached=root/'index.bin'
    assert struct.unpack_from('<H',cached.read_bytes(),65536-512+32)==(6,)
    assert log.count('art done=1')==12
    log=simulate(root,'play,back,down,play,back,down,down,play,back,down,play,back,up',270)
    screens=[(int(screen),int(index)) for screen,index in re.findall(
        r'screen=(\d+) index=(\d+)',log)]
    assert screens==[(0,0),(14,0),(0,0),(0,1),(1,0),(0,1),(0,2),
                     (0,3),(3,0),(0,3),(0,4),(4,0),(0,4)],screens
    log=simulate(root,'up,play,down,down,down,down,down,play',260,
                 '--screenshot',Path('build/fetch.bmp'))
    assert 'index tracks=' not in log and 'art begin' not in log
    for name in ('menu','fetch'):
        with Image.open(f'build/{name}.bmp') as frame:
            frame.save(f'build/{name}.png')
    log=simulate(root,'play,down,up',200,'--screenshot',bmp)
    assert 'art begin' not in log and 'index tracks=' not in log
    log=simulate(root,'play,down,up',200)
    assert 'index tracks=' not in log
    stamp=cached.stat().st_mtime_ns
    log=simulate(root,'play,down:held,up:long',540)
    assert 'index tracks=' not in log and 'art begin' not in log
    assert cached.stat().st_mtime_ns==stamp
    im=Image.open(bmp)
    im.save('build/albums.png')
    assert max(im.getpixel((54,85)))>100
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
    log=simulate(root,'play,menu:long,play,down,play',215)
    assert re.search(r'track index=2 path=/:internal/Album \d/[01].wav',log)
    assert 'index tracks=' not in log
    for f in root.glob('state*.bin'):
        f.unlink()
    log=simulate(root,'play,up,play',260)
    played=re.findall(r'track index=\d+ path=/:internal/Album (\d)/([01]).wav',log)
    assert len(played)==2 and played[0][0]==played[1][0] and played[0][1]!=played[1][1]
    log=simulate(root,'menu,play,down:held,up:long',540)
    assert log.count('screen=14')>25
    for keys in ('power:held','power,power:held'):
        log=simulate(root,keys,340)
        assert 'power down at' in log and re.search(r'save pos=[1-9]\d* ',log)
    log=simulate(root,'power:held,power:held,menu,down,power:held',1050,'--charging')
    assert log.count('power down at')==2 and 'cmd=15 dark=0' in log
    (root/'Album 0/0.wav').unlink()
    (root/'Album 1/0.wav').write_bytes(b'broken')
    (root/'Album 2/bad.mp3').write_bytes(b'broken')
    assert update()==(2,1)
    index.write_bytes(b'bad')
    for f in root.glob('state*.bin'):
        f.unlink()
    log=simulate(root,'play,play:long')
    assert 'index tracks=12 albums=6 artists=1 error=0' in log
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
    log=simulate(root,'play',260)
    assert 'index tracks=7 albums=1 artists=1 error=0' in log
    data=(root/'index.bin').read_bytes()
    order=struct.unpack_from('<7H',data,19200)
    paths=[data[65536+n*512:65536+n*512+256].split(b'\0')[0] for n in order]
    assert paths==[f'/:internal/{n}.wav'.encode() for n in range(7,0,-1)]
    assert build(root,cache=cache)==(7,0)
    raw=(root/'.ferrite/albums.bin').read_bytes()
    album,artist,n,first,cover=RECORD.unpack_from(raw,20)
    assert album.rstrip(b'\0').decode()=='Сигнал' and artist.rstrip(b'\0').decode()=='Север'
    assert (n,first,cover)==(7,0,0)
    offset=20+2*RECORD.size+8*4
    expected=mosaic([Image.new('RGB',(40,40),color).tobytes() for color in colors[1:5]])
    assert raw[offset:offset+3200]==expected


def background_playback(root):
    root.mkdir()
    for i,color in enumerate(('red','green','blue')):
        folder=root/str(i)
        folder.mkdir()
        with wave.open(str(folder/'a.wav'),'wb') as audio:
            audio.setparams((2,2,44100,0,'NONE',''))
            audio.writeframes(bytes(44100*4*8))
        Image.new('RGB',(128,128),color).save(folder/'cover.jpg')
    # Verify a cold switch to the internal drive, then playback while the
    # worker completes the cache. Published 112px artwork must stay intact.
    shot=Path('build/background-playback.bmp')
    log=simulate(root,'down,play,play,play',340,'--screenshot',shot)
    m=re.search(r'track index=\d+ path=/:internal/([012])/a.wav',log)
    assert m and 'audio token=1 state=1' in log
    assert struct.unpack_from('<H',(root/'index.bin').read_bytes(),65536-512+32)==(3,)
    with Image.open(shot) as frame:
        rgb=frame.convert('RGB').getpixel((55,76))
        assert rgb.index(max(rgb))==int(m[1]) and max(rgb)>90, rgb


def volumes(root,card):
    root.mkdir()
    card.mkdir()
    assert 'index tracks=0 albums=0 artists=0 error=0' in simulate(root,'play')
    for drive in (card,root):
        album=drive/'Music'/drive.name
        album.mkdir(parents=True)
        with wave.open(str(album/'a.wav'),'wb') as audio:
            audio.setparams((2,2,44100,0,'NONE',''))
            audio.writeframes(bytes(44100*4))
        log=simulate(root,'play,play:long',220,'--card',card)
        n=1 if drive==card else 2
        assert f'index tracks={n} albums={n} artists=1 error=0' in log
    cache=root/'index.bin'
    log=simulate(root,'down,down,play,play,play,play',245,'--card',card)
    assert 'path=/Music/' in log
    for f in root.glob('state*.bin'):
        f.unlink()
    cache.write_bytes(b'broken')
    log=simulate(root,'play',200,'--card',card)
    assert 'index tracks=2 albums=2 artists=1 error=0' in log
    assert 'index tracks=1 albums=1 artists=1 error=0' in simulate(root,'play')
    cache.unlink()
    cache.mkdir()
    assert 'error=1' in simulate(root,'play')


if __name__=='__main__':
    start=monotonic()
    with TemporaryDirectory() as d:
        root=Path(d)/'Music'
        root.mkdir()
        check(root,Path(d)/'cache')
        background_playback(Path(d)/'playback')
        tagged(Path(d)/'tags',Path(d)/'cache')
        volumes(Path(d)/'internal',Path(d)/'sd')
    print(f'OK {monotonic()-start:.2f}s ETA 0')
