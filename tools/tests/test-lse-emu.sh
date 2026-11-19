#!/usr/bin/env bash
# Testa o LSE-Emu emulando um Cortex-A57 (ARMv8.0, sem LSE) com qemu-user.
#   1. CPU com LSE ("max"): o programa de estresse precisa passar sem LSE-Emu (controle)
#   2. Cortex-A57 sem LSE-Emu: precisa dar SIGILL (reproduz o bug do Steam ARM64)
#   3. Cortex-A57 + LSE-Emu (trap) e 4. + LSE_EMU_PATCH=1: precisam dar resultado exato
# Requisitos: aarch64-linux-gnu-gcc, qemu-aarch64, git. Sem eles, o teste é pulado.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
for c in aarch64-linux-gnu-gcc qemu-aarch64 git; do command -v $c >/dev/null || { echo "pulado: falta $c"; exit 0; }; done
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
COMMIT="$(awk '/^- id: lse-emu$/{f=1} f&&/^  commit:/{print $2; exit}' "$ROOT/manifest/components.yaml")"
git -C "$T" init -q lse && git -C "$T/lse" remote add origin https://github.com/SildurFX/LSE-Emu.git
git -C "$T/lse" fetch -q --depth 1 origin "$COMMIT" && git -C "$T/lse" checkout -q FETCH_HEAD
aarch64-linux-gnu-gcc -shared -fPIC -O2 -march=armv8-a -mno-outline-atomics -Wl,-z,now -o "$T/liblse_emu.so" "$T/lse/lse_emu.c" -ldl
aarch64-linux-gnu-gcc -O2 -march=armv8.1-a -mno-outline-atomics -pthread -o "$T/stress" "$ROOT/tools/tests/lse-emu/lse_stress.c"
aarch64-linux-gnu-gcc -O2 -march=armv8.1-a -mno-outline-atomics -pthread -DTHREADS=1 -o "$T/stress1" "$ROOT/tools/tests/lse-emu/lse_stress.c"
Q="qemu-aarch64 -L /usr/aarch64-linux-gnu"
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1 ($3)"; else echo "FALHA $1: esperado $2, obtido $3"; fail=1; fi; }
rc() { set +e; "$@" >/dev/null 2>&1; echo $?; set -e; }

check "LSE-Emu não usa LSE"            0   "$(aarch64-linux-gnu-objdump -d "$T/liblse_emu.so" | grep -c -E '\s(ldadd|cas|swp|ldclr|ldset|ldeor)[a-z]*\s' || true)"
check "CPU com LSE, sem emulação"      0   "$(rc $Q -cpu max "$T/stress" 20000)"
check "Cortex-A57 sem LSE-Emu: SIGILL" 132 "$(rc $Q -cpu cortex-a57 "$T/stress" 20000)"
check "Cortex-A57 + LSE-Emu (trap)"    0   "$(rc $Q -cpu cortex-a57 -E LD_PRELOAD="$T/liblse_emu.so" -E LSE_EMU=1 "$T/stress" 20000)"
check "Cortex-A57 + LSE-Emu (patch, 1 thread)" 0 "$(rc $Q -cpu cortex-a57 -E LD_PRELOAD="$T/liblse_emu.so" -E LSE_EMU=1 -E LSE_EMU_PATCH=1 "$T/stress1" 200000)"
# Modo patch com 4 threads: INFORMATIVO (não reprova). No qemu quebrou ~50% das vezes; o
# veredito vem do aparelho real (docs/testes/0002). O RhOS usa o modo trap por padrão.
ok=0; for _ in 1 2 3 4 5; do [ "$(rc $Q -cpu cortex-a57 -E LD_PRELOAD="$T/liblse_emu.so" -E LSE_EMU=1 -E LSE_EMU_PATCH=1 "$T/stress" 20000)" = 0 ] && ok=$((ok+1)); done
echo "info Cortex-A57 + LSE-Emu (patch, 4 threads, qemu): $ok/5 sem falha"
exit $fail
