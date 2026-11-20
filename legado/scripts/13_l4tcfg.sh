#!/bin/bash
W=~/sgo-audit/ref; mkdir -p $W; cd $W
for z in /mnt/c/SGO_Work/ref/switchroot__*.zip; do d=$(basename "$z" .zip); [ -d "$d" ] || { mkdir "$d"; unzip -q -o "$z" -d "$d"; }; done
find . -maxdepth 3 | head -40
for t in $(find . -name '*.tar.gz' -maxdepth 3); do d=$(dirname $t)/src; [ -d $d ] || { mkdir $d; tar xzf $t -C $d; }; done
echo "== arquivos de boot =="
find . -type f \( -iname '*boot*' -o -iname '*uenv*' -o -iname '*.ini' -o -iname '*.cmd' -o -iname '*.scr*' -o -iname '*initramfs*' \) | head -40
