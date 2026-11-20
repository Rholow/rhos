#!/bin/bash
# Lab build (run as root in WSL): Ubuntu 24.04 arm64 rootfs + Switchroot L4T r32.3.1 userspace (theofficialgman l4t-debs, noble)
# for the SGO "linux" runtime. Package scripts run under qemu-user in a chroot; nothing here touches block devices.
set -euo pipefail
R=/home/usuario/sgo-rootfs/noble
L=/home/usuario/sgo-rootfs/log-noble; mkdir -p $L
export DEBIAN_FRONTEND=noninteractive LC_ALL=C.UTF-8
step() { echo "== $(date +%T) $*"; }
if [ ! -x $R/usr/bin/apt-get ]; then
  rm -rf $R; mkdir -p $R
  step debootstrap
  debootstrap --arch=arm64 --variant=minbase --components=main,universe \
    --include=ca-certificates,apt-utils,kmod,udev,dbus,procps,iproute2,less,nano,gpg \
    noble $R http://ports.ubuntu.com/ubuntu-ports > $L/debootstrap.log 2>&1 || { tail -30 $L/debootstrap.log; exit 1; }
fi
cat > $R/etc/apt/sources.list <<'EOF'
deb http://ports.ubuntu.com/ubuntu-ports noble main universe multiverse restricted
deb http://ports.ubuntu.com/ubuntu-ports noble-updates main universe multiverse restricted
deb http://ports.ubuntu.com/ubuntu-ports noble-security main universe multiverse restricted
EOF
# L4T repo: its signing key is not fetched from a verified source here, so it is marked trusted; apt still checks package hashes.
echo 'deb [arch=arm64 trusted=yes] https://theofficialgman.github.io/l4t-debs l4t noble' > $R/etc/apt/sources.list.d/l4t.list
printf 'Package: *\nPin: origin theofficialgman.github.io\nPin-Priority: 1001\n' > $R/etc/apt/preferences.d/l4t
printf 'APT::Install-Recommends "0";\nAPT::Install-Suggests "0";\n' > $R/etc/apt/apt.conf.d/90sgo
printf '#!/bin/sh\nexit 101\n' > $R/usr/sbin/policy-rc.d; chmod +x $R/usr/sbin/policy-rc.d
# NVIDIA's documented image-building switch: L4T packages skip boot-firmware updates and board checks (no flashing ever).
mkdir -p $R/opt/nvidia/l4t-packages; touch $R/opt/nvidia/l4t-packages/.nv-l4t-disable-boot-fw-update-in-preinstall
printf 'TNSPEC 3448-300-0000-A.0-1-0-p3450-0000-mmcblk0p1\nCOMPATIBLE_SPEC 3448-300-0000--1-0-p3450-0000-mmcblk0p1\nTEGRA_CHIPID 0x21\nTEGRA_OTA_BOOT_DEVICE /dev/null\nTEGRA_OTA_GPT_DEVICE /dev/null\n' > $R/etc/nv_boot_control.conf
mkdir -p $R/proc $R/sys $R/dev
mountpoint -q $R/proc || mount -t proc proc $R/proc
mountpoint -q $R/dev || mount --bind /dev $R/dev
rm -f $R/etc/resolv.conf; cp /etc/resolv.conf $R/etc/resolv.conf
trap 'umount -l $R/proc $R/dev 2>/dev/null || true' EXIT
step apt update
chroot $R apt-get update > $L/update.log 2>&1 || { tail -20 $L/update.log; exit 1; }
step upgrade
# switch-bsp's postinst mounts the boot card and overwrites Switchroot/Hekate boot files: never allowed in SGO.
if [ -f $R/var/lib/dpkg/info/switch-bsp.postinst ]; then
  printf '#!/bin/sh\n# disabled by SGO: would write to the boot card (Hekate/bootloader)\nexit 0\n' > $R/var/lib/dpkg/info/switch-bsp.postinst
fi
chroot $R apt-mark hold switch-bsp nintendo-switch-meta > /dev/null 2>&1 || true
chroot $R apt-get -y install libglib2.0-bin > $L/glib.log 2>&1 || true
chroot $R dpkg --configure -a >> $L/glib.log 2>&1 || true
chroot $R apt-get -y -f install >> $L/glib.log 2>&1 || { tail -20 $L/glib.log; exit 1; }
chroot $R apt-get -y dist-upgrade > $L/upgrade.log 2>&1 || { tail -20 $L/upgrade.log; exit 1; }
PK_L4T="nvidia-l4t-ccp-t210ref nvidia-l4t-core nvidia-l4t-init nvidia-l4t-firmware nvidia-l4t-x11 nvidia-l4t-wayland nvidia-l4t-3d-core nvidia-l4t-configs nvidia-bsp-32-3"
PK_X="xserver-xorg-core xserver-xorg-input-libinput xinit x11-xserver-utils matchbox-window-manager xterm mesa-utils vulkan-tools"
PK_SYS="alsa-utils wpasupplicant iw dhcpcd-base curl xz-utils python3 joycond"
step install L4T
chroot $R apt-get -y install $PK_L4T > $L/l4t.log 2>&1 || { echo L4T_FALHOU; tail -40 $L/l4t.log; exit 1; }
step install X/sys
chroot $R apt-get -y install $PK_X $PK_SYS > $L/x.log 2>&1 || { echo X_FALHOU; tail -40 $L/x.log; exit 1; }
step install switch-bsp
chroot $R apt-get -y install switch-bsp switch-alsa-ucm2 switch-touch-rules > $L/bsp.log 2>&1 || { echo BSP_FALHOU; tail -40 $L/bsp.log; }
chroot $R apt-get clean
du -shx $R || true
chroot $R dpkg -l | awk '/^ii/{n++} END{print n" pacotes instalados"}'
chroot $R dpkg -l | grep -E '^.[^i]' | head
echo ROOTFS_NOBLE_DONE
