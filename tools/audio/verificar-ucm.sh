#!/usr/bin/env bash
# Confere se todo controle usado num UCM existe no código do kernel (codec rt5640 + AHUB Tegra210).
# Um cset com nome inexistente aborta a sequência inteira e o som não liga.
#
#   tools/audio/verificar-ucm.sh <árvore do kernel> <arquivo UCM> [prefixo do codec, padrão "x "]
#
# Controles simples (SOC_*) e de mistura DAPM ("<widget> <controle>") do rt5640; "<X> Mux" do AHUB;
# "<pino> Jack" criados pelo simple-card-utils (Headphones/Mic Jack). Saída 0 = tudo existe.
set -euo pipefail
K="${1:?árvore do kernel}"; U="${2:?arquivo UCM}"; PFX="${3:-x }"
CODEC="$K/sound/soc/codecs/rt5640.c"; AHUB="$K/sound/soc/tegra/tegra210_ahub.c"
for f in "$CODEC" "$AHUB"; do [ -f "$f" ] || { echo "não achei $f" >&2; exit 2; }; done
mapfile -t widgets < <(grep -oP 'SND_SOC_DAPM_\w+\("\K[^"]+' "$CODEC" | sort -u)
falta=0; n=0
while read -r nome; do
  n=$((n + 1)); ok=""
  case "$nome" in
    "$PFX"*)
      base="${nome#"$PFX"}"
      grep -q -F "\"$base\"" "$CODEC" && ok=1
      if [ -z "$ok" ]; then
        for w in "${widgets[@]}"; do
          case "$base" in "$w "*) grep -q -F "\"${base#"$w "}\"" "$CODEC" && { ok=1; break; } ;; esac
        done
      fi ;;
    *" Mux") grep -q -F "WIDGETS(\"${nome% Mux}\"" "$AHUB" && ok=1 ;;
    "Headphones Jack"|"Mic Jack Jack") grep -q -F 'pin ? pin : "Headphones"' "$K/sound/soc/generic/simple-card-utils.c" && ok=1 ;;
  esac
  [ -n "$ok" ] || { echo "NÃO EXISTE no kernel: $nome"; falta=1; }
done < <(grep -oP "(cset \"name='\K[^']+)|((JackControl|PlaybackVolume|PlaybackSwitch|CaptureVolume|CaptureSwitch) \"\K[^\"]+)" "$U" | sort -u)
[ "$falta" = 0 ] && echo "ok: $n controles conferidos em $U"
exit "$falta"
