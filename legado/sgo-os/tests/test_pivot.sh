#!/bin/bash
# (root) chroot vs pivot_root under Android 15's mount-namespace dance (see test_pivot.c)
gcc -O1 -o /tmp/rhos-test-pivot /mnt/c/SGO_Work/sgo-os/tests/test_pivot.c || exit 2
/tmp/rhos-test-pivot chroot; c=$?
/tmp/rhos-test-pivot pivot; p=$?
[ $c != 0 ] && echo "ok: chroot reproduz a falha da 2.0.1" || echo "aviso: chroot não falhou aqui"
[ $p = 0 ] && echo "ok: pivot_root resolve" || echo "FALHOU: pivot_root (código $p)"
[ $p = 0 ]
