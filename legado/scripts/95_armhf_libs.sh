#!/bin/bash
# (root) 32-bit (armhf) libraries for Steam's 32-bit parts under Box86; fix the runtime root ownership
set -uo pipefail
R=/home/usuario/sgo-rootfs/noble; L=/home/usuario/sgo-rootfs/steam-client-build.log
exec > >(tee -a $L) 2>&1
echo "=== $(date) armhf"
chown root:root $R; chmod 755 $R
for m in proc sys dev dev/pts; do mountpoint -q $R/$m || mount --bind /$m $R/$m; done
cp /etc/resolv.conf $R/etc/resolv.conf
C() { chroot $R /usr/bin/env DEBIAN_FRONTEND=noninteractive PATH=/usr/sbin:/usr/bin:/sbin:/bin "$@"; }
echo "--- por que libx11-6:armhf não instala:"
C apt-cache policy libx11-6:armhf libx11-6:arm64 | grep -E 'libx11|Installed|Candidate'
C apt-get install -y -q --simulate libx11-6:armhf 2>&1 | tail -6
ls $R/etc/apt/preferences.d/ 2>/dev/null; cat $R/etc/apt/preferences.d/* 2>/dev/null | head -20
