#!/bin/bash
# RhOS 2.0.1: new initramfs + boot.scr into the RhOS_2.0 package (in place), checksums refreshed and verified.
set -euo pipefail
R=/mnt/c/SGO_Work/release/RhOS_2.0; B=~/sgo-os-build; S=/mnt/c/SGO_Work/sgo-os
MK=~/sgo-uboot-booti-build-01/tools/mkimage
$MK -A arm -O linux -T script -C none -n "RhOS boot" -d $S/boot/boot.cmd /tmp/boot.scr > /dev/null
strings /tmp/boot.scr | grep -o 'loglevel=3 audit=0' > /dev/null && echo "boot.scr: loglevel=3 audit=0"
cp /tmp/boot.scr $R/dados/sd/switchroot/rhos/boot.scr
cp $B/initramfs $R/dados/sd/switchroot/rhos/initramfs
cd $R/dados
for f in sd/switchroot/rhos/boot.scr sd/switchroot/rhos/initramfs; do
  H=$(sha256sum "$f" | cut -d' ' -f1)
  sed -i -E "s#^[0-9a-f]{64}(  \./${f//\//\\/})\$#$H\1#" SHA256SUMS.txt
  echo "$H  $f"
done
sha256sum --quiet -c SHA256SUMS.txt && echo "SHA-256 do pacote: todos conferem ($(grep -c . SHA256SUMS.txt) arquivos)"
