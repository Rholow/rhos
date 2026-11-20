#!/bin/bash
# (root) the user decided not to ship Aurora Store yet: remove it from product.img
set -euo pipefail
O=/home/usuario/sgo-lineage/img-gapps; M=/home/usuario/sgo-lineage/mnt
mount -o loop $O/product.img $M
rm -rf $M/priv-app/AuroraStore $M/etc/permissions/privapp-permissions-com.aurora.store.xml
ls $M/priv-app | grep -ci aurora || echo "Aurora removida"
sync; umount $M
/sbin/e2fsck -fn $O/product.img > /dev/null 2>&1 && echo "product.img íntegro"
chown usuario:usuario $O/product.img
