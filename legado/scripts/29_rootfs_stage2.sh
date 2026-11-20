#!/bin/bash
# Stage 2 (root in WSL): audio + Bluetooth stack, Box64, Steam bootstrap, SGO runtime files.
# Kernel modules and firmware come from the LineageOS vendor image (sgo/vendor.img), not from this rootfs.
set -euo pipefail
R=/home/usuario/sgo-rootfs/noble; L=/home/usuario/sgo-rootfs/log-noble
export DEBIAN_FRONTEND=noninteractive LC_ALL=C.UTF-8
step() { echo "== $(date +%T) $*"; }
mountpoint -q $R/proc || mount -t proc proc $R/proc
mountpoint -q $R/dev || mount --bind /dev $R/dev
trap 'umount -l $R/proc $R/dev 2>/dev/null || true' EXIT
cp /etc/resolv.conf $R/etc/resolv.conf

step audio + bluetooth + tools
chroot $R apt-get -y install bluez pulseaudio pulseaudio-module-bluetooth alsa-ucm-conf libasound2-plugins \
  python3-qrcode python3-pil cabextract unzip p7zip-full e2fsprogs zenity xdotool > $L/stage2pkgs.log 2>&1 || { echo PKGS_FALHOU; tail -30 $L/stage2pkgs.log; exit 1; }

step steam bootstrap
mkdir -p /home/usuario/sgo-rootfs/dl/steam && cd /home/usuario/sgo-rootfs/dl/steam
[ -s steam.deb ] || curl -fL --max-time 600 -o steam.deb https://cdn.cloudflare.steamstatic.com/client/installer/steam.deb
rm -rf x; mkdir x; dpkg-deb -x steam.deb x
rm -rf $R/opt/steam; mkdir -p $R/opt/steam; cp -a x/usr/. $R/opt/steam/
sha256sum steam.deb

step box64
install -m 0755 /home/usuario/sgo-box64/build/box64.stripped $R/usr/local/bin/box64
[ -d /home/usuario/sgo-box64/src/x64lib ] && { mkdir -p $R/usr/lib/box64-x86_64-linux-gnu; cp -a /home/usuario/sgo-box64/src/x64lib/. $R/usr/lib/box64-x86_64-linux-gnu/; }
[ -d /home/usuario/sgo-box64/src/x86lib ] && { mkdir -p $R/usr/lib/box64-i386-linux-gnu; cp -a /home/usuario/sgo-box64/src/x86lib/. $R/usr/lib/box64-i386-linux-gnu/; }
[ -f /home/usuario/sgo-box64/build/system/box64.box64rc ] && install -m 0644 /home/usuario/sgo-box64/build/system/box64.box64rc $R/etc/box64.box64rc
chroot $R /usr/local/bin/box64 --version || true

step sgo files
rm -rf $R/lib/modules/*
cp -a /mnt/c/SGO_Work/sgo-os/runtime/linux/. $R/
chmod 0755 $R/usr/lib/sgo/*
find $R/usr/lib/sgo $R/etc/sgo $R/usr/share/sgo -type f -exec sed -i 's/\r$//' {} +
mkdir -p $R/sgo-run $R/sgo-sd $R/root
rm -f $R/etc/resolv.conf; echo 'nameserver 1.1.1.1' > $R/etc/resolv.conf   # dhcpcd rewrites it (shared by all runtime namespaces)
chroot $R apt-get clean
du -shx $R || true
echo STAGE2_DONE
