#!/usr/bin/env bash
# RH Setup — a tela "Nuvem do RH-Emu" no PC (D3-17): servidor de verdade numa porta local, testes/teste-nuvem.c
# no papel do celular e do console, microSD falso numa pasta temporária. Precisa: gcc, python3.
# Uso: testes/nuvem-pc.sh
set -euo pipefail
APP="$(cd "$(dirname "$0")/.." && pwd)"
COMUM="$(cd "$APP/../comum" && pwd)"
OVERLAY="$(cd "$APP/../../sd-overlay" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
SD="$T/sd"
mkdir -p "$SD/switch/rhsetup" "$SD/switch/rhemu" "$SD/config/horizon-oc" "$SD/atmosphere/config" "$SD/themes"
cp -r "$OVERLAY/config/horizon-oc/rhpack" "$SD/config/horizon-oc/"
cp "$OVERLAY/config/horizon-oc/config.ini" "$SD/config/horizon-oc/"
cp "$OVERLAY/atmosphere/config/override_config.ini" "$SD/atmosphere/config/"
python3 - "$APP/data/nuvem.html" "$T/nuvem_html.h" <<'PY'
import sys
d = open(sys.argv[1], 'rb').read()
open(sys.argv[2], 'w').write('#pragma once\n#include <stdint.h>\nstatic const uint8_t nuvem_html[]={'
    + ','.join(map(str, d)) + '};\nstatic const uint32_t nuvem_html_size=%d;\n' % len(d))
PY
gcc -Wall -Wextra -Wno-format-truncation -O1 -DRHS_TESTE_PC -I"$APP/source" -I"$COMUM" -I"$T" \
    "$APP/testes/teste-nuvem.c" "$APP/source/arquivos.c" "$APP/source/assistente.c" "$APP/source/sistema.c" \
    "$APP/source/registro.c" "$APP/source/nuvem_srv.c" "$COMUM/nuvem_ini.c" -lpthread -o "$T/teste"
RHS_PORTA=$((20000 + RANDOM % 20000)) RHS_SD="$SD" RHS_MODELO=oled RHS_IP=127.0.0.1 "$T/teste"
