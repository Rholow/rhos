#!/bin/bash
R=/home/usuario/sgo-rootfs/noble
cd $R/usr/share/vulkan/icd.d && for f in *.json; do [ "$f" = lvp_icd.json ] || rm -f "$f"; done; ls
# the 2.2.0 32.7 flag/fallback are gone with the 2.1.0 rootfs; nothing in /opt/rhos
ls $R/opt
