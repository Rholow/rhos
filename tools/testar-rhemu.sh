#!/usr/bin/env bash
# Testes do RH-Emu no GitHub Actions (rhemu.yml e, numa versão ainda não testada, build.yml).
# Só o limite de tempo do ctest (máquina do Actions lenta no qemu) dá direito a uma 2ª vez (C8-10).
set -euo pipefail
cd "$(dirname "$0")/.."
log="$(mktemp)"
trap 'rm -f "$log"' EXIT
if rhemu/tools/testar-ci.sh pc 2>&1 | tee "$log"; then exit 0; fi
falhas="$(sed -n '/The following tests FAILED/,/Errors while/p' "$log" | grep -E ' - ' || true)"
if [ -n "$falhas" ] && ! printf '%s\n' "$falhas" | grep -qv '(Timeout)'; then
  echo "::warning::Teste do RH-Emu passou do limite de tempo no qemu; rodando de novo uma vez."
  exec rhemu/tools/testar-ci.sh pc
fi
exit 1
