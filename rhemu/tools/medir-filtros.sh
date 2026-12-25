#!/usr/bin/env bash
# RH-Emu — Prompt U1 (D-204): estimativa do tempo de cada filtro da tela no Tegra X1, pelas instruções Maxwell que o UAM gera
# (o mesmo compilador do build do Switch). Cada filtro é compilado à parte, com as constantes dele (intensidade média), para o
# compilador tirar os caminhos dos outros. Precisa do devkitPro (tools/preparar-nuvem.sh). Uso: tools/medir-filtros.sh
#
# Conta: pontos × maior(instruções ÷ 256, texturas ÷ 16, 1 ÷ 16) × 1,3 ÷ clock. O Tegra X1 tem 2 SM de 128 pistas (256
# instruções por ciclo), 16 unidades de textura e 16 de saída; 1,3 cobre o que a conta não vê (ocupação, quadros de 2×2 nas
# bordas). A tela toda (proporção "tela cheia", o pior caso): portátil 1280×720 a 384 MHz; TV 1920×1080 a 768 MHz.
set -euo pipefail
cd "$(dirname "$0")/.."
UAM=${UAM:-$(command -v uam || echo /opt/devkitpro/tools/bin/uam)}
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT
juntar() { cmake -DENTRA="src/video/$1" -DSAI="$t/$2" "-DPASTAS=$PWD/src/video|$PWD/third_party/fsr" -P cmake/juntar.cmake; }
instr() { "$UAM" -s frag -r "$t/x.raw" -o "$t/x.dksh" "$1" >/dev/null; echo $(( $(stat -c %s "$t/x.raw") / 8 * 3 / 4 )); }
juntar jogo.frag jogo.frag
juntar easu.frag easu.frag
juntar rcas.frag rcas.frag
est() {  # instruções texturas pontos mhz
  awk -v n="$1" -v x="$2" -v p="$3" -v f="$4" 'BEGIN { a = n / 256; b = x / 16; c = 1 / 16; m = a; if (b > m) m = b; if (c > m) m = c; printf "%.2f", p * m * 1.3 / (f * 1000) }'
}
echo "| Filtro | Instruções Maxwell | Leituras de textura | Portátil 1280x720 a 384 MHz (ms) | TV 1920x1080 a 768 MHz (ms) |"
echo "|---|---|---|---|---|"
for linha in "Sem filtro|2,0,0,0|1" "Nítido|1,0,0,0|1" "Suave|0,0,0,0|1" "Linhas de TV|3,8,0,0|1" "TV de tubo|4,8,0.7,0.045|2" \
             "TV de tubo leve|5,5,0.86,0|2" "Tela de portátil|6,0,0.25,0|1"; do
  IFS='|' read -r nome ex tex <<<"$linha"
  sed "s/gl_FragCoord.xy, extra)/gl_FragCoord.xy, vec4($ex))/" "$t/jogo.frag" > "$t/v.frag"
  n=$(instr "$t/v.frag")
  echo "| $nome | $n | $tex | $(est "$n" "$tex" 921600 384) | $(est "$n" "$tex" 2073600 768) |"
done
ne=$(instr "$t/easu.frag"); nr=$(instr "$t/rcas.frag")
sed "s/gl_FragCoord.xy, extra)/gl_FragCoord.xy, vec4(0,0,0,0))/" "$t/jogo.frag" > "$t/v.frag"
ns=$(instr "$t/v.frag")
# D-204: o EASU e o RCAS desenham no máximo 409.600 pontos no portátil e 819.200 na TV; o suave estica até a tela.
fsr() {  # pontos_meio pontos_tela mhz
  awk -v a="$(est "$ne" 12 "$1" "$3")" -v b="$(est "$nr" 5 "$1" "$3")" -v c="$(est "$ns" 1 "$2" "$3")" 'BEGIN { printf "%.2f", a + b + c }'
}
echo "| FSR 1 (EASU + RCAS + esticar) | $ne + $nr + $ns | 12 + 5 + 1 | $(fsr 409600 921600 384) | $(fsr 819200 2073600 768) |"
