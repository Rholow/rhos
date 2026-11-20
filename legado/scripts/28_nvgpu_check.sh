#!/bin/bash
K=~/sgo-kernel-build-01; O=$K/build-090; NV=$K/nvgpu/drivers/gpu/nvgpu
ls -l $NV/nvgpu.ko
/sbin/modinfo $NV/nvgpu.ko | grep -E 'alias|vermagic|depends|license' | head -20
grep -iE "WARNING|undefined" $O/nvgpu.log | head -20
grep -c "gm20b" <(aarch64-linux-gnu-nm $NV/nvgpu.ko 2>/dev/null || $HOME/sgo-toolchain-gcc9/bin/aarch64-buildroot-linux-gnu-nm $NV/nvgpu.ko)
DTB=~/SGO_Candidato_PC_01/oled.dtb
dtc -I dtb -O dts $DTB 2>/dev/null | grep -n -A8 'gpu@57000000' | head -30
find $O/mods -name '*.ko' | sed 's|.*/||' | sort | tr '\n' ' '
