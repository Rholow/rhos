#!/bin/bash
R=/home/usuario/sgo-rootfs/noble
ls $R/usr/lib/steam/bin_steam.sh 2>&1 | sed 's/^/steam oficial: /'
chroot $R dpkg -l steam-launcher box86-tegrax1 nvidia-l4t-core 2>/dev/null | grep -E '^ii|^un' | awk '{print $1, $2, $3}'
grep -v '^#' $R/etc/ld.so.conf.d/nvidia-tegra.conf
rm -rf /mnt/c/SGO_Work/sgo-os/runtime/linux/usr/lib/sgo/__pycache__ && echo "__pycache__ removido"
