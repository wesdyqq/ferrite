"""Build the Echo Mini's read-only album catalogue on a mounted drive."""
import argparse
import base64
import hashlib
import io
import os
from pathlib import Path
import sqlite3
import struct
import tempfile
import time
from functools import lru_cache

import mutagen
from mutagen.flac import Picture
from PIL import Image, ImageOps

FORMATS = {'.mp3', '.flac', '.ogg', '.opus', '.m4a', '.wav'}
RECORD = struct.Struct('<80s64sIII')


def thumbnail(raw):
    with Image.open(io.BytesIO(raw)) as im:
        if im.width * im.height > 32_000_000:
            raise ValueError('oversize image')
        im.draft('RGB', (40, 40))
        return ImageOps.pad(im.convert('RGB'), (40, 40)).tobytes()


def metadata(path, side, db):
    album, artist, disc, number = path.parent.name, '—', 0, 0
    raw = None
    try:
        audio = mutagen.File(path)
        tags = audio.tags or {}

        def first(*keys):
            for key in keys:
                v = tags.get(key)
                if v:
                    return str(v[0] if isinstance(v, list) else v).strip()
            return ''

        album = first('album', 'TALB', '©alb') or album
        artist = first('albumartist', 'TPE2', 'aART', 'artist', 'TPE1', '©ART') or artist
        def ordinal(*keys):
            s = first(*keys).strip('(').split(',')[0].split('/')[0]
            return int(s) if s.isdecimal() and len(s) < 8 else 0
        disc = ordinal('discnumber', 'TPOS', 'disk')
        number = ordinal('tracknumber', 'TRCK', 'trkn')
        if getattr(audio, 'pictures', None):
            raw = audio.pictures[0].data
        elif tags.get('covr'):
            raw = tags['covr'][0]
        elif hasattr(tags, 'getall') and tags.getall('APIC'):
            raw = tags.getall('APIC')[0].data
        elif tags.get('metadata_block_picture'):
            raw = Picture(base64.b64decode(tags['metadata_block_picture'][0])).data
    except (mutagen.MutagenError, ValueError, TypeError, AttributeError, IndexError, KeyError):
        pass
    for candidate in (raw, side):
        if not candidate:
            continue
        try:
            data = candidate.read_bytes() if isinstance(candidate, Path) else candidate
            key = hashlib.sha256(data).digest()
            if not db.execute('select 1 from art where key=?', (key,)).fetchone():
                db.execute('insert into art values (?,?)', (key, thumbnail(data)))
            return album, artist, disc, number, key
        except (ValueError, Image.DecompressionBombError, OSError, SyntaxError):
            continue
    return album, artist, disc, number, None


@lru_cache(maxsize=1)
def missing_art():
    return struct.pack('<1600H', *(0xbdf7 if 16 <= x*x+y*y <= 150 or
                       1180 <= x*x+y*y <= 1300 else 0x2104
                       for y in range(-39,40,2) for x in range(-39,40,2)))


