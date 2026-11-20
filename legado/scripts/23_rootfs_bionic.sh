#!/bin/bash
# Lab build (run as root in WSL): Ubuntu 18.04 arm64 rootfs + Switchroot L4T r32.3.1 userspace for the SGO Linux runtime.
set -euo pipefail
R=/home/usuario/sgo-rootfs/bionic
L=/home/usuario/sgo-rootfs/log; mkdir -p $L
export DEBIAN_FRONTEND=noninteractive LC_ALL=C
step() { echo "== $(date +%T) $*"; }
if [ ! -x $R/usr/bin/apt-get ]; then
  rm -rf $R; mkdir -p $R
  step debootstrap
  debootstrap --arch=arm64 --variant=minbase --components=main,universe \
    --include=ca-certificates,gnupg,apt-utils,locales,kmod,udev,dbus,procps,iproute2,less,nano \
    bionic $R http://ports.ubuntu.com/ubuntu-ports > $L/debootstrap.log 2>&1 || { tail -30 $L/debootstrap.log; exit 1; }
fi
cat > $R/etc/apt/sources.list <<'EOF'
deb http://ports.ubuntu.com/ubuntu-ports bionic main universe multiverse restricted
deb http://ports.ubuntu.com/ubuntu-ports bionic-updates main universe multiverse restricted
deb http://ports.ubuntu.com/ubuntu-ports bionic-security main universe multiverse restricted
EOF
# Switchroot repo: key not published at a known URL; trusted=yes, package hashes still checked against its Release index by apt.
echo 'deb [arch=arm64 trusted=yes] https://newrepo.switchroot.org switchroot unstable' > $R/etc/apt/sources.list.d/switchroot.list
printf 'APT::Install-Recommends "0";\nAPT::Install-Suggests "0";\n' > $R/etc/apt/apt.conf.d/90sgo
# never let package scripts touch boot media or start services in the chroot
printf '#!/bin/sh\nexit 101\n' > $R/usr/sbin/policy-rc.d; chmod +x $R/usr/sbin/policy-rc.d
mkdir -p $R/proc $R/sys $R/dev
mountpoint -q $R/proc || mount -t proc proc $R/proc
mountpoint -q $R/dev || mount --bind /dev $R/dev
cp /etc/resolv.conf $R/etc/resolv.conf
trap 'umount -l $R/proc $R/dev 2>/dev/null || true' EXIT
step apt update
chroot $R apt-get update > $L/update.log 2>&1 || { tail -20 $L/update.log; exit 1; }
step dist-upgrade
chroot $R apt-get -y dist-upgrade > $L/upgrade.log 2>&1 || { tail -20 $L/upgrade.log; exit 1; }
step download L4T
mkdir -p $R/var/cache/sgo-l4t
chroot $R sh -c 'cd /var/cache/sgo-l4t && apt-get download nvidia-l4t-ccp-t210ref nvidia-l4t-core nvidia-l4t-init nvidia-l4t-firmware nvidia-l4t-x11 nvidia-l4t-wayland nvidia-l4t-3d-core nvidia-l4t-configs nvidia-l4t-weston switch-bsp' > $L/l4tdl.log 2>&1 || { tail -20 $L/l4tdl.log; exit 1; }
ls -l $R/var/cache/sgo-l4t
for d in $R/var/cache/sgo-l4t/*.deb; do
  n=$(basename $d .deb); mkdir -p $L/ctl/$n; dpkg-deb -e $d $L/ctl/$n
done
echo SCRIPTS:; ls $L/ctl/*/ | head -80
echo ROOTFS_STAGE1_DONE
