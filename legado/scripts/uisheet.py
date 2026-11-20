"""Folha de contato das capturas da interface: uisheet.py PASTA SAIDA [colunas]"""
import os, sys
from PIL import Image, ImageDraw
d, out = sys.argv[1], sys.argv[2]
cols = int(sys.argv[3]) if len(sys.argv) > 3 else 3
fs = sorted(f for f in os.listdir(d) if f.startswith("r") and f.endswith(".png"))
w, h = 640, 360
rows = (len(fs) + cols - 1) // cols
s = Image.new("RGB", (w * cols, h * rows))
for i, f in enumerate(fs):
    im = Image.open(os.path.join(d, f)).resize((w, h), Image.LANCZOS)
    ImageDraw.Draw(im).text((8, 340), f[:-4], fill=(255, 255, 0))
    s.paste(im, ((i % cols) * w, (i // cols) * h))
s.save(out, quality=90)
print(out, len(fs))
