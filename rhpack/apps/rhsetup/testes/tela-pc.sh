#!/usr/bin/env bash
# RH Setup — desenha as telas no PC (Linux), sem o console, com um microSD falso. Compila
# source/tela.c + assistente.c + arquivos.c + sistema.c + registro.c com -DRHS_TESTE_PC (SDL2 e
# SDL2_ttf do sistema; fonte de $RHS_FONTE ou DejaVu Sans no lugar da fonte do console) e grava
# uma imagem PNG por situação.
# Precisa: gcc, libsdl2-dev, libsdl2-ttf-dev, python3 com Pillow.
# Uso: testes/tela-pc.sh [pasta-das-imagens]   (padrão: uma pasta temporária, apagada no fim)
set -euo pipefail
APP="$(cd "$(dirname "$0")/.." && pwd)"
OVERLAY="$(cd "$APP/../../sd-overlay" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
SAIDA="${1:-$T/imagens}"
mkdir -p "$SAIDA"
export RHS_FONTE="${RHS_FONTE:-/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf}"

sd() {   # sd <pasta> <com-temas 0/1> <com-nxthemes 0/1>
    mkdir -p "$1/themes" "$1/switch" "$1/config/horizon-oc" "$1/atmosphere/config"
    if [ "$2" = 1 ]; then
        touch "$1/themes/totk-home.nxtheme" "$1/themes/totk-all-apps.nxtheme" "$1/themes/totk-lockscreen.nxtheme" \
              "$1/themes/totk-player-select.nxtheme" "$1/themes/totk-settings.nxtheme" "$1/themes/Azul Noturno.nxtheme" "$1/themes/Retro Verde.nxtheme" "$1/themes/Minimalista.nxtheme"
    fi
    [ "$3" = 1 ] && touch "$1/switch/NXThemesInstaller.nro"
    cp -r "$OVERLAY/config/horizon-oc/rhpack" "$1/config/horizon-oc/"
    cp "$OVERLAY/config/horizon-oc/config.ini" "$1/config/horizon-oc/"
    cp "$OVERLAY/atmosphere/config/override_config.ini" "$1/atmosphere/config/"
}
printf '0100AAAA00000000;Aventura na Ilha;0\n0100ABCD00000000;Corrida Demo;1\n0100BBBB00000000;Puzzle Mestre;0\n0100CCCC00000000;Plataforma Demo;1\n' > "$T/apps.txt"
for i in $(seq 1 20); do printf '0100%04X00000000;Jogo de teste %02d;0\n' "$i" "$i" >> "$T/muitos.txt"; done

COMUM="$(cd "$APP/../comum" && pwd)"
QR="$(cd "$APP/../rhtransfer/third_party/qrcodegen" && pwd)"
python3 - "$APP/data/nuvem.html" "$T/nuvem_html.h" <<'PY'
import sys
d = open(sys.argv[1], 'rb').read()
open(sys.argv[2], 'w').write('#pragma once\n#include <stdint.h>\nstatic const uint8_t nuvem_html[]={'
    + ','.join(map(str, d)) + '};\nstatic const uint32_t nuvem_html_size=%d;\n' % len(d))
PY
gcc -Wall -Wextra -Wno-format-truncation -O1 -DRHS_TESTE_PC -I"$APP/source" -I"$COMUM" -I"$QR" -I"$T" \
    $(pkg-config --cflags sdl2 SDL2_ttf) \
    "$APP/testes/teste-tela.c" "$APP/source/tela.c" "$APP/source/assistente.c" "$APP/source/arquivos.c" \
    "$APP/source/sistema.c" "$APP/source/registro.c" "$APP/source/nuvem_srv.c" "$COMUM/nuvem_ini.c" "$QR/qrcodegen.c" \
    $(pkg-config --libs sdl2 SDL2_ttf) -lm -lpthread -o "$T/tela"

roda() {  # roda <cena> <modelo> <temas> <nxthemes> <apps> [IP do console, "" = sem Wi-Fi]
    local s="$T/sd-$1"
    sd "$s" "$3" "$4"
    if [ "$1" = nuvem-configurada ] || [ "$1" = so-nuvem ]; then   # um cliente de mentira já gravado
        mkdir -p "$s/switch/rhemu"
        printf 'identificador=123456789012-abcdefghijklmnopqrstuv1a2b3c.apps.google%s\nsegredo=GOC%sAbCdEfGhIjKlMnOpQrStUvWx\n' \
            usercontent.com SPX- > "$s/switch/rhemu/nuvem.ini"
    fi
    SDL_VIDEODRIVER=dummy RHS_SD="$s" RHS_MODELO="$2" RHS_APPS="$5" RHS_IP="${6-192.168.0.10}" \
        RHS_PORTA=$((20000 + RANDOM % 20000)) "$T/tela" "$T" "$1"
}
roda completo oled 1 1 "$T/apps.txt"
roda sem-temas oled 0 1 "$T/apps.txt"
roda sem-nxthemes oled 1 0 "$T/apps.txt"
roda lite lite 1 1 "$T/apps.txt"
roda erista erista 1 1 "$T/apps.txt"
roda muitos-apps oled 1 1 "$T/muitos.txt"
roda nuvem-configurada oled 1 1 "$T/apps.txt"
roda so-nuvem oled 1 1 "$T/apps.txt"
roda sem-wifi oled 1 1 "$T/apps.txt" ""
python3 - "$T" "$SAIDA" <<'PY'
import sys, pathlib
from PIL import Image
t, saida = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
for b in sorted(t.glob("*.bmp")):
    Image.open(b).save(saida / (b.stem + ".png"))
    print(saida / (b.stem + ".png"))
PY
