"""Compile Ferrite translations into the engine's sector-aligned language slots."""
from pathlib import Path
from struct import pack
from time import monotonic
import json
import re
import sys

LANGS = ("ru", "en", "de", "ja", "es")
SOURCE = Path(__file__).resolve().parents[1]
CORE = SOURCE / ".deps/echopod/src/core/include/core"


def translations():
    rows = {}
    for line in (SOURCE/"firmware/assets/strings.txt").read_text().splitlines():
        if not line or line.startswith("#"):
            continue
        key, limit, *values = line.split("|")
        if key in rows or len(values)!=len(LANGS) or not all(values):
            raise ValueError(f"duplicate or incomplete translation: {key}")
        for value in values:
            if sorted(re.findall(r"\{\d+\}",value)) != sorted(re.findall(r"\{\d+\}",values[1])):
                raise ValueError(f"missing format argument: {key}")
            example = value.replace("{0}", "100" if key.endswith("UNPLUG") else "HIFIEC90.IMG")
            if key.startswith("STR_USB_"):
                example=re.sub(r"\{\d+\}", "4800" if key=="STR_USB_COUNTERS" else "44.1",value)
            if key=="STR_UPDATE_INVALID_IMAGE":
                example += " (E99/99/99)"
            if sum(1+(ord(c)>=0x2e80) for c in example)>int(limit):
                raise ValueError(f"{key} does not fit: {example}")
        rows[key] = values
    return rows


def rasterize(chars, dest):
    # Optional regeneration, like raster_font.py. Pin the JP face, not the
    # default Chinese glyph variants. Ordinary builds read the bundled rows.
    from PIL import Image, ImageDraw, ImageFont
    face = ImageFont.truetype("/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",16,index=0)
    if "CJK JP" not in face.getname()[0]:
        raise ValueError("expected Japanese font")
    lines = ["# Noto Sans CJK JP, OFL 1.1. Rebuild: python tools/languages.py --raster"]
    for c in sorted(chars):
        tile = Image.new("L",(16,16))
        ImageDraw.Draw(tile).text((0,14),c,font=face,anchor="ls",fill=255)
        bitmap = [sum(1<<x for x in range(16) if tile.getpixel((x,y))>=98) for y in range(16)]
        if not any(bitmap):
            raise ValueError(c)
        lines.append(c+" "+pack("<16H",*bitmap).hex())
    dest.write_text("\n".join(lines)+"\n")


def bundle(ids, words, glyphs, i):
    offsets = bytearray()
    data = bytearray(1)
    for key in ids:
        value = words[key][i] if key in words else ""
        offsets.extend(pack("<H",len(data) if value else 0))
        if value:
            data.extend(value.encode()+b"\0")
    data.extend(bytes(len(data)%2))
    size = 12+len(offsets)+len(data)
    blob = bytearray(pack("<4sHHI",b"ELNG",1,len(ids),size))+offsets+data
    # Only Japanese needs the full UI atlas; the picker always shows 日本語.
    for c,bitmap in sorted(glyphs.items()):
        if i==LANGS.index("ja") or c in "日本語":
            blob.extend(pack("<H",ord(c))+bitmap)
    digest = 2166136261
    for b in blob:
        digest = ((digest^b)*16777619)&0xffffffff
    blob.extend(pack("<I",digest))
    if len(blob)>0x3000:
        raise ValueError(f"{LANGS[i]} exceeds LANGUAGE_RAM")
    return blob


def main():
    start = monotonic()
    words = translations()
    chars = {c for row in words.values() for word in row for c in word if ord(c)>=0x2e80}
    chars.update("日本語")
    atlas = SOURCE/"firmware/assets/japanese.txt"
    if sys.argv[1]=="--raster":
        rasterize(chars,atlas)
        print(f"{len(chars)} glyphs, {monotonic()-start:.2f}s ETA 0")
        return
    glyphs = {line[0]:bytes.fromhex(line[2:]) for line in atlas.read_text().splitlines()
              if not line.startswith("#")}
    if chars-glyphs.keys() or any(len(b)!=32 for b in glyphs.values()):
        raise ValueError("rebuild Japanese atlas with --raster")
    # Keep upstream StringId values stable for board and overlay calls. The
    # stock app isn't linked, so its unused IDs share a single empty string.
    files = re.findall(r'#include "core/(.+)"',(CORE/"strings_all.def").read_text())
    ids = [key for name in files for key in re.findall(r'^STRING\((\w+),',(CORE/name).read_text(),re.M)]
    for key in words:
        if key.startswith("UI_"):
            ids.append(key)
        elif key not in ids:
            raise ValueError(key)
    out = Path(sys.argv[1])
    (out/"core").mkdir(parents=True,exist_ok=True)
    header = "".join(f'STRING({k}, {json.dumps(words[k][1] if k in words else "",ensure_ascii=False)})\n'
                     for k in ids)
    target = out/"core/strings_all.def"
    if not target.exists() or target.read_text()!=header:
        target.write_text(header)
    # Keep every additional ELNG slot valid, including those outside the UI.
    for path in (SOURCE/'.deps/echopod/src/lang/packs').glob('*.bin'):
        if path.stem in LANGS:
            continue
        blob=path.read_bytes()
        if not blob.startswith(b'ELNG'):
            raise ValueError(path)
        body=blob[:-4].replace(b'EchoPod',b'Ferrite')
        digest=2166136261
        for b in body:
            digest=((digest^b)*16777619)&0xffffffff
        (out/path.name).write_bytes(body+pack('<I',digest))
    for i,lang in enumerate(LANGS):
        blob = bundle(ids,words,glyphs,i)
        (out/f"{lang}.bin").write_bytes(blob)
        elapsed = monotonic()-start
        print(f"{lang}: {len(blob)} B, {i+1}/5 {(i+1)*20}% {elapsed:.3f}s "
              f"ETA {elapsed*(4-i)/(i+1):.3f}s",flush=True)


if __name__=="__main__":
    main()
