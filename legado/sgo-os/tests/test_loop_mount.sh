#!/bin/bash
# Real-kernel check of the init storage code: FAT32 card with volume pieces, a runtime squashfs and vendor.img,
# mounted through loop devices exactly like on the Switch. Run as root: wsl -u root bash tests/test_loop_mount.sh
# (re-executes itself in a private mount namespace so nothing leaks into the host).
set -u
if [ "${1:-}" != inner ]; then exec unshare -m --propagation private bash "$0" inner; fi
S=/mnt/c/SGO_Work/sgo-os; T=/tmp/rhos-looptest; rm -rf $T; mkdir -p $T/stage $T/vend
for c in mkfs.vfat mksquashfs mkfs.ext4 gcc losetup; do command -v $c >/dev/null || { echo "falta $c"; exit 2; }; done
gcc -O1 -w -I$S/src -o $T/harness $S/tests/loop_harness.c $S/src/sgo_pkg.c $S/src/sgo_mem.c $S/src/sgo_clock.c $S/src/sgo_audiod.c $S/src/sgo_audio.c $S/src/sgo_sfx.c -lm -pthread || exit 2
truncate -s 600M $T/card.img; mkfs.vfat -F 32 -n RHOS $T/card.img >/dev/null
mkdir -p /sgo/sd; mount -o loop $T/card.img /sgo/sd || exit 2
mkdir -p /sgo/sd/rhos/vol /sgo/sd/rhos/runtimes
for i in 000 001 002; do head -c 64M /dev/urandom > /sgo/sd/rhos/vol/vol$i.img; done   # garbage, like reserved space
echo x > /sgo/sd/rhos/vol/.format
# minimal "linux" runtime: mkfs.ext4 + its libraries
mkdir -p $T/stage/sbin $T/stage/dev; cp /sbin/mke2fs $T/stage/sbin/mkfs.ext4
for l in $(ldd /sbin/mke2fs | grep -oE '/[^ ]+'); do mkdir -p $T/stage$(dirname $l); cp -L $l $T/stage$l; done
[ -e /lib64 ] && [ ! -e $T/stage/lib64 ] && cp -a /lib64 $T/stage/ 2>/dev/null
mksquashfs $T/stage /sgo/sd/rhos/runtimes/linux.sqfs -comp gzip -quiet -noappend >/dev/null
echo "vendor-ok" > $T/vend/hello; mkfs.ext4 -q -d $T/vend $T/vendor.img 8M; cp $T/vendor.img /sgo/sd/rhos/vendor.img
umount /sgo/sd; CARD=$(losetup -f --show $T/card.img); mount -o ro $CARD /sgo/sd   # like init: rw device, card mounted read-only at first
mkdir -p /sgo/data /run
$T/harness 2>&1 | grep -E 'HARNESS|sgo-init'
P=0; F=0
ok() { if eval "$2"; then P=$((P+1)); echo "ok: $1"; else F=$((F+1)); echo "FALHOU: $1"; fi; }
ok "volume ext4 montado em /sgo/data" "findmnt -n -o FSTYPE /sgo/data | grep -q ext4"
ok "volume com os 3 pedaços (~190 MiB)" "findmnt -n /sgo/data >/dev/null && [ \$(df -m --output=size /sgo/data | tail -1) -gt 150 ]"
ok "marcador .format removido" "[ ! -e /sgo/sd/rhos/vol/.format ]"
ok "escrita no volume" "echo teste > /sgo/data/t && sync && [ \"\$(cat /sgo/data/t)\" = teste ]"
ok "runtime linux montado (overlay)" "[ -x /sgo/rt/linux/sbin/mkfs.ext4 ]"
ok "vendor montado e legível" "[ \"\$(cat /vendor/hello)\" = vendor-ok ]"
# autoclear: after unmounting, the loop devices must go away by themselves
umount /vendor; umount /sgo/rt/linux; umount /sgo/rt/.linux.ro; umount /sgo/data; dmsetup remove sgovol 2>/dev/null
sleep 1
ok "loops liberados ao desmontar (autoclear)" "! losetup -a | grep -qE 'vendor.img|linux.sqfs|vol00'"
# second boot: no .format, the existing ext4 must mount with the data kept
$T/harness 2>&1 | grep -E 'HARNESS' | head -1
ok "2ª inicialização mantém os dados" "findmnt -n /sgo/data >/dev/null && [ \"\$(cat /sgo/data/t 2>/dev/null)\" = teste ]"
umount -R /vendor /sgo/rt/linux /sgo/rt/.linux.ro /sgo/data 2>/dev/null; dmsetup remove sgovol 2>/dev/null; umount /sgo/sd; losetup -d $CARD
rm -f /sgo/data/t
echo "TESTE LOOP: $P ok, $F falhas"
