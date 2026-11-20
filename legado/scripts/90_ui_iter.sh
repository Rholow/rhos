#!/bin/bash
# Recompila so a interface e regenera as capturas
set -e
S=/mnt/c/SGO_Work/sgo-os; B=~/sgo-os-build; TC=~/sgo-toolchain-gcc9
CC=$TC/bin/aarch64-buildroot-linux-gnu-gcc
CFLAGS="-O2 -static -march=armv8-a -mtune=cortex-a57 -Wall -Wextra -Wno-format-truncation -Wno-misleading-indentation -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,--build-id=none"
python3 $S/tools/mkfont.py $B/gen/font_data.c
$CC $CFLAGS -o $B/bin/sgo-ui $S/src/ui.c $S/src/sgo_pkg.c $S/src/sgo_qr.c $S/src/sgo_audio.c $S/src/sgo_sfx.c $S/src/sgo_gfx.c $S/src/sgo_input.c $B/gen/font_data.c -I$S/src -lm -pthread 2>&1 | grep -E "warning|error" | head -30 || true
bash $S/tests/test_ui_rhos.sh
