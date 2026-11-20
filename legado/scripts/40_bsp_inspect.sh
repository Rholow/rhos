#!/bin/bash
R=/home/usuario/sgo-rootfs/noble
grep -nE 'mount|cp |dd |boot_disk|mmcblk|bootloader|switchroot|rm |flash' $R/var/lib/dpkg/info/switch-bsp.postinst | head -40
echo "== quem depende de switch-bsp / meta"
grep -B30 -E '^Depends:.*(switch-bsp|nintendo-switch-meta)' $R/var/lib/dpkg/status | grep -E '^Package:|^Depends:' | head
echo "== pacotes do repo L4T instalados"
chroot $R dpkg-query -W -f '${Package} ${Version}\n' 2>/dev/null | grep -E 'l4t|switch|nintendo|nvidia'
