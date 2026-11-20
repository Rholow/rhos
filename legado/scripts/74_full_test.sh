#!/bin/bash
# RhOS 2.0.1: build + every non-root PC test + interface screenshots.
set -uo pipefail
T=/mnt/c/SGO_Work/sgo-os/tests
bash /mnt/c/SGO_Work/sgo-os/build.sh > /tmp/build74.log 2>&1 || { grep -E 'error|Error' /tmp/build74.log | head -30; tail -5 /tmp/build74.log; exit 1; }
echo "== avisos de compilação: $(grep -c 'warning' /tmp/build74.log)"; grep -E 'warning' /tmp/build74.log | head -10
grep -E 'initramfs:' /tmp/build74.log
for t in test_boot_vm.sh test_bthci.sh test_clock.sh test_qr.sh test_pkg.sh; do
  echo "== $t"; bash $T/$t 2>&1 | grep -E 'ok:|FALHOU|falhas|TESTE|aviso' | tail -8
done
echo "== sintaxe dos scripts do runtime"
for s in /mnt/c/SGO_Work/sgo-os/runtime/linux/usr/lib/sgo/*; do head -1 "$s" | grep -q '^#!' || continue; if head -1 "$s" | grep -q bash; then bash -n "$s"; else sh -n "$s"; fi || echo "ERRO de sintaxe: $s"; done; echo "sintaxe ok"
echo "== sgo-padd no initramfs"; zcat ~/sgo-os-build/initramfs | cpio -t 2>/dev/null | grep -E 'sgo-padd|clock-sync' || python3 - <<'EOF'
import gzip
d = gzip.open("/home/usuario/sgo-os-build/initramfs").read()
for n in (b"rtfiles/linux/usr/lib/sgo/sgo-padd", b"rtfiles/linux/usr/lib/sgo/clock-sync"): print(n.decode(), "presente" if n in d else "AUSENTE")
EOF
echo "== interface"; bash $T/test_ui_rhos.sh 2>&1 | tail -3
