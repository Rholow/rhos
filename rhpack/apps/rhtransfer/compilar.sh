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
# Destino "Jogos do RH-Emu": a lista dos consoles sai do rhemu/consoles.json (D3-12).
python3 -I gerar-consoles.py
make -j"$(nproc)"
# No caminho da estrutura do pack (o mesmo do microSD): build/switch/rh-transfer/rh-transfer.nro
DEST="$RAIZ/rhpack/build/switch/rh-transfer"
mkdir -p "$DEST"
rm -f "$RAIZ"/rhpack/build/rh-transfer*.nro "$RAIZ"/rhpack/build/rhtransfer*.nro "$DEST"/*.nro
cp rh-transfer.nro "$DEST/rh-transfer.nro"
ls -l "$DEST/rh-transfer.nro"
sha256sum "$DEST/rh-transfer.nro"
