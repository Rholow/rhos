#!/bin/bash
# Extract frames from the user's test video into contact sheets.
IN="/mnt/c/Users/Usuario/Downloads/WhatsApp Video 2026-11-17 at 22.16.07.mp4"
O=/mnt/c/SGO_Work/shots/video1; rm -rf $O; mkdir -p $O/f
command -v ffmpeg >/dev/null || { echo "sem ffmpeg"; exit 1; }
ffprobe -v error -show_entries format=duration:stream=width,height,r_frame_rate -of default=nw=1 "$IN"
ffmpeg -v error -i "$IN" -vf "fps=1,scale=360:-2" $O/f/%04d.png
N=$(ls $O/f | wc -l); echo "quadros: $N"
python3 - $O <<'EOF'
import sys, os
from PIL import Image, ImageDraw
o = sys.argv[1]; fs = sorted(os.listdir(o + "/f"))
per = 12
for s in range(0, len(fs), per):
    ims = [Image.open(f"{o}/f/{f}") for f in fs[s:s+per]]
    w, h = ims[0].size; cols = 4; rows = (len(ims) + cols - 1) // cols
    sheet = Image.new("RGB", (w * cols, h * rows), "black"); d = ImageDraw.Draw(sheet)
    for i, im in enumerate(ims):
        x, y = (i % cols) * w, (i // cols) * h; sheet.paste(im, (x, y)); d.text((x + 4, y + 4), f"{s+i+1}s", fill="yellow")
    sheet.save(f"{o}/sheet_{s//per:02d}.jpg", quality=80)
print(sorted(f for f in os.listdir(o) if f.startswith("sheet")))
EOF
