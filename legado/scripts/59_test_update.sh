#!/bin/bash
# (root) runs "rhos-update check" inside the real ARM64 runtime (qemu-user chroot) against GitHub, then cleans up.
set -u
R=/home/usuario/sgo-rootfs/noble
bash /mnt/c/SGO_Work/scripts/46_sync_runtime.sh > /dev/null
mount -t proc proc $R/proc; mount --bind /dev $R/dev
cp /etc/resolv.conf $R/etc/resolv.conf.test; mv $R/etc/resolv.conf $R/etc/resolv.conf.keep; cp /etc/resolv.conf $R/etc/resolv.conf
timeout 600 chroot $R /usr/lib/sgo/rhos-update check; echo "rc=$?"
cat $R/root/.rhos-update/state; cut -f1-4 $R/root/.rhos-update/available.tsv
mv -f $R/etc/resolv.conf.keep $R/etc/resolv.conf; rm -f $R/etc/resolv.conf.test
rm -rf $R/root/.rhos-update $R/var/lib/rhos
umount -l $R/proc $R/dev
