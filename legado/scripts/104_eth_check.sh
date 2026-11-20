#!/bin/bash
A=/mnt/c/SGO_Work/release/RhOS_2.0/dados/sd/rhos/android; V=/mnt/c/SGO_Work/release/RhOS_2.0/dados/sd/rhos/vendor.img
file $A/system.img | cut -c1-100
for img in $A/system.img $V $A/product.img; do
  for d in /system/etc/permissions /etc/permissions; do /sbin/debugfs -R "ls -l $d" $img 2>/dev/null | grep -iE 'ethernet|tv\.|handheld|tablet' ; done
done
/sbin/debugfs -R "ls -l /system/framework" $A/system.img 2>/dev/null | grep -i -E 'service-connectivity|ethernet' | head
/sbin/debugfs -R "cat /etc/vintf/manifest.xml" $V 2>/dev/null | head -0
/sbin/debugfs -R "ls -l /system/apex" $A/system.img 2>/dev/null | grep -i tether
