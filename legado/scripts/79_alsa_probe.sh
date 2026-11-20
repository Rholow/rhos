#!/bin/bash
R=~/sgo-rootfs/noble
head -30 $R/usr/share/alsa/init/postinit/00-tegra.conf; echo ====
head -80 $R/usr/share/alsa/init/postinit/01-tegra-rt565x.conf; wc -l $R/usr/share/alsa/init/postinit/01-tegra-rt565x.conf
sed -n 4141,4175p ~/sgo-lineage/dtb/lineage_fric.dts
