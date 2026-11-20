#!/bin/bash
L=~/sgo-lineage; V=$L/img-gapps/vendor.img
echo "== kconfig"; grep -E 'CONFIG_BT_|SERIAL_DEV|RFKILL|BCMDHD|BLUEDROID|BT_LPM|BRCM' $L/lineage.config | grep -v '^#'
mkdir -p /tmp/v66; /sbin/debugfs -R "rdump / /tmp/v66" $V >/dev/null 2>&1
echo "== vendor ttyTHS"; grep -rIl 'ttyTHS' /tmp/v66 2>/dev/null | head; grep -rIh 'ttyTHS' /tmp/v66 2>/dev/null | sort -u | head
grep -ral 'ttyTHS' /tmp/v66/lib*/ /tmp/v66/bin 2>/dev/null | head -5
for f in $(grep -ral 'ttyTHS' /tmp/v66 2>/dev/null | head -5); do echo "-- $f"; strings $f | grep -E 'ttyTHS|hcd|patchram|bdaddr' | sort -u | head; done
echo "== bt rc"; grep -rIn -iE 'bluetooth|bt_' /tmp/v66/etc/init 2>/dev/null | head -20
echo "== DT bt"; strings -n 4 $(ls $L/dtb/* | head -1) | grep -iE 'bluetooth|bcm43|brcm|bt-|hci' | sort -u | head -20
rm -rf /tmp/v66
