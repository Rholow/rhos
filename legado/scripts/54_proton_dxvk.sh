#!/bin/bash
# (root) x86_64 Proton: replace its DXVK (needs Vulkan 1.3) with DXVK 1.10.3 (Vulkan 1.1, works on the Tegra X1 driver).
set -euo pipefail
R=/home/usuario/sgo-rootfs/noble; P=$R/opt/proton-x86/files/lib/wine/dxvk
for a in x86_64-windows:x64 i386-windows:x32; do
  dst=${a%%:*}; src=${a##*:}
  [ -d $P/$dst ] || continue
  for d in d3d9 d3d10core d3d11 dxgi; do [ -f $R/opt/dxvk/$src/$d.dll ] && cp -f $R/opt/dxvk/$src/$d.dll $P/$dst/$d.dll; done
done
ls -la $P/x86_64-windows | head
echo DXVK_SWAP_DONE
