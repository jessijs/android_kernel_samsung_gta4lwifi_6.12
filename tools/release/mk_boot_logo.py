#!/usr/bin/env python3
"""Turn a 2000x1200 landscape PNG into drivers/gpu/drm/msm/msm_boot_logo.bin.

The panel is 1200x2000 portrait; the logo is stored rotated so it reads right
in landscape. Only the box that is not black is kept: a header of eight
little-endian u16 (panel w, h, box x, y, w, h, two zeros), then the box as raw
deflate of packed blue, green, red.

usage: mk_boot_logo.py boot_logo.png msm_boot_logo.bin   (needs Pillow)
"""
import struct
import sys
import zlib
from PIL import Image

src, out = sys.argv[1:3]
L = Image.open(src).convert('RGB')
assert L.size == (2000, 1200), L.size
P = L.transpose(Image.ROTATE_270)  # P(x, y) = L(y, 1199 - x)
x0, y0, x1, y1 = P.getbbox()
r, g, b = P.crop((x0, y0, x1, y1)).split()
raw = Image.merge('RGB', (b, g, r)).tobytes()
c = zlib.compressobj(9, zlib.DEFLATED, -15)
data = struct.pack('<8H', *P.size, x0, y0, x1 - x0, y1 - y0, 0, 0)
data += c.compress(raw) + c.flush()
open(out, 'wb').write(data)
print(out, len(data), 'bytes, box', (x0, y0, x1, y1))
