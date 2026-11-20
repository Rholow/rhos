#!/usr/bin/env python3
# qr.txt (line 1 = URL, then rows of 0/1) -> big PNG to scan from the PC screen
import sys, time, os
from PIL import Image
src, out = sys.argv[1], sys.argv[2]
for _ in range(60):
    if os.path.exists(src) and os.path.getsize(src) > 100: break
    time.sleep(1)
rows = [l.strip() for l in open(src).read().splitlines()[1:] if l.strip()]
n = len(rows); s = 12; q = 4
im = Image.new("RGB", ((n + 2 * q) * s, (n + 2 * q) * s), "white")
px = im.load()
for y, r in enumerate(rows):
    for x, c in enumerate(r):
        if c == "1":
            for dy in range(s):
                for dx in range(s): px[(x + q) * s + dx, (y + q) * s + dy] = (0, 0, 0)
im.save(out); print(out, n)
