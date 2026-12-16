#!/usr/bin/env bash
# RH Transfer — compila o .nro e deixa só a versão nova em rhpack/build/.
set -euo pipefail
cd "$(dirname "$0")"
RAIZ="$(cd ../../.. && pwd)"
export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
if [ ! -d "$DEVKITPRO/libnx" ]; then
    echo "devkitPro não encontrado: rode tools/preparar-nuvem.sh" >&2
    exit 1
fi
make -j"$(nproc)"
mkdir -p "$RAIZ/rhpack/build"
rm -f "$RAIZ"/rhpack/build/rh-transfer*.nro "$RAIZ"/rhpack/build/rhtransfer*.nro
cp rh-transfer.nro "$RAIZ/rhpack/build/rh-transfer.nro"
ls -l "$RAIZ/rhpack/build/rh-transfer.nro"
sha256sum "$RAIZ/rhpack/build/rh-transfer.nro"
