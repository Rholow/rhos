#!/usr/bin/env python3
"""RhOS boot art for Hekate: bootlogo (720x1280, landscape art rotated for the portrait panel) and menu icon (192x192).
usage: mkbootart.py OUTDIR"""
import os, sys
from PIL import Image, ImageDraw, ImageFont, ImageFilter

out = sys.argv[1]; os.makedirs(out, exist_ok=True)
FONT = next(p for p in ("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", "/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf") if os.path.exists(p))
TURQ = (25, 211, 197)

def logo(draw, cx, cy, r, w):
    draw.arc([cx - r, cy - r, cx + r, cy + r], start=-90, end=210, fill=TURQ, width=w)
    d = max(2, r // 5); draw.ellipse([cx - d, cy - d, cx + d, cy + d], fill=TURQ)

# boot logo, drawn in landscape then rotated like the RhOS framebuffer (rotation 3)
L = Image.new("RGB", (1280, 720), (2, 5, 6))
glow = Image.new("RGB", (1280, 720), (0, 0, 0)); g = ImageDraw.Draw(glow)
g.ellipse([640 - 170, 300 - 170, 640 + 170, 300 + 170], fill=(10, 70, 66)); glow = glow.filter(ImageFilter.GaussianBlur(60))
L = Image.blend(L, glow, 0.9)
d = ImageDraw.Draw(L)
logo(d, 640, 290, 74, 16)
f = ImageFont.truetype(FONT, 76); t = "RhOS"; w = d.textlength(t, font=f); d.text((640 - w / 2, 400), t, font=f, fill=(232, 244, 243))
f2 = ImageFont.truetype(FONT.replace("-Bold", ""), 28); t2 = "Rholow OS"; w2 = d.textlength(t2, font=f2); d.text((640 - w2 / 2, 494), t2, font=f2, fill=(110, 140, 138))
L.transpose(Image.Transpose.ROTATE_90).save(os.path.join(out, "bootlogo_rhos.bmp"))

# Hekate menu icon
I = Image.new("RGB", (192, 192), (7, 17, 19)); di = ImageDraw.Draw(I)
di.rounded_rectangle([0, 0, 191, 191], radius=38, fill=(10, 30, 32))
logo(di, 96, 96, 56, 14)
I.save(os.path.join(out, "icon_rhos.bmp"))
L.save(os.path.join(out, "preview_bootlogo.png"))
print("ok")
