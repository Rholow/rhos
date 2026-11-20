#!/bin/bash
R=/home/usuario/sgo-rootfs/noble
mount -t proc proc $R/proc 2>/dev/null
cp /etc/resolv.conf $R/etc/resolv.conf.pc 2>/dev/null
chroot $R apt-cache policy xserver-xorg-video-fbdev mesa-vulkan-drivers | head -30
ls $R/var/lib/apt/lists/ | head
ls $R/usr/lib/aarch64-linux-gnu/dri/ | grep -E 'swrast|kms_swrast|libdril'
umount $R/proc
