#!/bin/bash
# Root directory of the Android system image (system-as-root): which mount points exist.
I=/mnt/c/SGO_Work/release/RhOS_2.0/dados/sd/rhos/android/system.img
/sbin/debugfs -R "ls -l /" $I 2>/dev/null | awk '{print $NF, $2}' | sort | tr '\n' ' '; echo
for d in bootstrap-apex apex linkerconfig second_stage_resources debug_ramdisk metadata data_mirror postinstall; do
  /sbin/debugfs -R "stat /$d" $I 2>/dev/null | grep -q Inode && echo "existe: /$d" || echo "FALTA: /$d"
done
strings /home/usuario/sgo-rootfs/noble/../noble/nonexistent 2>/dev/null
/sbin/debugfs -R "dump /system/bin/init /tmp/a15init" $I >/dev/null 2>&1
strings /tmp/a15init | grep -E '^/bootstrap-apex|bootstrap-apex' | sort -u | head
