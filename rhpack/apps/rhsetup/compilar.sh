#!/usr/bin/env bash
# RH Setup — compila o .nro e deixa só a versão nova em rhpack/build/.
# Sai em rhpack/build/switch/rhsetup/rhsetup.nro (o mesmo caminho do microSD).
set -euo pipefail
cd "$(dirname "$0")"
RAIZ="$(cd ../../.. && pwd)"
export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
if [ ! -d "$DEVKITPRO/libnx" ]; then
    echo "devkitPro não encontrado: rode tools/preparar-nuvem.sh (no Actions, a imagem devkitpro/devkita64 já traz)" >&2
    exit 1
fi
make -j"$(nproc)"
DEST="$RAIZ/rhpack/build/switch/rhsetup"
mkdir -p "$DEST"
rm -f "$RAIZ"/rhpack/build/rhsetup*.nro "$DEST"/*.nro
cp rhsetup.nro "$DEST/rhsetup.nro"
ls -l "$DEST/rhsetup.nro"
sha256sum "$DEST/rhsetup.nro"
