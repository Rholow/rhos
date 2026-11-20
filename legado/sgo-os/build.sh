#!/bin/bash
# Builds RhOS (ex Switch Gaming OS) userspace: aarch64 static binaries, .sgo packages and the initramfs.
# Runs entirely in the build directory; never touches block devices.
set -euo pipefail
S=$(cd "$(dirname "$0")" && pwd)
B=${SGO_BUILD:-$HOME/sgo-os-build}
TC=${SGO_TOOLCHAIN:-$HOME/sgo-toolchain-gcc9}
CC=$TC/bin/aarch64-buildroot-linux-gnu-gcc
STRIP=$TC/bin/aarch64-buildroot-linux-gnu-strip
CFLAGS="-O2 -static -march=armv8-a -mtune=cortex-a57 -Wall -Wextra -Wno-format-truncation -Wno-misleading-indentation -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,--build-id=none"
export SOURCE_DATE_EPOCH=1794700800
mkdir -p "$B/bin" "$B/pkg" "$B/gen"
python3 "$S/tools/mkfont.py" "$B/gen/font_data.c"
python3 "$S/tools/mkbootanim.py" "$B/gen/bootanimation.zip" > /dev/null    # RhOS loading animation for Android apps
GFX="$S/src/sgo_gfx.c $S/src/sgo_input.c $B/gen/font_data.c -I$S/src"
AUDIO="$S/src/sgo_audio.c $S/src/sgo_sfx.c"
$CC $CFLAGS -o "$B/bin/sgo-init" "$S/src/init.c" "$S/src/sgo_pkg.c" "$S/src/sgo_mem.c" "$S/src/sgo_clock.c" "$S/src/sgo_audiod.c" $AUDIO -I$S/src -lm -pthread
$CC $CFLAGS -o "$B/bin/sgo-android" "$S/src/sgo_android.c"
$CC $CFLAGS -o "$B/bin/sgo-bthci" "$S/src/sgo_bthci.c"
$CC $CFLAGS -o "$B/bin/sgo-pkg" "$S/src/pkgtool.c" "$S/src/sgo_pkg.c"
$CC $CFLAGS -o "$B/bin/sgo-ui" "$S/src/ui.c" "$S/src/sgo_pkg.c" "$S/src/sgo_qr.c" $AUDIO $GFX -lm -pthread
$CC $CFLAGS -o "$B/bin/sgo-rt" "$S/src/sgo_rt.c"
$CC $CFLAGS -o "$B/bin/sgo-padd" "$S/src/sgo_padd.c"
# Xorg without virtual terminals (LD_PRELOAD, dynamic: loaded into the runtime's Xorg)
$CC -O2 -Wall -shared -fPIC -o "$B/bin/vtshim.so" "$S/src/vtshim.c" -ldl
$STRIP "$B/bin/vtshim.so"
# X programs in the software-video fallback: thread-safe Xlib before Mesa's GLX starts (see xthreads.c)
$CC -O2 -Wall -shared -fPIC -o "$B/bin/xthreads.so" "$S/src/xthreads.c" -ldl
$STRIP "$B/bin/xthreads.so"
$CC $CFLAGS -o "$B/bin/controles" "$S/apps/controles/main.c" $GFX -lm
$CC $CFLAGS -o "$B/bin/orbe" "$S/apps/orbe/main.c" $GFX -lm
for f in sgo-init sgo-pkg sgo-ui sgo-rt sgo-android sgo-bthci sgo-padd controles orbe; do $STRIP "$B/bin/$f"; done
# kernel modules from the lineage.config tree (scripts/84, 85, 88: CRC-verified against the official kernel)
KM=${SGO_KMOD_TREE:-$HOME/sgo-kernel-build-01/build-lineage}
rm -rf "$B/modules"; mkdir -p "$B/modules"
for m in drivers/bluetooth/hci_vhci.ko fs/binfmt_misc.ko; do
  [ -f "$KM/$m" ] && $STRIP --strip-debug -o "$B/modules/$(basename $m)" "$KM/$m"
done
python3 "$S/tools/mksgo.py" "$B/pkg/org.sgo.app.controles-1.0.0.sgo" org.sgo.app.controles 1.0.0 "Teste de Controles" "$B/bin/controles" input.controller,input.touch
python3 "$S/tools/mksgo.py" "$B/pkg/org.sgo.jogo.orbe-1.0.0.sgo" org.sgo.jogo.orbe 1.0.0 "Orbe" "$B/bin/orbe" input.controller,input.touch
V=${SGO_VENDOR_IMG:-$HOME/sgo-lineage/img-gapps/vendor.img}
rm -rf "$B/fw"
if [ -f "$V" ]; then
  mkdir -p "$B/fw"
  for fw in tegra210b01_xusb_firmware tegra21x_xusb_firmware; do
    src=/firmware/$fw
    dest=$(/sbin/debugfs -R "stat $src" "$V" 2>/dev/null | sed -n 's/.*Fast link dest: "\(.*\)".*/\1/p')   # these are symlinks
    if [ -n "$dest" ]; then case "$dest" in /vendor/*) src=${dest#/vendor};; /*) src=$dest;; *) src=/firmware/$dest;; esac; fi
    /sbin/debugfs -R "dump $src $B/fw/$fw" "$V" > /dev/null 2>&1
  done
  find "$B/fw" -type f -size 0 -delete
fi
python3 "$S/tools/mkinitramfs.py" "$B" "$B/initramfs"
ls -l "$B/bin" "$B/pkg" "$B/initramfs"
sha256sum "$B/initramfs" "$B"/pkg/*.sgo
