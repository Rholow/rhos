#!/bin/bash
# Quadros do vídeo do teste da 1.0.1
set -e
cd /mnt/c/SGO_Work/video_teste2
command -v ffmpeg >/dev/null || { echo "sem ffmpeg"; exit 2; }
rm -rf frames; mkdir frames
ffprobe -v error -show_entries format=duration -of csv=p=0 teste_101.mp4
ffmpeg -v error -i teste_101.mp4 -vf "fps=1,scale=480:-2" frames/f%03d.jpg
ls frames | wc -l
python3 - <<'EOF'
import os
from PIL import Image, ImageDraw
fs=sorted(os.listdir('frames'))
im0=Image.open('frames/'+fs[0]); w,h=im0.size
cols=8
for s in range(0,len(fs),32):
    chunk=fs[s:s+32]; rows=(len(chunk)+cols-1)//cols
    sheet=Image.new('RGB',(w*cols,h*rows))
    for i,f in enumerate(chunk):
        im=Image.open('frames/'+f); d=ImageDraw.Draw(im); d.text((6,6),f[1:4]+'s',fill=(255,255,0))
        sheet.paste(im,((i%cols)*w,(i//cols)*h))
    sheet.save(f'sheet_{s:03d}.jpg',quality=85)
    print('sheet',s,sheet.size)
EOF
