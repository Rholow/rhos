#!/bin/bash
V=/home/usuario/sgo-lineage/img-gapps/vendor.img
M=/home/usuario/sgo-mnt-vendor
mkdir -p $M
mountpoint -q $M || mount -o loop,ro $V $M
sed -n 40,200p $M/bin/wifi_loader.sh
echo ===BT; cat $M/bin/bt_loader.sh
ls $M/bin/*.sh
