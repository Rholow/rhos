#!/usr/bin/env bash
# RhOS: baixa no PC, conferido pelos mesmos hashes do código em Rust, tudo o que vai DENTRO da imagem
# para o 1º boot não depender da internet (pedido do dono, 20/11/2026):
#   - cliente Steam ARM64 1776387948 (43 pacotes da lista da Valve)          → pre/steam
#   - Proton ARM64 A57, VKD3D-Proton 2.3.1 e DXVK-Sarek 1.14.1                → pre/proton
#   - Android (LineageOS 20 GAPPS + vendor MAINLINE) já extraído             → pre/waydroid-extra/images
# Usa o rhos do PC (system/rhos, cargo build --release). Rodar sem root; o image/build.sh copia daqui.
# Não é Git: os arquivos (proprietários da Valve/Google inclusive) ficam só em $PRE, para uso próprio.
#   image/pre.sh            # PRE=~/rhos-build/pre
# Rollback: apagar $PRE (a imagem volta a baixar no 1º boot).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PRE="${PRE:-$HOME/rhos-build/pre}"
H="$ROOT/system/rhos/target/release/rhos"
[ -x "$H" ] || { echo "pre: falta o rhos do PC (cd system/rhos && cargo build --release)" >&2; exit 1; }
mkdir -p "$PRE"
# no PC nada vem "da imagem": força o download
export RHOS_PRE=/nao-existe RHOS_WD_PRE=/nao-existe

echo "pre: Steam (952 MiB)"
RHOS_CACHE="$PRE/steam" RHOS_STEAM_LISTA="$ROOT/services/steam-runtime/cliente-steam-1776387948.lista" \
  "$H" steam-cliente baixar

echo "pre: Proton A57 e camadas DirectX"
"$H" proton pre "$PRE/proton"

echo "pre: Android (LineageOS 20)"
if [ -s "$PRE/waydroid-extra/images/system.img" ] && [ -s "$PRE/waydroid-extra/images/vendor.img" ]; then
  echo "pre: Android já extraído em $PRE/waydroid-extra/images"
else
  RHOS_WD_EXTRA="$PRE/waydroid-extra" RHOS_ETC="$PRE/etc" RHOS_CACHE="$PRE/waydroid-zips" \
    RHOS_WAYDROID=/nao-existe "$H" waydroid-imagem instalar
fi
rm -rf "$PRE/waydroid-extra/images.anterior"

du -sh "$PRE"/steam "$PRE"/proton "$PRE"/waydroid-extra/images/* "$PRE"/waydroid-zips 2>/dev/null
echo "pre: pronto em $PRE"
