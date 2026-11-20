#!/bin/bash
# (root) every MindTheGapps file must exist with the same size in the integrated images
W=/home/usuario/sgo-lineage; O=$W/img-gapps; S=$W/gapps/system; M=$W/mnt; miss=0; n=0
chk() { # srcdir image prefix
  mount -o loop,ro $O/$2.img $M
  while read -r f; do n=$((n+1)); [ "$(stat -c %s "$1/$f")" = "$(stat -c %s "$M/$3$f" 2>/dev/null)" ] || { miss=$((miss+1)); echo "faltando: $2 $f"; }; done < <(cd $1 && find . -type f | sed 's|^\./||')
  df -h $M | tail -1; umount $M
}
chk $S/product product ""
chk $S/system_ext system_ext ""
echo "verificados: $n, faltando: $miss"
