#!/usr/bin/env python3
# Rewrites Hekate boot art as 32-bit BMP (BGRA, BI_RGB, bottom-up): Hekate ignores 24-bit images and shows its
# own logo instead (seen on the console: "HEKATE - IPL" screen instead of the RhOS logo).
import sys, struct
from PIL import Image
for path in sys.argv[1:]:
    im = Image.open(path).convert("RGBA")
    w, h = im.size
    px = im.tobytes("raw", "BGRA")
    rows = [px[y * w * 4:(y + 1) * w * 4] for y in range(h)][::-1]     # bottom-up
    data = b"".join(rows)
    hdr = struct.pack("<2sIHHI", b"BM", 54 + len(data), 0, 0, 54)
    info = struct.pack("<IiiHHIIiiII", 40, w, h, 1, 32, 0, len(data), 2835, 2835, 0, 0)
    open(path, "wb").write(hdr + info + data)
    print(path, w, "x", h, "32 bits")
