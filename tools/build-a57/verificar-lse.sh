#!/usr/bin/env bash
# RhOS: procura instruções ARMv8.1+ (LSE e RCpc) que dariam SIGILL no Cortex-A57 (ARMv8.0)
# em todos os binários ARM64 de uma pasta (ELF aarch64 e PE arm64/arm64ec).
#
#   tools/build-a57/verificar-lse.sh <pasta>      # código de saída 0 = seguro para o A57
#
# Diferença para o scan-lse.sh do proton-arm64-a57: além do NOME dos helpers outline-atomics
# (__aarch64_*), reconhece o PADRÃO do código, que sobrevive a binários sem símbolos:
#     ldrb wN, [__aarch64_have_lse_atomics]   ; a CPU tem LSE?
#     cbz/cbnz wN, <laço LL/SC>                ; não tem: pula
#     <instrução LSE>                          ; só executa se a CPU tiver LSE
# Esses pontos são despachados em tempo de execução e são SEGUROS no A57.
# Requer llvm-objdump (lê PE arm64) e file.
set -uo pipefail
DIR="${1:?uso: verificar-lse.sh <pasta>}"
OBJDUMP="${OBJDUMP:-llvm-objdump}"
command -v "$OBJDUMP" >/dev/null || { echo "falta $OBJDUMP (apt install llvm)"; exit 2; }

total_ruim=0 total_guardado=0 n=0
while IFS= read -r -d '' f; do
  case "$(file -b "$f")" in
    *"ELF 64-bit"*aarch64*|*PE32+*[Aa]arch64*|*PE32+*ARM64*) ;;
    *) continue ;;
  esac
  n=$((n+1))
  r="$("$OBJDUMP" -d --no-show-raw-insn "$f" 2>/dev/null | awk '
    BEGIN { lse = "^(swp|ldadd|ldclr|ldeor|ldset|ldsmax|ldsmin|ldumax|ldumin|stadd|stclr|steor|stset|stsmax|stsmin|stumax|stumin|cas|casp)(a|al|l)?(b|h)?$";
            rcpc = "^(ldapr|ldaprb|ldaprh|ldapur|ldapurb|ldapurh|ldapursb|ldapursh|ldapursw|stlur|stlurb|stlurh)$" }
    /^[0-9a-f]+ <.*>:$/ { sym=$2; gsub(/[<>:]/,"",sym); p1=""; p2=""; next }
    {
      m=""; for (i=1; i<=NF; i++) if ($i ~ /^[0-9a-f]+:$/) { m=$(i+1); break }
      if (m == "") next
      if (m ~ lse || m ~ rcpc) {
        if (sym ~ /^__aarch64_(cas|swp|ldadd|ldclr|ldeor|ldset)[0-9]+_(relax|acq|rel|acq_rel|sync)$/ || (p1 ~ /^cbn?z$/ && p2 == "ldrb")) guard++
        else { bad++; if (shown < 3) { print "PONTO " sym ": " $0; shown++ } }
      }
      p2=p1; p1=m
    }
    END { printf "TOTAL %d %d\n", bad+0, guard+0 }')"
  ruim=$(awk '/^TOTAL/{print $2}' <<<"$r"); guard=$(awk '/^TOTAL/{print $3}' <<<"$r")
  if [ "${ruim:-0}" -gt 0 ]; then echo "  $f: inseguro=$ruim guardado=$guard"; grep '^PONTO' <<<"$r" | sed 's/^PONTO/    /'; fi
  total_ruim=$((total_ruim + ${ruim:-0})); total_guardado=$((total_guardado + ${guard:-0}))
done < <(find "$DIR" -type f \( -name '*.so*' -o -name '*.dll' -o -name '*.exe' -o -perm -111 \) -print0)

echo "$n binários arm64: $total_ruim LSE/RCpc sem guarda (SIGILL no A57), $total_guardado com despacho em tempo de execução (seguros)"
[ "$total_ruim" -eq 0 ]
