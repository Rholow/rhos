#!/usr/bin/env python3
"""RhOS loading animation for the Android container (replaces LineageOS's bootanimation.zip while an Android app
starts): black screen, turquoise RhOS ring turning, "RhOS" below. usage: mkbootanim.py OUT.zip"""
import io, math, sys, zipfile
from PIL import Image, ImageDraw

W, H, FPS, N = 1280, 720, 30, 36
TURQ, LIGHT = (25, 211, 197), (120, 240, 230)
out = sys.argv[1]
S = 3                                   # supersampling for smooth edges
z = zipfile.ZipFile(out, "w", zipfile.ZIP_STORED)
z.writestr("desc.txt", f"{W} {H} {FPS}\np 0 0 part0\n")
for i in range(N):
    big = Image.new("RGB", (W * S, H * S), (0, 0, 0))
    d = ImageDraw.Draw(big)
    cx, cy, r, t = W * S // 2, (H // 2 - 30) * S, 56 * S, 13 * S
    a0 = i * 360.0 / N
    d.arc([cx - r, cy - r, cx + r, cy + r], start=a0 - 90 + 40, end=a0 - 90 + 330, fill=TURQ, width=t)
    an = math.radians(a0 + 330 - 90)
    rr = r - t / 2
    px, py = cx + math.cos(an) * rr, cy + math.sin(an) * rr
    d.ellipse([px - 9 * S, py - 9 * S, px + 9 * S, py + 9 * S], fill=LIGHT)
    im = big.resize((W, H), Image.LANCZOS)
    b = io.BytesIO(); im.save(b, "PNG", optimize=True)
    z.writestr(f"part0/{i:03d}.png", b.getvalue())
z.close()
print(out, N, "quadros")
