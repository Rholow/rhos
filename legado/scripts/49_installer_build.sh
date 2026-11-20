#!/bin/bash
# Builds "Instalar RhOS.exe" (Windows x64, self-contained single file) from sgo-os/installer.
set -euo pipefail
S=/mnt/c/SGO_Work/sgo-os/installer; W=~/rhos-installer; DN=$HOME/dotnet
export DOTNET_ROOT=$DN PATH=$DN:$PATH DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1
rm -rf $W; mkdir -p $W; cp $S/*.cs $S/*.csproj $S/app.manifest $W/
python3 - $W/rhos.ico <<'EOF'
import sys
from PIL import Image, ImageDraw
imgs = []
for s in (256, 64, 48, 32, 16):
    im = Image.new("RGBA", (s, s), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
    d.rounded_rectangle([0, 0, s - 1, s - 1], radius=s // 5, fill=(7, 17, 19, 255))
    m = s * 0.2; w = max(2, s // 9)
    d.arc([m, m, s - m, s - m], start=-90, end=210, fill=(25, 211, 197, 255), width=w)
    c = s / 2; r = max(1, s // 14); d.ellipse([c - r, c - r, c + r, c + r], fill=(25, 211, 197, 255))
    imgs.append(im)
imgs[0].save(sys.argv[1], sizes=[(i.width, i.height) for i in imgs])
EOF
cd $W
dotnet publish -c Release -o $W/out > publish.log 2>&1 || { grep -E "error" publish.log | head -20; tail -5 publish.log; exit 1; }
grep -c "warning" publish.log || true
ls -l "$W/out"; sha256sum "$W/out/Instalar RhOS.exe"
echo INSTALLER_DONE
