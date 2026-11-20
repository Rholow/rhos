#!/bin/bash
# (root) RhOS 2.3.0: Xorg fallback on /dev/fb0 (fbdev driver for Xorg 1.20 from the L4T repo) + Mesa software
# Vulkan (lavapipe), used only when the NVIDIA driver cannot bring up a screen. Nothing else is upgraded.
set -e
R=/home/usuario/sgo-rootfs/noble
mount -t proc proc $R/proc; mount --rbind /dev $R/dev; trap 'umount -l $R/proc; umount -l $R/dev' EXIT
cp $R/etc/resolv.conf $R/etc/resolv.conf.rhos-keep
cp /etc/resolv.conf $R/etc/resolv.conf 2>/dev/null || echo "nameserver 1.1.1.1" > $R/etc/resolv.conf
chroot $R /usr/bin/env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    xserver-xorg-video-fbdev=1:0.5.0-1ubuntu1 mesa-vulkan-drivers 2>&1 | tail -15
cp $R/etc/resolv.conf.rhos-keep $R/etc/resolv.conf; rm -f $R/etc/resolv.conf.rhos-keep
chroot $R apt-mark hold xserver-xorg-video-fbdev >/dev/null
chroot $R apt-get clean
ls -la $R/usr/lib/xorg/modules/drivers/ $R/usr/share/vulkan/icd.d/
chroot $R ldconfig
echo FBDEV_OK
