#!/bin/bash
# (root) Linux runtime for the official Steam client (path A: x86 Steam through Box64/Box86):
#  1. snapshot of the current runtime rootfs
#  2. GPU userspace L4T 32.3.1 -> 32.7 (Vulkan 1.2) from theofficialgman's l4t-debs (noble-32-7)
#  3. armhf multiarch + Box86 (Steam still has 32-bit x86 parts) + the 32/64-bit libraries Steam needs
#  4. Valve's official steam-launcher (steam_latest.deb) - the client itself downloads on first start
set -uo pipefail
R=/home/usuario/sgo-rootfs/noble; B=/home/usuario/sgo-rootfs/noble-2.1.0-backup; L=/home/usuario/sgo-rootfs/steam-client-build.log
exec > >(tee -a $L) 2>&1
echo "=== $(date) início"
[ -d $B ] || { echo "cópia de segurança..."; cp -a $R $B; }
for m in proc sys dev dev/pts; do mountpoint -q $R/$m || mount --bind /$m $R/$m; done
cp /etc/resolv.conf $R/etc/resolv.conf.host; cp $R/etc/resolv.conf $R/etc/resolv.conf.rhos 2>/dev/null; cp /etc/resolv.conf $R/etc/resolv.conf
C() { chroot $R /usr/bin/env DEBIAN_FRONTEND=noninteractive PATH=/usr/sbin:/usr/bin:/sbin:/bin "$@"; }
# --- 2. L4T 32.7
echo "deb [arch=arm64 trusted=yes] https://theofficialgman.github.io/l4t-debs l4t noble-32-7" > $R/etc/apt/sources.list.d/l4t-32-7.list
C apt-get update -q
echo "--- antes:"; C dpkg-query -W -f '${Package} ${Version}\n' nvidia-l4t-core nvidia-l4t-3d-core 2>/dev/null
C apt-get install -y -q -o Dpkg::Options::=--force-confdef -o Dpkg::Options::=--force-confold nvidia-l4t-core nvidia-l4t-3d-core nvidia-l4t-x11 nvidia-l4t-wayland nvidia-l4t-gbm 2>&1 | tail -15
echo "--- depois:"; C dpkg-query -W -f '${Package} ${Version}\n' nvidia-l4t-core nvidia-l4t-3d-core 2>/dev/null
grep -h 'apiVersion' $R/usr/lib/aarch64-linux-gnu/tegra/nvidia_icd.json $R/etc/vulkan/icd.d/nvidia_icd.json 2>/dev/null | head -2
# --- 3. armhf + Box86
C dpkg --add-architecture armhf
curl -fsSL https://pi-apps-coders.github.io/box86-debs/KEY.gpg -o $R/etc/apt/trusted.gpg.d/box86-debs.asc
echo "deb [arch=armhf signed-by=/etc/apt/trusted.gpg.d/box86-debs.asc] https://Pi-Apps-Coders.github.io/box86-debs/debian ./" > $R/etc/apt/sources.list.d/box86.list
C apt-get update -q
C apt-get install -y -q box86-tegrax1:armhf 2>&1 | tail -5 || C apt-get install -y -q box86-generic-arm:armhf 2>&1 | tail -5
C apt-get install -y -q libc6:armhf libstdc++6:armhf libnss3:armhf libnm0:armhf libdbus-glib-1-2:armhf libgudev-1.0-0:armhf \
  libxtst6:armhf libsm6:armhf libice6:armhf libusb-1.0-0:armhf libgl1:armhf libegl1:armhf libgtk2.0-0t64:armhf libsdl2-2.0-0:armhf \
  libpulse0:armhf libopenal1:armhf libudev1:armhf 2>&1 | tail -5
C apt-get install -y -q libnss3 libnm0 libdbus-glib-1-2 libgudev-1.0-0 libxtst6 libsm6 libice6 libusb-1.0-0 libibus-1.0-5 xdg-utils zenity 2>&1 | tail -3
# --- 4. Steam (Valve)
curl -fsSL -o $R/tmp/steam_latest.deb https://repo.steampowered.com/steam/archive/stable/steam_latest.deb
ls -l $R/tmp/steam_latest.deb
mkdir -p /tmp/steamdeb && rm -rf /tmp/steamdeb/* && dpkg-deb -R $R/tmp/steam_latest.deb /tmp/steamdeb && sed -i 's/^Architecture: .*/Architecture: all/' /tmp/steamdeb/DEBIAN/control \
  && dpkg-deb -b /tmp/steamdeb $R/tmp/steam_all.deb >/dev/null && C dpkg -i --force-depends /tmp/steam_all.deb 2>&1 | tail -3
C apt-get -y -q -f install 2>&1 | tail -3
C dpkg -l steam-launcher 2>/dev/null | tail -1
ls -la $R/usr/lib/steam 2>/dev/null | head
C which box64 box86
cp $R/etc/resolv.conf.rhos $R/etc/resolv.conf 2>/dev/null
for m in dev/pts dev sys proc; do umount $R/$m 2>/dev/null; done
du -sh $R
echo "=== $(date) FIM"
