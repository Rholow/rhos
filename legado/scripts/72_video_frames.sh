#!/bin/bash
# Extract frames (1 fps) of the user's test videos into contact sheets: 72_video_frames.sh <out-name> <video>...
O=/mnt/c/SGO_Work/shots/$1; shift
rm -rf $O; mkdir -p $O
command -v ffmpeg >/dev/null || { echo "sem ffmpeg"; exit 1; }
k=0
for IN in "$@"; do
  k=$((k+1)); mkdir -p $O/v$k
  echo "== v$k: $(basename "$IN")"; ffprobe -v error -show_entries format=duration:stream=width,height -of default=nw=1 "$IN" | tr '\n' ' '; echo
  ffmpeg -v error -i "$IN" -vf "fps=1,scale=400:-2" $O/v$k/%04d.png
  python3 - $O/v$k $O/v${k} <<'EOF'
import sys, os
from PIL import Image, ImageDraw
d = sys.argv[1]; fs = sorted(f for f in os.listdir(d) if f.endswith('.png'))
per = 12
for s in range(0, len(fs), per):
    ims = [Image.open(f"{d}/{f}") for f in fs[s:s+per]]
    w, h = ims[0].size; cols = 4; rows = (len(ims) + cols - 1) // cols
    sheet = Image.new("RGB", (w * cols, h * rows), "black"); dr = ImageDraw.Draw(sheet)
    for i, im in enumerate(ims):
        x, y = (i % cols) * w, (i // cols) * h; sheet.paste(im, (x, y)); dr.text((x + 4, y + 4), f"{s+i+1}s", fill="yellow")
    sheet.save(f"{sys.argv[2]}_sheet_{s//per:02d}.jpg", quality=80)
print(len(fs), "quadros")
EOF
done
ls $O
