#!/usr/bin/env bash
# Testa services/steam-runtime/rhos-steam-abrir com um cliente falso.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tools/tests/lib-rhos.sh"
A="${RHOS_BIN_STEAM_ABRIR:-$(rhos_link rhos-steam-abrir)}"  # o rhos em Rust
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
fail=0
check() { if [ "$2" = "$3" ]; then echo "ok   $1 ($3)"; else echo "FALHA $1: esperado $2, obtido $3"; fail=1; fi; }
export RHOS_STEAM_ROOT="$T/Steam" RHOS_STEAM_HOME="$T/.steam"
if "$A" 2>/dev/null; then r=0; else r=$?; fi
check "sem cliente: sai com 3 (preparo ainda baixando)" 3 "$r"
mkdir -p "$T/Steam/steamrtarm64" "$T/Steam/linuxarm64" "$T/Steam/ubuntu12_32"
# cliente falso: registra argumentos e LD_LIBRARY_PATH; na 1ª vez pede reinício (42)
cat > "$T/Steam/steamrtarm64/steam" <<X
#!/bin/sh
echo "\$* | \$LD_LIBRARY_PATH" >> "$T/chamadas"
[ -e "$T/reiniciou" ] && exit 7
: > "$T/reiniciou"; exit 42
X
chmod +x "$T/Steam/steamrtarm64/steam"
if "$A" -gamepadui 2>/dev/null; then r=0; else r=$?; fi
check "reabre quando a Steam pede (42) e devolve o código final" 7 "$r"
check "rodou duas vezes"                    2 "$(wc -l < "$T/chamadas")"
check "argumentos repassados"               1 "$(head -1 "$T/chamadas" | grep -c "^-gamepadui |")"
check "bibliotecas do steamrtarm64 no LD_LIBRARY_PATH" 1 "$(head -1 "$T/chamadas" | grep -c "| $T/Steam/steamrtarm64")"
check "links em ~/.steam"                   "$T/Steam/linuxarm64" "$(readlink "$T/.steam/sdkarm64")"
check "bin aponta para bin32"               "$T/.steam/bin32" "$(readlink "$T/.steam/bin")"
check "steamrtarm32 -> steamrtarm64"        "$T/Steam/steamrtarm64" "$(readlink "$T/Steam/steamrtarm32")"
exit $fail
