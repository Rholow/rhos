#!/bin/bash
# (root) Copies the RhOS runtime files (sgo-os/runtime/linux) into the rootfs, normalizing line endings.
set -euo pipefail
R=/home/usuario/sgo-rootfs/noble
cp -a /mnt/c/SGO_Work/sgo-os/runtime/linux/. $R/
find $R/usr/lib/sgo $R/usr/share/sgo -type f -exec sed -i 's/\r$//' {} +
chmod 0755 $R/usr/lib/sgo/*
rm -f $R/usr/share/sgo/apps/org.sgo.linux.steam.app      # Steam now has its own tab
ls -la $R/usr/lib/sgo $R/usr/share/sgo/apps
