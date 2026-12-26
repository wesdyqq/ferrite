"""Rebuild the bundled 1-bit terminal font from JetBrains Mono (OFL 1.1)."""
from pathlib import Path
from time import monotonic

from PIL import Image, ImageDraw, ImageFont


start = monotonic()
chars = [*range(32, 127), *range(0x410, 0x450), 0x401, 0x451, 0x2026, 0xb1, 0x2014]
chars.extend(map(ord, "ÄÖÜßäöüÁÉÍÓÚÑáéíóúñ"))
print("0/3 0%, 0s, ETA: пока неизвестно", flush=True)
with Path("firmware/assets/mono.inc").open("w") as out:
    print("// JetBrains Mono subset. See OFL.txt and tools/raster_font.py.", file=out)
    for i, (w, h, size, weight) in enumerate(((8, 16, 13, "Medium"), (10, 20, 16, "Bold"),
                                             (12, 24, 20, "Bold")), 1):
        face = ImageFont.truetype(f"/usr/share/fonts/TTF/JetBrainsMonoNerdFontMono-{weight}.ttf", size)
        section = " ECHO_RESIDENT" if w>=10 else ""
        print(f"static const uint8_t mono{w}[]{section} = {{", file=out)
        for ch in chars:
            tile = Image.new("L", (w, h))
            draw = ImageDraw.Draw(tile)
            draw.text((0, h - h//5 - 1), chr(ch), font=face, anchor="ls", fill=255)
            rows = [sum(1 << x for x in range(w) if tile.getpixel((x, y)) >= 96) for y in range(h)]
            # Each glyph is byte-aligned. Even the widest row spans at most two bytes.
            packed = sum(row << (w*y) for y, row in enumerate(rows)).to_bytes(w*h//8, "little")
            print("    " + ",".join(map(str, packed)) + ",", file=out)
        print("    1 // guard byte and resident-table marker\n};", file=out)
        out.flush()
        t = monotonic() - start
        print(f"{i}/3 {100*i/3:.0f}%, {t:.2f}s, ETA {t*(3-i)/i:.2f}s", flush=True)
