#!/bin/bash
# (root) RhOS 2.6: strace in the runtime, so x11-app can record which open/ioctl makes the NVIDIA X driver fail
# ("Failed to initialize the NVIDIA graphics device", teste 9) - then regenerate linux.sqfs.
set -e
R=/home/usuario/sgo-rootfs/noble
mount -t proc proc $R/proc; mount --rbind /dev $R/dev; trap 'umount -l $R/proc; umount -l $R/dev' EXIT
cp $R/etc/resolv.conf $R/etc/resolv.conf.rhos-keep; cp /etc/resolv.conf $R/etc/resolv.conf
chroot $R /usr/bin/env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends strace 2>&1 | grep -E '^(Setting up|Get|E:)' | head
cp $R/etc/resolv.conf.rhos-keep $R/etc/resolv.conf; rm -f $R/etc/resolv.conf.rhos-keep
chroot $R apt-get clean
chroot $R /bin/sh -c 'strace -V | head -1'
umount -l $R/proc; umount -l $R/dev; trap - EXIT
bash /mnt/c/SGO_Work/sgo-os/tools/mkruntime.sh 2>&1 | tail -3
ls -l /home/usuario/sgo-rootfs/linux.sqfs
