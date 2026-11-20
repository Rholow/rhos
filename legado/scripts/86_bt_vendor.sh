#!/bin/bash
M=/home/usuario/sgo-mnt-vendor
mkdir -p $M; mountpoint -q $M || mount -o loop,ro /home/usuario/sgo-lineage/img-gapps/vendor.img $M
find $M -iname "*bt*conf*" -o -iname "bt_vendor*" | head
for f in $(find $M -iname "bt_vendor*.conf"); do echo "== $f"; cat $f; done
grep -rn "ttyTHS\|rfkill\|bluetooth" $M/etc/init/hw/*.rc $M/ueventd.rc 2>/dev/null | head -20
strings $M/lib64/libbt-vendor.so 2>/dev/null | grep -i "tty\|baud\|hcd\|rfkill\|fc18\|patch" | head -30
grep -n -B3 -A25 "serial@70006300" /home/usuario/sgo-lineage/dtb/lineage_fric.dts | grep -i "status\|compatible\|bt\|bluetooth\|serial@\|dma" | head
