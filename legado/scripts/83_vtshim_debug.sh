#!/bin/bash
R=/home/usuario/sgo-rootfs/noble
cp /home/usuario/sgo-os-build/bin/vtshim.so $R/tmp/
chroot $R env LD_DEBUG=libs LD_PRELOAD=/tmp/vtshim.so /bin/true 2>&1 | grep -iE 'vtshim|error|cannot' | head -5
echo "-- símbolos exportados:"; nm -D --defined-only $R/tmp/vtshim.so | awk '{print $3}' | tr '\n' ' '; echo
echo "-- como o Xorg abre o console:"; nm -D $R/usr/lib/xorg/Xorg | grep -E ' U (open|open64|openat|__open|ioctl)' | head
