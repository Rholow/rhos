#!/usr/bin/env bash
# Testa o Box64 (perfil TEGRAX1) rodando um programa x86_64 dentro de um Cortex-A57 emulado (qemu).
# O resultado precisa ser idêntico ao da execução nativa x86_64. Teste pesado (compila o Box64):
# só roda com RHOS_TESTE_PESADO=1 (o CI semanal liga), ou se build/a57/box64 já existir.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
for c in aarch64-linux-gnu-gcc qemu-aarch64 gcc; do command -v $c >/dev/null || { echo "pulado: falta $c"; exit 0; }; done
B="$ROOT/build/a57/box64"
if [ ! -x "$B" ]; then
  [ "${RHOS_TESTE_PESADO:-0}" = 1 ] || { echo "pulado: Box64 não compilado (RHOS_TESTE_PESADO=1 para compilar)"; exit 0; }
  "$ROOT/tools/build-a57/box64.sh"
fi
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
gcc -O2 -pthread -o "$T/x86" "$ROOT/tools/tests/box64/x86_teste.c" -lm
nativo="$("$T/x86")"
emulado="$(qemu-aarch64 -cpu cortex-a57 -L /usr/aarch64-linux-gnu -E BOX64_LD_LIBRARY_PATH=/lib/x86_64-linux-gnu -E BOX64_LOG=0 -E BOX64_NOBANNER=1 -E BOX64_PROFILE=default -E BOX64_DYNAREC_BIGBLOCK=3 -E BOX64_DYNAREC_CALLRET=2 "$B" "$T/x86")"
echo "nativo : $nativo"; echo "box64  : $emulado"
[ "$nativo" = "$emulado" ] && echo "ok   Box64 TEGRAX1 no Cortex-A57: resultado idêntico" || { echo "FALHA resultados diferentes"; exit 1; }
