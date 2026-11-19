#!/usr/bin/env bash
# RhOS teste 0002, NO SWITCH: LSE-Emu em 4 núcleos Cortex-A57 reais (só leitura do sistema).
# Compila o LSE-Emu e o estresse de atômicos com o gcc do próprio aparelho, roda 20x em cada modo
# e grava o resultado em rhos/logs/. Não instala nada e não muda configurações.
#   bash tools/device/teste-lse-emu.sh
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
command -v gcc >/dev/null || { echo "falta gcc no aparelho (instale gcc para este teste)"; exit 1; }
[ "$(uname -m)" = aarch64 ] || { echo "rode no Switch (aarch64)"; exit 1; }
LOG=""; while read -r _ m _; do [ -d "$m/rhos/logs" ] && LOG="$m/rhos/logs" && break; done < /proc/mounts
LOG="${LOG:-$HOME}/teste-0002-$(date +%Y%m%d-%H%M%S).txt"
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
COMMIT="$(awk '/^- id: lse-emu$/{f=1} f&&/^  commit:/{print $2; exit}' "$ROOT/manifest/components.yaml")"
git -C "$T" init -q lse && git -C "$T/lse" remote add origin https://github.com/SildurFX/LSE-Emu.git
git -C "$T/lse" fetch -q --depth 1 origin "$COMMIT" && git -C "$T/lse" checkout -q FETCH_HEAD || { echo "sem rede para baixar o LSE-Emu"; exit 1; }
gcc -shared -fPIC -O2 -march=armv8-a -mno-outline-atomics -Wl,-z,now -o "$T/liblse_emu.so" "$T/lse/lse_emu.c" -ldl
gcc -O2 -march=armv8.1-a -mno-outline-atomics -pthread -o "$T/stress" "$ROOT/tools/tests/lse-emu/lse_stress.c"
{
  echo "== RhOS teste 0002 $(date -Iseconds)"; uname -a; grep -m1 -i 'model name\|CPU part' /proc/cpuinfo
  echo "atomics na CPU: $(grep -c -w atomics /proc/cpuinfo) (0 = sem LSE, esperado no A57)"
  "$T/stress" 1000 >/dev/null 2>&1; echo "sem LSE-Emu: rc=$? (esperado 132 = SIGILL)"
  for modo in trap patch; do
    ok=0; rcs=""
    for _ in $(seq 1 20); do
      if [ "$modo" = patch ]; then E=1; else E=0; fi
      LSE_EMU=1 LSE_EMU_PATCH=$E LD_PRELOAD="$T/liblse_emu.so" "$T/stress" 200000 >/dev/null 2>&1; rc=$?
      [ "$rc" = 0 ] && ok=$((ok+1)) || rcs="$rcs $rc"
    done
    echo "modo=$modo 4 threads: $ok/20 ok; códigos de falha:${rcs:- nenhum}"
  done
  echo "tempo trap : $( { /usr/bin/time -f %e env LSE_EMU=1 LD_PRELOAD="$T/liblse_emu.so" "$T/stress" 200000 >/dev/null; } 2>&1 | tail -1 ) s"
  echo "tempo patch: $( { /usr/bin/time -f %e env LSE_EMU=1 LSE_EMU_PATCH=1 LD_PRELOAD="$T/liblse_emu.so" "$T/stress" 200000 >/dev/null; } 2>&1 | tail -1 ) s"
} 2>&1 | tee "$LOG"
echo "resultado salvo em $LOG"
