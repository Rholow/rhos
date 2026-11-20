#!/bin/bash
# (root) GPU userspace L4T 32.3.1 -> 32.7 in the runtime (Vulkan 1.2), keeping the 32.3.1 files as a fallback in
# /opt/rhos/l4t-32.3 (x11-app switches to them automatically if Xorg cannot start with 32.7).
set -uo pipefail
R=/home/usuario/sgo-rootfs/noble; L=/home/usuario/sgo-rootfs/steam-client-build.log
exec > >(tee -a $L) 2>&1
echo "=== $(date) L4T 32.7 (com reserva 32.3)"
F=$R/opt/rhos/l4t-32.3
if [ ! -d $F ]; then     # fallback copy of the 32.3.1 driver files (libraries, Xorg driver/GLX, Vulkan/EGL json)
  mkdir -p $F
  for p in usr/lib/aarch64-linux-gnu/tegra usr/lib/aarch64-linux-gnu/tegra-egl usr/lib/xorg/modules/drivers/nvidia_drv.so \
           usr/lib/xorg/modules/extensions/libglxserver_nvidia.so etc/vulkan/icd.d/nvidia_icd.json usr/share/glvnd/egl_vendor.d/10_nvidia.json; do
    [ -e $R/$p ] && { mkdir -p $F/$(dirname $p); cp -a $R/$p $F/$p; }
  done
  du -sh $F
fi
for m in proc sys dev dev/pts; do mountpoint -q $R/$m || mount --bind /$m $R/$m; done
cp /etc/resolv.conf $R/etc/resolv.conf
C() { chroot $R /usr/bin/env DEBIAN_FRONTEND=noninteractive PATH=/usr/sbin:/usr/bin:/sbin:/bin "$@"; }
mkdir -p $R/etc/apt/preferences.d.rhos-off
[ -f $R/etc/apt/preferences.d/00-switch-bsp-restrictions ] && mv $R/etc/apt/preferences.d/00-switch-bsp-restrictions $R/etc/apt/preferences.d.rhos-off/
C apt-mark unhold switch-bsp > /dev/null 2>&1
C apt-get update -q > /dev/null 2>&1
echo "--- candidato:"; C apt-cache policy nvidia-bsp-32-7 nvidia-l4t-core | grep -E '^nvidia|Candidate|Installed'
C apt-get install -y -q -o Dpkg::Options::=--force-confdef -o Dpkg::Options::=--force-confold nvidia-bsp-32-7 2>&1 | tail -20
# switch-bsp's maintainer scripts write to the boot card on real installs: keep them neutralized and the package held
for s in postinst preinst; do f=$R/var/lib/dpkg/info/switch-bsp.$s; [ -f $f ] && printf '#!/bin/sh\nexit 0\n' > $f; done
C apt-mark hold switch-bsp > /dev/null 2>&1
echo "--- depois:"; C dpkg-query -W -f '${Package} ${Version}\n' nvidia-l4t-core nvidia-l4t-3d-core nvidia-l4t-x11 switch-bsp 2>/dev/null
grep -h apiVersion $R/etc/vulkan/icd.d/nvidia_icd.json 2>/dev/null
cp $R/etc/resolv.conf.rhos $R/etc/resolv.conf 2>/dev/null
for m in dev/pts dev sys proc; do umount $R/$m 2>/dev/null; done
chown root:root $R; chmod 755 $R
echo "=== FIM L4T 32.7"
