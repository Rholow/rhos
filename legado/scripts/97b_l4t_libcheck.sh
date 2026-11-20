#!/bin/bash
# (root) Where are the L4T libs and does the loader find them?
R=${R:-/home/usuario/sgo-rootfs/noble}; A=/home/usuario/sgo-rootfs/noble-2.1.0-backup
for r in $R $A; do
  echo "=== $r"
  cat $r/etc/ld.so.conf.d/nvidia-tegra.conf
  ls $r/etc/ld.so.conf.d/
  find $r/usr/lib $r/opt -name 'libnvidia-rmapi-tegra*' 2>/dev/null
  chroot $r ldconfig -p | grep -E 'rmapi|libnvrm|libGLX_nvidia|libvulkan|libnvos' | head
  ls -la $r/usr/lib/xorg/modules/drivers/ $r/usr/lib/xorg/modules/extensions/
  chroot $r ldd /usr/lib/xorg/modules/drivers/nvidia_drv.so | grep -i 'not found'
  chroot $r ldd /usr/lib/xorg/modules/extensions/libglxserver_nvidia.so 2>/dev/null | grep -i 'not found'
done
echo "=== fallback dir"; ls -R $R/opt/rhos/l4t-32.3 | head -60
