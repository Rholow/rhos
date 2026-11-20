#!/bin/bash
# Lab build only: Joy-Con kernel + Android Binder/ashmem + PSI, prerequisites of an APK runtime. Not installed anywhere.
set -uo pipefail
K=~/sgo-kernel-build-01; O=$K/build-binder
export PATH=/usr/bin:/bin LC_ALL=C KBUILD_BUILD_TIMESTAMP='Sat Nov 14 00:00:00 UTC 2026' KBUILD_BUILD_USER=sgo-lab KBUILD_BUILD_HOST=sgo-lab
MK="make -j12 -C $K/kernel O=$O ARCH=arm64 CROSS_COMPILE=$HOME/sgo-toolchain-gcc9/bin/aarch64-buildroot-linux-gnu-"
rm -rf $O; mkdir -p $O
cp $K/build-joycon/.config $O/.config
for s in ANDROID ANDROID_BINDER_IPC ASHMEM PSI STAGING; do $K/kernel/scripts/config --file $O/.config --enable $s; done
$K/kernel/scripts/config --file $O/.config --set-str ANDROID_BINDER_DEVICES "binder,hwbinder,vndbinder"
$MK olddefconfig > $O/olddefconfig.log 2>&1
diff <(grep -v '^#' $K/build-joycon/.config | sort) <(grep -v '^#' $O/.config | sort) > $O/config.diff
cat $O/config.diff
$MK Image > $O/Image.log 2>&1
RC=$?
if [ $RC -ne 0 ]; then echo "BUILD FALHOU rc=$RC"; grep -n "error" $O/Image.log | head -20; tail -15 $O/Image.log; exit 1; fi
ls -l $O/arch/arm64/boot/Image; sha256sum $O/arch/arm64/boot/Image
grep -c " binder_" $O/System.map
echo KERNEL_BINDER_DONE
