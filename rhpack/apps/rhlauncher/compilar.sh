#!/usr/bin/env bash
# RH Launcher — compila o hbmenu.nro e deixa só a versão nova em rhpack/build/.
# Sai em rhpack/build/hbmenu.nro (o mesmo caminho da raiz do microSD).
set -euo pipefail
cd "$(dirname "$0")"
RAIZ="$(cd ../../.. && pwd)"
export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
if [ ! -d "$DEVKITPRO/libnx" ]; then
    echo "devkitPro não encontrado: rode tools/preparar-nuvem.sh (no Actions, a imagem devkitpro/devkita64 já traz)" >&2
    exit 1
fi
make -j"$(nproc)"
DEST="$RAIZ/rhpack/build"
mkdir -p "$DEST"
rm -f "$DEST"/hbmenu*.nro "$DEST"/rhlauncher*.nro "$DEST"/rh-launcher*.nro
cp hbmenu.nro "$DEST/hbmenu.nro"
ls -l "$DEST/hbmenu.nro"
sha256sum "$DEST/hbmenu.nro"
