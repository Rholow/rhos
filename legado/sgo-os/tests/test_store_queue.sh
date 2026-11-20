#!/bin/bash
# Loja: silent install/removal queue that sgo-android runs inside the Android container (src/sgo_store_queue.h)
set -u
S=$(cd "$(dirname "$0")/.." && pwd); W=$(mktemp -d)
gcc -O1 -Wall -Wextra -Wno-format-truncation -I"$S/src" -o "$W/t" "$S/tests/test_store_queue.c" || { echo "FALHOU: compilação"; exit 1; }
"$W/t" "$W"; rc=$?
rm -rf "$W"
exit $rc
