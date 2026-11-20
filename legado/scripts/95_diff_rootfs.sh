#!/bin/bash
# (root) Compare 2.2.0 rootfs with the 2.1.0 backup (where Steam/X worked).
A=/root/sgo-rootfs/noble-2.1.0-backup; B=/root/sgo-rootfs/noble
[ -d $A ] || A=/home/*/sgo-rootfs/noble-2.1.0-backup
[ -d $B ] || B=$(dirname $A)/noble
echo "A=$A B=$B"; ls -d $A $B
for r in $A $B; do
  echo "== $r"; chroot $r dpkg-query -W -f='${Package} ${Version}\n' xserver-xorg-core xserver-common libc6 nvidia-l4t-core nvidia-l4t-x11 nvidia-l4t-3d-core switch-bsp nvidia-bsp-32-7 dotnet-runtime-8.0 libicu74 libssl3t64 ca-certificates 2>&1
  ls -la $r/etc/X11/xorg.conf $r/etc/X11/xorg.conf.d 2>&1
  md5sum $r/etc/X11/xorg.conf $r/usr/lib/xorg/Xorg $r/etc/resolv.conf 2>&1
  ls -la $r/etc/resolv.conf
done
echo "== diff dpkg lists"
diff <(chroot $A dpkg-query -W -f='${Package} ${Version}\n' | sort) <(chroot $B dpkg-query -W -f='${Package} ${Version}\n' | sort) | head -200
echo "== xorg.conf B"; cat $B/etc/X11/xorg.conf; echo "== xorg.conf A"; cat $A/etc/X11/xorg.conf
echo "== xorg.conf.d B"; for f in $B/etc/X11/xorg.conf.d/*; do echo "-- $f"; cat $f; done
echo "== diff etc (names only)"; diff -rq $A/etc $B/etc 2>/dev/null | head -150
