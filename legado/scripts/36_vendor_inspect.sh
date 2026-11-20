#!/bin/bash
W=~/sgo-lineage; V=$W/img/vendor.img
d() { /sbin/debugfs -R "$1" $V 2>/dev/null; }
echo "== /lib/modules"; d "ls -l /lib/modules" | head -40
echo "== egl/vulkan"; d "ls /lib64/egl"; d "ls /lib64/hw" | tr -s ' ' '\n' | grep -iE 'gralloc|hwcomposer|vulkan|audio|gatekeeper|keystore|power|light|memtrack' | head -20
echo "== etc/init (nvidia)"; d "ls /etc/init" | tr -s ' ' '\n' | grep -v '^$' | head -60
echo "== fstab"; d "ls /etc" | tr -s ' ' '\n' | grep -i fstab
d "cat /etc/fstab.nx" 2>/dev/null | head -30
mkdir -p $W/rd; cd $W/rd; zcat ../ramdisk.bin | cpio -idm --quiet 2>/dev/null; ls; ls first_stage_ramdisk 2>/dev/null | head; cat fstab.* 2>/dev/null | head -30
grep -rl "nvgpu\|insmod\|modprobe" . 2>/dev/null | head
