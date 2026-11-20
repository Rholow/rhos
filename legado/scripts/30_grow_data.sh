#!/bin/bash
# Grows a copy of the card's data.img (ext4) to 4000 MiB, keeping its contents. Input/output paths as args.
set -euo pipefail
IN=$1; OUT=$2; W=/home/usuario/sgo-dataimg; mkdir -p $W
cp "$IN" $W/data.img
/sbin/e2fsck -fy $W/data.img > $W/fsck1.log 2>&1 || { r=$?; [ $r -le 1 ] || { cat $W/fsck1.log; exit 1; }; }
truncate -s 4000M $W/data.img
/sbin/resize2fs $W/data.img > $W/resize.log 2>&1 || { cat $W/resize.log; exit 1; }
/sbin/e2fsck -fn $W/data.img > $W/fsck2.log 2>&1 || { cat $W/fsck2.log; exit 1; }
/sbin/dumpe2fs -h $W/data.img 2>/dev/null | grep -E 'Block count|Free blocks|Block size'
cp $W/data.img "$OUT"; sha256sum "$OUT"
echo GROW_DONE
