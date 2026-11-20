#!/bin/bash
# (root) L4T 32.3.1 -> 32.7 GPU userspace in the runtime (Vulkan 1.2), only packages that exist in noble-32-7
set -uo pipefail
R=/home/usuario/sgo-rootfs/noble; L=/home/usuario/sgo-rootfs/steam-client-build.log
exec > >(tee -a $L) 2>&1
echo "=== $(date) L4T 32.7"
for m in proc sys dev dev/pts; do mountpoint -q $R/$m || mount --bind /$m $R/$m; done
cp /etc/resolv.conf $R/etc/resolv.conf
C() { chroot $R /usr/bin/env DEBIAN_FRONTEND=noninteractive PATH=/usr/sbin:/usr/bin:/sbin:/bin "$@"; }
C apt-get update -q > /dev/null 2>&1
echo "--- candidatos:"; C apt-cache policy nvidia-l4t-core nvidia-l4t-3d-core nvidia-l4t-x11 nvidia-l4t-wayland 2>/dev/null | grep -E '^nvidia|Installed|Candidate'
PK=$(C dpkg-query -W -f '${Package}\n' 'nvidia-l4t-*' 2>/dev/null | tr '\n' ' ')
echo "--- instalados: $PK"
C apt-get install -y -q -o Dpkg::Options::=--force-confdef -o Dpkg::Options::=--force-confold $PK 2>&1 | tail -12
echo "--- depois:"; C dpkg-query -W -f '${Package} ${Version}\n' nvidia-l4t-core nvidia-l4t-3d-core 2>/dev/null
find $R/usr/lib/aarch64-linux-gnu/tegra $R/etc/vulkan $R/usr/share/vulkan -name 'nvidia_icd.json' -exec grep -H apiVersion {} \; 2>/dev/null
cp $R/etc/resolv.conf.rhos $R/etc/resolv.conf 2>/dev/null
for m in dev/pts dev sys proc; do umount $R/$m 2>/dev/null; done
echo "=== FIM L4T"
