#!/bin/bash
K=~/sgo-kernel-build-01
cat $K/kernel/kernel-overlays.txt
grep -rn "^config" $K/nvidia-nx/drivers/video/tegra/nvmap/Kconfig | head -5
grep -rn "^config" $K/nvgpu/drivers/gpu/nvgpu/Kconfig | head -8
grep -E 'TEGRA_NVMAP|^CONFIG_GK20A|NVGPU' $K/build-binder/.config
grep -n "nvgpu\|nvmap" $K/nvidia-nx/drivers/gpu/Kconfig $K/nvidia-nx/drivers/video/tegra/Kconfig $K/kernel/drivers/gpu/Kconfig 2>/dev/null | head
grep -rn "source.*nvgpu" $K/kernel $K/nvidia-nx --include=Kconfig* 2>/dev/null | head
ls ~/sgo-kernel-build-01/build-binder/drivers/gpu/ ~/sgo-kernel-build-01/build-binder/drivers/video/tegra 2>/dev/null
