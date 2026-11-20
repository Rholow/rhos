#!/bin/bash
# What does bluedroid_pm (Tegra BT power/wake) expose, and how does LineageOS's libbt use it?
V=~/sgo-lineage/img-gapps/vendor.img
/sbin/debugfs -R "dump /lib/modules/bluedroid_pm.ko /tmp/bpm.ko" $V >/dev/null 2>&1
echo "== bluedroid_pm strings"; strings -n 4 /tmp/bpm.ko | grep -iE 'proc|sleep|lpm|wake|rfkill|gpio|host|ext_|btwake|reset|power' | sort -u | head -50
/sbin/debugfs -R "dump /lib64/libbt-vendor.so /tmp/libbtv.so" $V >/dev/null 2>&1
echo "== libbt-vendor strings"; strings -n 4 /tmp/libbtv.so | grep -iE 'proc|sleep|lpm|wake|delay|settle|baud|ttyTHS|hcd|upio|rfkill' | sort -u | head -60
echo "== DT bluedroid"; for d in ~/sgo-lineage/dtb/*; do strings -n 4 "$d" | grep -iE 'bluedroid|bt_|bt-|wake' | sort -u | head -20; break; done
