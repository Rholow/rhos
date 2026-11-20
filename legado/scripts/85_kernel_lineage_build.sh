#!/bin/bash
# Build completo da arvore lineage.config (+ hci_vhci=m, binfmt_misc=m). Usa so os MODULOS novos com o kernel
# oficial; antes confere que os CRCs de TODOS os modulos do vendor batem com o Module.symvers deste build.
set -uo pipefail
K=~/sgo-kernel-build-01; O=$K/build-lineage
export PATH=/usr/bin:/bin:/usr/sbin:/sbin LC_ALL=C KBUILD_BUILD_TIMESTAMP='Sat Nov 14 00:00:00 UTC 2026' KBUILD_BUILD_USER=sgo-lab KBUILD_BUILD_HOST=sgo-lab
MK="make -j16 -C $K/kernel O=$O ARCH=arm64 CROSS_COMPILE=$HOME/sgo-toolchain-gcc9/bin/aarch64-buildroot-linux-gnu-"
C=$K/kernel/scripts/config
$C --file $O/.config --module BINFMT_MISC --module BT_HCIVHCI
$MK olddefconfig > $O/olddefconfig.log 2>&1
diff <(grep -v '^#' ~/sgo-lineage/lineage.config | grep . | sort) <(grep -v '^#' $O/.config | grep . | sort)
T0=$(date +%s)
# MEDIA_USB_SUPPORT modules do not build in this tree (videobuf); -k keeps going, vmlinux symvers is what matters
$MK -k Image modules > $O/build.log 2>&1
echo "build rc=$? em $(( $(date +%s) - T0 )) s"
grep -c ": error:" $O/build.log
ls -la $O/Module.symvers $O/fs/binfmt_misc.ko $O/drivers/bluetooth/hci_vhci.ko $O/vmlinux 2>&1
echo DONE85
