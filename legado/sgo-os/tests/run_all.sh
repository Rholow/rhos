#!/bin/bash
# Full cycle: build, package tests, emulated UI test, VM boot test, release assembly.
S=/mnt/c/SGO_Work/sgo-os
bash $S/build.sh > ~/sgo-os-build.log 2>&1 || { tail -30 ~/sgo-os-build.log; exit 1; }
grep -c "warning:" ~/sgo-os-build.log | sed 's/^/avisos do compilador: /'
bash $S/tests/test_pkg.sh 2>/dev/null | tail -1
gcc -O2 -I$S/src -o ~/sgo-os-build/host/test_touch $S/tests/test_touch.c $S/src/sgo_input.c $S/src/sgo_gfx.c ~/sgo-os-build/gen/font_data.c 2>/dev/null && ~/sgo-os-build/host/test_touch
timeout 240 bash $S/tests/test_ui.sh 2>/dev/null | grep -E "saiu|rotacao|instalados|org\.sgo"
bash $S/tests/test_boot_vm.sh | tail -1
bash $S/tools/make_release.sh | grep -E "boot.scr|initramfs|bl33|SGO.ini|Image"
