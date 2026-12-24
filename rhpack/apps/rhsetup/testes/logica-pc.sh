#!/usr/bin/env bash
# RH Setup — conferências da lógica no PC (Linux), sem o console: monta um microSD falso,
# compila source/arquivos.c + assistente.c + sistema.c + registro.c com -DRHS_TESTE_PC e roda
# testes/teste-logica.c (tema pelo NXThemes, perfis do Horizon OC, app fixo, estado).
# Precisa: gcc. Uso: testes/logica-pc.sh
set -euo pipefail
APP="$(cd "$(dirname "$0")/.." && pwd)"
OVERLAY="$(cd "$APP/../../sd-overlay" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
SD="$T/sd"
mkdir -p "$SD/themes/pasta" "$SD/switch/rhsetup" "$SD/config/horizon-oc" "$SD/atmosphere/config"
touch "$SD/themes/Meu Tema.nxtheme" "$SD/themes/pasta/Outro.nxtheme" "$SD/themes/com,virgula.nxtheme" \
      "$SD/themes/velho.szs" "$SD/switch/NXThemesInstaller.nro" "$SD/switch/rhsetup/abrindo"
cp -r "$OVERLAY/config/horizon-oc/rhpack" "$SD/config/horizon-oc/"
cp "$OVERLAY/atmosphere/config/override_config.ini" "$SD/atmosphere/config/"
printf '\n[outra]\nchave=1\n' >> "$SD/atmosphere/config/override_config.ini"
printf '[values]\ncrc32=12345\nis_first_load=0\n\n[0100000000010000]\nhandheld_cpu=1020\n' > "$SD/config/horizon-oc/config.ini"
printf '0100AAAA00000000;Zelda Jogo;0\n0100ABCD00000000;Demo Grátis;1\n0100BBBB00000000;Aventura;0\n' > "$T/apps.txt"
COMUM="$(cd "$APP/../comum" && pwd)"
python3 - "$APP/data/nuvem.html" "$T/nuvem_html.h" <<'PY'
import sys
d = open(sys.argv[1], 'rb').read()
open(sys.argv[2], 'w').write('#pragma once\n#include <stdint.h>\nstatic const uint8_t nuvem_html[]={'
    + ','.join(map(str, d)) + '};\nstatic const uint32_t nuvem_html_size=%d;\n' % len(d))
PY
gcc -Wall -Wextra -Wno-format-truncation -O1 -DRHS_TESTE_PC -I"$APP/source" -I"$COMUM" -I"$T" \
    "$APP/testes/teste-logica.c" "$APP/source/arquivos.c" "$APP/source/assistente.c" \
    "$APP/source/sistema.c" "$APP/source/registro.c" "$APP/source/nuvem_srv.c" "$COMUM/nuvem_ini.c" \
    -lpthread -o "$T/teste"
RHS_PORTA=$((20000 + RANDOM % 20000)) RHS_SD="$SD" RHS_APPS="$T/apps.txt" RHS_MODELO=oled RHS_ABRIR="$T/abrir.txt" "$T/teste"
echo "--- override_config.ini no fim do teste:"
cat "$SD/atmosphere/config/override_config.ini"
