#!/usr/bin/env bash
# Testa o RH Updater no PC (Linux), sem o console: compila a lógica do updater (updater.c,
# github.c, rede.c, zipx.c, regras.c, ...) com -DRHL_TESTE_PC e roda os cenários de
# testes/updater-pc.py contra um GitHub falso (testes/servidor-falso.py) e um microSD falso.
# A tela não entra aqui (ver testes/tela-pc.sh). Nada sai para a internet.
# Precisa: gcc, libcurl4-openssl-dev, libjansson-dev, libminizip-dev, zlib1g-dev, python3.
set -euo pipefail
APP="$(cd "$(dirname "$0")/.." && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
S="$APP/source"
gcc -Wall -Wextra -Wno-format-truncation -O2 -DRHL_TESTE_PC -I"$S" -o "$T/motorista" \
    "$APP/testes/updater-driver.c" "$S/updater.c" "$S/updater_ini.c" "$S/util.c" "$S/github.c" \
    "$S/rede.c" "$S/zipx.c" "$S/sistema.c" "$S/firmware.c" "$S/regras.c" "$S/registro.c" "$S/meusapps.c" \
    -lcurl -ljansson -lminizip -lz -lpthread
python3 -I "$APP/testes/updater-pc.py" "$T/motorista" "$T" "$APP/../../sd-overlay/switch/rh-launcher"
