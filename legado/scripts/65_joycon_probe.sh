#!/bin/bash
L=~/sgo-lineage; V=$L/img-gapps/vendor.img
M=$(/sbin/debugfs -R "ls -p /lib/modules" $V 2>/dev/null | awk -F/ '{print $6}' | grep -iE 'joy')
echo "modulo: $M"
/sbin/debugfs -R "cat /lib/modules/modules.load" $V 2>/dev/null | grep -n -iE 'joy'
/sbin/debugfs -R "dump /lib/modules/$M /tmp/jc.ko" $V >/dev/null 2>&1
modinfo /tmp/jc.ko 2>/dev/null | grep -vE '^(srcversion|vermagic|intree)'
echo "== strings"; strings -n 4 /tmp/jc.ko | grep -viE '^\.|__ksymtab|^_' | grep -iE 'pair|mac|bt|addr|link|key|sysfs|param|host|serial|jc|joy' | sort -u | head -80
echo "== vendor init mentions"
/sbin/debugfs -R "rdump /etc /tmp/v65e" $V >/dev/null 2>&1; grep -rIn -iE 'joycon|jc_|bt_mac|hidp' /tmp/v65e 2>/dev/null | head -30
/sbin/debugfs -R "ls -p /bin" $V 2>/dev/null | awk -F/ '{print $6}' | grep -iE 'joy|bt|blue|mac'
rm -rf /tmp/v65e
