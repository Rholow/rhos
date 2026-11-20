#!/bin/bash
# Rebuilds the audited kernel tree with one change: Joy-Con rail driver built in (was =m, never built).
# Same sources, toolchain and reproducibility variables as sgo-kernel-build-01; separate output directory.
set -euo pipefail
K=~/sgo-kernel-build-01; O=$K/build-joycon
export PATH=/usr/bin:/bin LC_ALL=C KBUILD_BUILD_TIMESTAMP='Sat Nov 14 00:00:00 UTC 2026' KBUILD_BUILD_USER=sgo-lab KBUILD_BUILD_HOST=sgo-lab
MK="make -j12 -C $K/kernel O=$O ARCH=arm64 CROSS_COMPILE=$HOME/sgo-toolchain-gcc9/bin/aarch64-buildroot-linux-gnu-"
rm -rf $O; mkdir -p $O
cp $K/build/.config $O/.config
sed -i 's/^CONFIG_JOYSTICK_JOYCON_SERDEV=m$/CONFIG_JOYSTICK_JOYCON_SERDEV=y/' $O/.config
$MK olddefconfig > $O/olddefconfig.log 2>&1
diff <(grep -v '^#' $K/build/.config | sort) <(grep -v '^#' $O/.config | sort) > $O/config.diff || true
cat $O/config.diff
$MK Image > $O/Image.log 2>&1 || { tail -30 $O/Image.log; exit 1; }
ls -l $O/arch/arm64/boot/Image; sha256sum $O/arch/arm64/boot/Image
strings $O/arch/arm64/boot/Image | grep -m1 "Linux version"
grep -c "joycon" $O/System.map
echo KERNEL_BUILD_DONE
