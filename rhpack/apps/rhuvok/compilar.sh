#!/usr/bin/env bash
# rh-uv-ok (sysmodule do sinal do undervolt, D3-62): compila e deixa só a versão nova em rhpack/build/.
# Sai em rhpack/build/atmosphere/contents/4200000000525548/ (exefs.nsp e flags/boot2.flag), o mesmo caminho do microSD.
set -euo pipefail
cd "$(dirname "$0")"
RAIZ="$(cd ../../.. && pwd)"
export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
if [ ! -d "$DEVKITPRO/libnx" ]; then
    echo "devkitPro não encontrado: rode tools/preparar-nuvem.sh (no Actions, a imagem devkitpro/devkita64 já traz)" >&2
    exit 1
fi
make -j"$(nproc)"
DEST="$RAIZ/rhpack/build/atmosphere/contents/4200000000525548"
rm -rf "$DEST"
mkdir -p "$DEST/flags"
cp rh-uv-ok.nsp "$DEST/exefs.nsp"
: > "$DEST/flags/boot2.flag"
ls -l "$DEST/exefs.nsp"
sha256sum "$DEST/exefs.nsp"
