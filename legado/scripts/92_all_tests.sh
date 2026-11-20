#!/bin/bash
# Build completo + todos os testes do RhOS 2.0 (as partes que exigem root sao chamadas com sudo -n se possivel)
S=/mnt/c/SGO_Work/sgo-os
bash /mnt/c/SGO_Work/scripts/89_build.sh > /tmp/build.txt 2>&1; grep -E "warning|error" /tmp/build.txt | head; grep initramfs /tmp/build.txt
echo "== UI";   bash $S/tests/test_ui_rhos.sh 2>&1 | tail -3
echo "== VM";   bash $S/tests/test_boot_vm.sh 2>&1 | tail -1
echo "== QR";   bash $S/tests/test_qr.sh 2>&1 | tail -2
echo "== PKG";  bash $S/tests/test_pkg.sh 2>&1 | tail -2
echo "== BT";   bash $S/tests/test_bthci.sh 2>&1 | tail -1
