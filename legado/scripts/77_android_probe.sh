#!/bin/bash
M=/home/usuario/sgo-mnt-vendor; S=/home/usuario/sgo-mnt-system
mkdir -p $M $S
mountpoint -q $M || mount -o loop,ro /home/usuario/sgo-lineage/img-gapps/vendor.img $M
SYS=$(ls /home/usuario/sgo-lineage/img-gapps/system.img 2>/dev/null || ls /mnt/c/SGO_Work/release/RhOS_1.0/dados/sd/rhos/android/system.img)
mountpoint -q $S || mount -o loop,ro $SYS $S
grep -h "ro.build.type\|ro.debuggable\|ro.build.version.release=" $S/system/build.prop $S/build.prop 2>/dev/null
ls $M/etc/fstab* ; cat $M/etc/fstab.nx 2>/dev/null || cat $M/etc/fstab.* | head -40
ls $M/etc/selinux/ | head; ls $S/system/etc/selinux | head
grep -rn "mount_all\|swapon_all" $M/etc/init/hw/*.rc | head
