#!/bin/bash
# (root) What broke RhOS 1.0.1 on the console, checked on the PC so it cannot come back:
#  1. squashfs images must use gzip (the official LineageOS kernel only has SQUASHFS_ZLIB)
#  2. the ext4 created at first boot (runtime mkfs.ext4 + init's options) must only use features kernel 4.9 knows
#  3. kernel modules shipped by RhOS must match the official kernel (vermagic + every symbol CRC)
#  4. the Android container fstab must not reference eMMC/SD block devices
set -u
pass=0; fail=0
ok() { echo "OK   $*"; pass=$((pass+1)); }
ko() { echo "FALHA $*"; fail=$((fail+1)); }
SQ=${1:-/home/usuario/sgo-rootfs/linux.sqfs}; R=/home/usuario/sgo-rootfs/noble
c=$(unsquashfs -s "$SQ" 2>/dev/null | sed -n 's/^Compression //p')
[ "$c" = gzip ] && ok "linux.sqfs usa gzip" || ko "linux.sqfs usa '$c' (kernel só lê gzip)"
# 2. mkfs with the exact init.c arguments, using the runtime's own mkfs.ext4 (through qemu)
OPTS=$(grep -o '"-O", "[^"]*"' /mnt/c/SGO_Work/sgo-os/src/init.c | sed 's/.*", "//; s/"$//')
IMG=/tmp/rhos-mkfs-test.img; rm -f $IMG; truncate -s 2G $IMG
cp $IMG $R/tmp/vol.img 2>/dev/null; rm -f $IMG
if chroot $R /sbin/mkfs.ext4 -F -q -L RhOS -m 1 -i 32768 -J size=128 -O "$OPTS" -E lazy_itable_init=1,nodiscard /tmp/vol.img; then
  feats=$(dumpe2fs -h $R/tmp/vol.img 2>/dev/null | sed -n 's/^Filesystem features: *//p')
  allowed=" has_journal ext_attr resize_inode dir_index filetype extent flex_bg sparse_super large_file huge_file dir_nlink extra_isize 64bit metadata_csum uninit_bg needs_recovery "
  bad=""; for f in $feats; do case "$allowed" in *" $f "*) ;; *) bad="$bad $f";; esac; done
  [ -z "$bad" ] && ok "ext4 do volume: recursos compatíveis com 4.9 ($feats)" || ko "ext4 com recursos que o kernel 4.9 não monta:$bad"
else ko "mkfs.ext4 do runtime falhou com as opções do init"; fi
rm -f $R/tmp/vol.img
# 3.
CRC=$(mktemp)     # own temp file: a /tmp file left by another user cannot be overwritten by root (protected_regular)
bash /mnt/c/SGO_Work/scripts/88_crc_verify.sh > $CRC 2>&1 && ok "módulos: $(head -1 $CRC)" || { ko "CRCs/vermagic"; cat $CRC; }
grep -q "hci_vhci.ko: vermagic IGUAL.* 0 divergentes" $CRC && ok "hci_vhci.ko compatível" || ko "hci_vhci.ko"
grep -q "binfmt_misc.ko: vermagic IGUAL.* 0 divergentes" $CRC && ok "binfmt_misc.ko compatível" || ko "binfmt_misc.ko"
rm -f $CRC
# 4.
F=$(sed -n '/fstab for the container/,/fclose/p' /mnt/c/SGO_Work/sgo-os/src/sgo_android.c | grep '^ *\(fputs(\)\?"')
echo "$F" | grep -q "first_stage_mount" && ! echo "$F" | grep -q "mmcblk\|by-name/misc\|zram" && ok "fstab do contêiner Android sem eMMC/SD/zram" || ko "fstab do contêiner"
grep -q 'mount("selinuxfs"' /mnt/c/SGO_Work/sgo-os/src/sgo_android.c && ok "selinuxfs montado para o init do Android" || ko "selinuxfs"
echo "compat: $pass ok, $fail falhas"
[ $fail = 0 ]
