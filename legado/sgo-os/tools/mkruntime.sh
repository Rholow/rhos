#!/bin/bash
# (root) Packs the Linux runtime rootfs into a squashfs for the card (FAT32: must stay under 4 GiB).
set -euo pipefail
R=/home/usuario/sgo-rootfs/noble; O=/home/usuario/sgo-rootfs/linux.sqfs
mountpoint -q $R/proc && umount -l $R/proc; mountpoint -q $R/dev && umount -l $R/dev
chroot $R dpkg-query -W -f '${Package} ${Version}\n' > /home/usuario/sgo-rootfs/linux.packages.txt
rm -f $O
# gzip (zlib) is the ONLY squashfs compressor in the official LineageOS kernel (CONFIG_SQUASHFS_ZLIB=y, no XZ/LZ4/LZO):
# an xz image does not mount on the Switch ("Filesystem uses xz compression. This is not supported", RhOS 1.0.1).
# 128 KiB blocks: the kernel has a single decompressor (SQUASHFS_DECOMP_SINGLE), small blocks keep random reads cheap.
mksquashfs $R $O -comp gzip -b 128K -no-xattrs -noappend -no-progress -mkfs-time 1794700800 -all-time 1794700800 \
  -wildcards -e 'proc/*' 'sys/*' 'dev/*' 'run/*' 'tmp/*' 'var/cache/apt/archives/*.deb' 'var/lib/apt/lists/*_Packages' > /home/usuario/sgo-rootfs/mksquashfs.log
ls -l $O; sha256sum $O
SZ=$(stat -c %s $O); [ $SZ -lt 4294967295 ] || { echo "MAIOR QUE 4 GiB: nao cabe em FAT32"; exit 1; }
chown usuario:usuario $O /home/usuario/sgo-rootfs/linux.packages.txt
echo MKRUNTIME_DONE
