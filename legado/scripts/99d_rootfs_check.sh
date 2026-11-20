#!/bin/bash
R=/home/usuario/sgo-rootfs/noble
cat $R/etc/apt/sources.list 2>/dev/null | grep -v '^#' | head; ls $R/etc/apt/sources.list.d/; cat $R/etc/apt/sources.list.d/* 2>/dev/null | grep -v '^#' | head -20
chroot $R apt-cache policy xserver-xorg-core 2>/dev/null | head -12
chroot $R dpkg -l | grep -E 'mesa|libgl1|libglx|vulkan|glvnd|libegl1|swrast|lavapipe|mesa-utils|vkcube|vulkan-tools' | awk '{print $2, $3}'
ls $R/usr/lib/aarch64-linux-gnu/dri/ 2>/dev/null | head
ls $R/usr/share/vulkan/icd.d/ $R/etc/vulkan/icd.d/ 2>&1
which glxgears vkcube; chroot $R which glxgears vkcube
ls $R/opt/rhos 2>&1
