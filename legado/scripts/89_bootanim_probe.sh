#!/bin/bash
# Where is the Android boot animation and which resolution does it use?
A=/mnt/c/SGO_Work/release/RhOS_2.0/dados/sd/rhos/android
for img in product system system_ext; do
  for p in /media/bootanimation.zip /product/media/bootanimation.zip /system/media/bootanimation.zip; do
    /sbin/debugfs -R "stat $p" $A/$img.img 2>/dev/null | grep -q Inode && { echo "$img.img:$p"; /sbin/debugfs -R "dump $p /tmp/ba.zip" $A/$img.img >/dev/null 2>&1; unzip -p /tmp/ba.zip desc.txt | head -5; unzip -l /tmp/ba.zip | tail -3; }
  done
done
/sbin/debugfs -R "cat /etc/build.prop" $A/product.img 2>/dev/null | grep -iE 'launcher|home|sf\.|lcd_density|bootanim' | head
/sbin/debugfs -R "ls /priv-app" $A/product.img 2>/dev/null | tr -s ' ' '\n' | grep -iE 'launch|trebuchet|home' | head
/sbin/debugfs -R "ls /priv-app" $A/system_ext.img 2>/dev/null | tr -s ' ' '\n' | grep -iE 'launch|trebuchet|home' | head
