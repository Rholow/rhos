#!/bin/bash
# Clock: restore logic (fake PMIC, PC clock untouched) + the HTTP Date parsing clock-sync relies on (real servers).
set -u
S=/mnt/c/SGO_Work/sgo-os
gcc -O1 -w -o /tmp/rhos-test-clock $S/tests/test_clock.c || exit 2
/tmp/rhos-test-clock; rc=$?
# same parsing as runtime/linux/usr/lib/sgo/clock-sync, compared with the PC clock (no clock is set here)
u=http://connectivitycheck.gstatic.com/generate_204
d=$(curl -sI -m 6 "$u" 2>/dev/null | tr -d '\r' | sed -n 's/^[Dd][Aa][Tt][Ee]: *//p' | head -n 1)
if [ -n "$d" ]; then
  e=$(date -u -d "$d" +%s); diff=$(( e - $(date -u +%s) )); diff=${diff#-}
  [ $diff -lt 120 ] && echo "ok: cabeçalho Date de $u lido ($d), diferença ${diff}s" || { echo "FALHOU: Date lido difere ${diff}s"; rc=1; }
else echo "aviso: sem internet no PC para testar o cabeçalho Date"; fi
sh -n $S/runtime/linux/usr/lib/sgo/clock-sync && echo "ok: sintaxe do clock-sync"
exit $rc
