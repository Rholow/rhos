#!/bin/bash
W=~/sgo-lineage; A=/mnt/c/SGO_Work/android/lineage
echo "== boot.scr"; tail -c +73 $A/boot.scr | strings | grep -v '^\s*$' | head -150
echo "== init.lkm.rc"; /sbin/debugfs -R "cat /etc/init/hw/init.lkm.rc" $W/img/vendor.img 2>/dev/null | head -80
echo "== init.nx.rc (insmod/modprobe/firmware)"; /sbin/debugfs -R "cat /etc/init/hw/init.nx.rc" $W/img/vendor.img 2>/dev/null | grep -nE 'insmod|modprobe|firmware|write /sys|setprop ro.hardware|sdcard|nvgpu' | head -40
echo "== vendor firmware"; /sbin/debugfs -R "ls /firmware" $W/img/vendor.img 2>/dev/null | tr -s ' ' '\n' | grep -vE '^\(|^[0-9]+$|^$' | head -40
