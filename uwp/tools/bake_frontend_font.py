# SPDX-License-Identifier: GPL-3.0-or-later
# Development helper only. Runtime rendering does not depend on Python or Pillow.
# Usage: python bake_frontend_font.py FONT_DIRECTORY OUTPUT_HEADER
import pathlib, sys
from PIL import Image, ImageFont, ImageDraw
root, output = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
characters = ' ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/.-:+'
fonts = [('body', 'DejaVuSans.ttf'), ('title', 'DejaVuSansCondensed-BoldOblique.ttf')]
lines = ['// Generated font masks. See third_party/DejaVu-LICENSE.txt.', '#pragma once', '#include <cstdint>', 'namespace msr::uwp::font_data {', 'struct Glyph { int x, y; unsigned w, h; float advance; unsigned offset, bytes; };', 'inline constexpr char characters[] = "'+characters+'";', 'inline constexpr float em = 48.0f;']
for name, filename in fonts:
    font = ImageFont.truetype(str(root / filename), 48)
    encoded, entries = [], []
    for char in characters:
        x0,y0,x1,y1 = font.getbbox(char, anchor='ls')
        w,h = max(1,x1-x0), max(1,y1-y0)
        image = Image.new('L', (w,h))
        ImageDraw.Draw(image).text((-x0,-y0), char, font=font, fill=255, anchor='ls')
        offset = len(encoded)
        for byte in image.tobytes():
            if len(encoded)>offset and encoded[-1]==byte and encoded[-2]<255:
                encoded[-2]+=1
            else:
                encoded.extend([1,byte])
        entries.append(f'{{{x0},{y0},{w},{h},{font.getlength(char):.4f}f,{offset},{len(encoded)-offset}}}')
    lines += [f'inline constexpr Glyph {name}_glyphs[] = {{', ',\n'.join(entries), '};', f'inline constexpr std::uint8_t {name}_runs[] = {{']
    lines += [','.join(map(str,encoded[i:i+48]))+',' for i in range(0,len(encoded),48)]
    lines += ['};']
lines += ['}']
output.write_text('\n'.join(lines)+'\n')
