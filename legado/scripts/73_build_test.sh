#!/bin/bash
# Build RhOS userspace and run the PC test suite (no root parts).
set -uo pipefail
T=/mnt/c/SGO_Work/sgo-os/tests
bash /mnt/c/SGO_Work/sgo-os/build.sh > /tmp/build73.log 2>&1 || { grep -E 'error|Error' /tmp/build73.log | head -30; tail -5 /tmp/build73.log; exit 1; }
echo "== avisos de compilação"; grep -E 'warning' /tmp/build73.log | head -20
echo "== initramfs"; grep -E 'initramfs:' /tmp/build73.log
for t in test_boot_vm.sh test_bthci.sh test_kernel_compat.sh test_qr.sh test_pkg.sh; do
  [ -f $T/$t ] || continue
  echo "== $t"; bash $T/$t 2>&1 | tail -3
done
echo "== sintaxe dos scripts do runtime"
for s in /mnt/c/SGO_Work/sgo-os/runtime/linux/usr/lib/sgo/*; do head -1 "$s" | grep -q '^#!' || continue; head -1 "$s" | grep -q bash && bash -n "$s" || sh -n "$s"; [ $? = 0 ] || echo "ERRO de sintaxe: $s"; done; echo ok
