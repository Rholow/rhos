#!/bin/bash
# (root) Read-only look into the RhOS data volume on the microSD (teste 8 / RhOS 2.2.0).
set -u
O=/mnt/c/SGO_Work/logs_teste8/vol; mkdir -p $O
mkdir -p /mnt/d; mountpoint -q /mnt/d || mount -t drvfs D: /mnt/d -o ro || exit 1
T=""; s=0; L=""
for f in /mnt/d/rhos/vol/vol*.img; do
  l=$(losetup -r -f --show "$f"); L="$L $l"; n=$(blockdev --getsz $l)
  T="$T$s $n linear $l 0\n"; s=$((s + n))
done
printf "$T" | dmsetup create rhosvol-ro8 --readonly || exit 1
mkdir -p /mnt/rhosvol8; mount -o ro,noload /dev/mapper/rhosvol-ro8 /mnt/rhosvol8 || echo "mount falhou"
V=/mnt/rhosvol8
ls -la $V $V/home/linux 2>&1 | head -80
for f in home/linux/.sgo-xorg.log home/linux/.sgo-xorg-l4t327.log home/linux/.sgo-xorg.log.old home/linux/.rhos-steam-client.log \
         home/linux/.rhos-net/netd.log home/linux/.rhos-bt/btd.log home/linux/.rhos-update/state android/sgo-android.log \
         home/linux/.sgo-steam/state home/linux/.sgo-steam/library.tsv home/linux/.sgo-steam/download.log home/linux/.sgo-steam/library.log; do
  [ -f "$V/$f" ] && cp "$V/$f" "$O/$(basename $f)" && echo "copiado $f"
done
ls -la $V/home/linux/.sgo-steam 2>/dev/null | head -40
cp $V/home/linux/.sgo-steam/*.log $O/ 2>/dev/null
ls $V/home/linux/.sgo-steam/covers 2>/dev/null | wc -l
ls -la $V/home/linux/games 2>/dev/null; du -sh $V/home/linux/games/* 2>/dev/null
cat $V/home/linux/.sgo-steam/progress/* 2>/dev/null
ls -la $V/root 2>/dev/null | head -40
ls -la $V/upper $V/overlay 2>/dev/null | head
find $V -maxdepth 3 -name '*.log' -newer $V/home 2>/dev/null | head -40
umount /mnt/rhosvol8; dmsetup remove rhosvol-ro8; for l in $L; do losetup -d $l; done; umount /mnt/d
echo FIM
