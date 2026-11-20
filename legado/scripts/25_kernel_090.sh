#!/bin/bash
# Kernel for SGO 0.9: Joy-Con + Binder/ashmem/PSI (build-binder config) + modules + nvgpu (GPU) as external module.
set -uo pipefail
K=~/sgo-kernel-build-01; O=$K/build-090; NV=$K/nvgpu/drivers/gpu/nvgpu
export PATH=/usr/bin:/bin:/usr/sbin:/sbin LC_ALL=C KBUILD_BUILD_TIMESTAMP='Sat Nov 14 00:00:00 UTC 2026' KBUILD_BUILD_USER=sgo-lab KBUILD_BUILD_HOST=sgo-lab
MK="make -j12 -C $K/kernel O=$O ARCH=arm64 CROSS_COMPILE=$HOME/sgo-toolchain-gcc9/bin/aarch64-buildroot-linux-gnu-"
mkdir -p $O; cp $K/build-binder/.config $O/.config
# modules this tree cannot build and the Switch does not need
for s in MEDIA_USB_SUPPORT ${SGO_DISABLE:-}; do $K/kernel/scripts/config --file $O/.config --disable $s; done
$MK olddefconfig > $O/olddefconfig.log 2>&1
diff <(grep -v '^#' $K/build-binder/.config | sort) <(grep -v '^#' $O/.config | sort) | grep '^[<>]' | grep -v '=m$' | head -20
echo "== Image+modules $(date +%T)"
$MK -k Image modules > $O/build.log 2>&1
RC=$?
grep -nE ": error:" $O/build.log | head -20
grep -nE "^make\[[0-9]+\]: \*\*\*" $O/build.log | head -20
[ $RC -ne 0 ] && { echo "BUILD FALHOU rc=$RC"; exit 1; }
sha256sum $O/arch/arm64/boot/Image
rm -rf $O/mods; $MK INSTALL_MOD_PATH=$O/mods INSTALL_MOD_STRIP=1 modules_install > $O/modinst.log 2>&1 || { tail $O/modinst.log; exit 1; }
find $O/mods -name '*.ko' | wc -l
echo "== nvgpu $(date +%T)"
$MK M=$NV CONFIG_GK20A=m CONFIG_TEGRA_GK20A_NVHOST=y modules > $O/nvgpu.log 2>&1
RC=$?
grep -nE ": error:|Error " $O/nvgpu.log | head -30
tail -5 $O/nvgpu.log
find $NV -name '*.ko' -newer $O/build.log
echo "NVGPU_RC=$RC"
echo KERNEL_090_DONE
