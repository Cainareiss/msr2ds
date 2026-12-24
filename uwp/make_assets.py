# SPDX-License-Identifier: GPL-3.0-or-later
"""Generate the original geometric package icons. Standard library only."""
import pathlib, struct, zlib
def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xffffffff)
def icon(w, h):
    rows = bytearray()
    for y in range(h):
        rows.append(0)
        for x in range(w):
            d = abs(x - w / 2) + abs(y - h / 2)
            color = (35, 195, 200) if h * .20 < d < h * .32 else (22, 37, 54)
            rows.extend((*color, 255))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b"")
root = pathlib.Path(__file__).parent / "Assets"
root.mkdir(exist_ok=True)
for name, w, h in [("StoreLogo",50,50),("Logo150",150,150),("Logo44",44,44),("WideLogo",310,150),("Splash",620,300)]:
    (root / (name + ".png")).write_bytes(icon(w,h))