def mosaic(images):
    if not images:
        # A neutral record with a spindle hole, shared by every missing sleeve.
        return missing_art()
    if len(images) == 1:
        rgb = images[0]
    else:
        result = Image.new('RGB', (40, 40))
        for i in range(4):
            tile = Image.frombytes('RGB', (40, 40), images[i % len(images)])
            result.paste(tile.resize((20, 20)), (i % 2 * 20, i // 2 * 20))
        rgb = result.tobytes()
    return struct.pack('<1600H', *((r >> 3) << 11 | (g >> 2) << 5 | b >> 3
                                  for r, g, b in zip(*[iter(rgb)] * 3)))


def field(s, n):
    return s.encode('utf8', 'replace')[:n-1].decode('utf8', 'ignore').encode()


def publish(db, dest):
    groups = {}
    for title, artist, path, key in db.execute(
            'select album,artist,path,art from tracks order by artist,album,disc,num,path'):
        groups.setdefault((artist, title), []).append((path, key))
    offsets, paths, covers = [], bytearray(), {}
    with tempfile.NamedTemporaryFile(dir=dest.parent, delete=False) as out:
        tmp = Path(out.name)
        try:
            total = sum(map(len, groups.values()))
            artists = {}
            for i, (artist, _) in enumerate(groups):
                artists.setdefault(artist, [i,0])[1] += 1
            out.write(struct.pack('<4sIIII', b'FAL2', len(groups), total, RECORD.size,len(artists)))
            artist_covers = {}
            for (artist, title), tracks in groups.items():
                unique = []
                for key in dict.fromkeys(k for _, k in tracks if k):
                    rgb, = db.execute('select rgb from art where key=?', (key,)).fetchone()
                    if rgb not in unique:
                        unique.append(rgb)
                    if len(unique) == 4:
                        break
                cover = mosaic(unique)
                index = covers.setdefault(cover, len(covers))
                artist_covers.setdefault(artist,index)
                out.write(RECORD.pack(field(title, 80), field(artist, 64),
                                      len(tracks), len(offsets), index))
                for path, _ in tracks:
                    offsets.append(len(paths))
                    paths.extend(path.encode() + b'\0')
            for artist,(first,count) in artists.items():
                out.write(RECORD.pack(field(artist,80),b'',count,first,artist_covers[artist]))
            start = out.tell() + 4*(total+1) + len(covers)*3200
            offsets.append(len(paths))
            out.write(struct.pack(f'<{total+1}I', *(start+x for x in offsets)))
            for cover in covers:
                out.write(cover)
            out.write(paths)
            out.flush()
            os.fsync(out.fileno())
            out.close()
            os.replace(tmp, dest)
        finally:
            tmp.unlink(missing_ok=True)


def build(root, card=None, cache=None):
    start = time.monotonic()
    dest = root / '.ferrite' / 'albums.bin'
    dest.parent.mkdir(exist_ok=True)
    if cache is None:
        cache = Path.home()/'.cache'/'ferrite'
    cache.mkdir(parents=True, exist_ok=True)
    identity = hashlib.sha256(str(('FAL2',root.resolve(), card and card.resolve())).encode()).hexdigest()
    db = sqlite3.connect(cache / (identity+'.sqlite'))
    db.executescript('''
        create table if not exists tracks(path text primary key, stamp, album, artist, disc, num, art);
        create table if not exists art(key blob primary key, rgb blob);
        create temp table seen(path text primary key);
    ''')
    def fail(e):
        raise e
    def stamp(p):
        st = p.stat()
        return st.st_size, st.st_mtime_ns
    changed = skipped = 0
    with db:
        for base, prefix in [(root, '/:internal/'), (card, '/')]:
            if base is None:
                continue
            for directory, dirs, names in os.walk(base, onerror=fail):
                dirs[:] = [d for d in dirs if not d.startswith('.')]
                folder = Path(directory)
                side = next((folder/n for n in ('cover.jpg', 'cover.png', 'folder.jpg')
                             if n in names and not (folder/n).is_symlink()), None)
                side_id = side and (side.name, stamp(side))
                for name in names:
                    p = folder/name
                    if name.startswith('.') or p.suffix.lower() not in FORMATS or p.is_symlink():
                        continue
                    path = prefix + p.relative_to(base).as_posix()
                    if len(path.encode()) >= 256:
                        skipped += 1
                        continue
                    sig = repr((stamp(p), side_id))
                    db.execute('insert into seen values (?)', (path,))
                    if db.execute('select stamp from tracks where path=?', (path,)).fetchone() == (sig,):
                        continue
                    db.execute('insert or replace into tracks values (?,?,?,?,?,?,?)',
                               (path, sig, *metadata(p, side, db)))
                    changed += 1
        deleted = db.execute('delete from tracks where path not in seen').rowcount
        db.execute('delete from art where key not in (select art from tracks where art is not null)')
        if changed or deleted or not dest.exists() or db.execute(
                'select 1 from sqlite_master where name="output"').fetchone() is None or (
                db.execute('select stamp from output').fetchone() != (repr(stamp(dest)),)):
            publish(db, dest)
            db.execute('create table if not exists output(stamp)')
            db.execute('delete from output')
            db.execute('insert into output values (?)', (repr(stamp(dest)),))
    db.close()
    print(f'{changed=} {deleted=} {skipped=} {time.monotonic()-start:.3f}s', flush=True)
    return changed, deleted


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('internal', type=Path)
    parser.add_argument('--card', type=Path)
    args = parser.parse_args()
    build(args.internal, args.card)
