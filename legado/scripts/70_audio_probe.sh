#!/bin/bash
L=~/sgo-lineage; V=$L/img-gapps/vendor.img; R=~/sgo-rootfs/noble
echo "== vendor audio etc"; /sbin/debugfs -R "ls -p /etc" $V 2>/dev/null | awk -F/ '{print $6}' | grep -iE 'audio|mixer|alsa|nvaudio|ucm'
echo "== modules.load audio"; /sbin/debugfs -R "cat /lib/modules/modules.load" $V 2>/dev/null | grep -iE 'snd|audio|rt56|tegra.*(alt|machine)|adsp|ahub' | tr '\n' ' '; echo
echo "== rootfs ucm/asound"; ls $R/usr/share/alsa/ucm2 2>/dev/null | head; find $R/usr/share/alsa $R/etc -iname '*tegra*' -o -iname 'asound.state' -o -iname '*rt56*' 2>/dev/null | head -20
find $R/var/lib/alsa -type f 2>/dev/null | head
echo "== l4t audio pkgs"; ls $R/var/lib/dpkg/info | grep -iE 'alsa|audio|pulse|nvidia-l4t-(core|configs|init)' | head -20
grep -iE 'asound|alsa|ucm' $R/var/lib/dpkg/info/nvidia-l4t-*.list 2>/dev/null | head -20
