#!/usr/bin/env bash
# Instala o que os testes dos apps no PC usam (Ubuntu/Debian). Usado pelo workflow build e pelo preparar-nuvem.sh.
set -euo pipefail
R=(); [ "$(id -u)" = 0 ] || R=(sudo)
"${R[@]}" apt-get update -qq
"${R[@]}" apt-get install -y -qq --no-install-recommends gcc gcc-mipsel-linux-gnu libcurl4-openssl-dev libjansson-dev libminizip-dev \
  zlib1g-dev libsdl2-dev libsdl2-ttf-dev libsdl2-image-dev fonts-dejavu-core python3-pil python3-pip curl > /dev/null
# Só o teste do QR Code usa (rhtransfer/testes/tela-pc.sh). No sistema, porque os testes rodam com python3 -I.
python3 -I -c 'import cv2' 2>/dev/null ||
  "${R[@]}" python3 -m pip install -q --break-system-packages opencv-python-headless==4.10.0.84
