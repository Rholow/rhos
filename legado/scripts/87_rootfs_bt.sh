#!/bin/bash
R=/home/usuario/sgo-rootfs/noble
ls -la $R/usr/libexec/bluetooth/ $R/usr/lib/bluetooth/ 2>/dev/null | head
ls $R/usr/bin/dbus-daemon $R/usr/bin/bluetoothctl $R/usr/bin/btmgmt 2>&1
chroot $R dpkg -l | grep -E "bluez|python3-dbus|python3-gi|pulseaudio-module-bluetooth|iptables|iproute2|joycond|dhcpcd|wpasupplicant|libasound2-plugins" | awk '{print $2, $3}'
ls $R/usr/share/dbus-1/system.d/ | head -20
cat $R/etc/bluetooth/main.conf 2>/dev/null | grep -v '^#' | grep . | head -20
ls $R/etc/sgo $R/usr/share/sgo 2>/dev/null
ls $R/usr/lib/sgo
