#!/bin/bash
# Creates the SGO data volume: an empty ext4 image using only features the 4.9 kernel understands.
set -euo pipefail
O=/mnt/c/SGO_Work/release/data.img
T=~/sgo-os-build/data.img
rm -f $T; truncate -s 2G $T
/usr/sbin/mkfs.ext4 -q -F -L SGODATA -m 0 -E root_owner=0:0 \
  -O none,has_journal,ext_attr,resize_inode,dir_index,filetype,extent,flex_bg,sparse_super,large_file,huge_file,dir_nlink,extra_isize $T
/usr/sbin/dumpe2fs -h $T 2>/dev/null | grep -E "features|Block count|Volume name"
cp $T $O
sha256sum $O | cut -c1-64
