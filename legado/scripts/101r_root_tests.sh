#!/bin/bash
# (root) RhOS 2.4.0 root tests: real loop/dm mounts, kernel compatibility, Xorg/vtshim, pivot, Steam .NET, video.
T=/mnt/c/SGO_Work/sgo-os/tests; FAILS=0
for t in test_loop_mount.sh test_kernel_compat.sh test_vtshim.sh test_pivot.sh test_steam_gc.sh test_x11.sh test_android_bg.sh; do
  out=$(bash $T/$t 2>&1); rc=$?
  echo "== $t (rc=$rc)"; echo "$out" | grep -E 'FALHOU|falhas|resultado|[0-9]+/[0-9]+|ok: com vtshim' | tail -4
  [ $rc -eq 0 ] || FAILS=$((FAILS+1))
done
echo "== RESULTADO root: $FAILS falhas"; exit $FAILS
