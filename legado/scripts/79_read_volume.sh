#!/bin/bash
# (root) Read-only look into the RhOS data volume on the microSD (27 pieces joined like the console does).
set -u
O=/mnt/c/SGO_Work/logs_teste4/vol; mkdir -p $O
mkdir -p /mnt/d; mountpoint -q /mnt/d || mount -t drvfs D: /mnt/d -o ro || exit 1
T=""; s=0; L=""
for f in /mnt/d/rhos/vol/vol*.img; do
  l=$(losetup -r -f --show "$f"); L="$L $l"; n=$(blockdev --getsz $l)
  T="$T$s $n linear $l 0\n"; s=$((s + n))
done
printf "$T" | dmsetup create rhosvol-ro --readonly || exit 1
mkdir -p /mnt/rhosvol; mount -o ro,noload /dev/mapper/rhosvol-ro /mnt/rhosvol || echo "mount falhou"
V=/mnt/rhosvol
ls $V $V/home/linux 2>&1 | head -40
for f in home/linux/.sgo-xorg.log home/linux/.rhos-net/netd.log home/linux/.rhos-bt/btd.log home/linux/.rhos-update/state android/sgo-android.log; do
  [ -f "$V/$f" ] && cp "$V/$f" "$O/$(basename $f)" && echo "copiado $f"
done
ls -la $V/home/linux/.sgo-steam 2>/dev/null | head
cp $V/home/linux/.sgo-steam/state $O/steam-state 2>/dev/null
umount /mnt/rhosvol; dmsetup remove rhosvol-ro; for l in $L; do losetup -d $l; done; umount /mnt/d
echo FIM
