#!/bin/bash
# RhOS 2.0.2: build + tests + package update (initramfs, boot.scr, boot art, DepotDownloader via rhos/runtimes/linux.d).
set -uo pipefail
R=/mnt/c/SGO_Work/release/RhOS_2.0; B=~/sgo-os-build; S=/mnt/c/SGO_Work/sgo-os; T=$S/tests
bash $S/build.sh > /tmp/build82.log 2>&1 || { grep -E 'error|Error' /tmp/build82.log | head -30; exit 1; }
echo "== avisos: $(grep -c warning /tmp/build82.log)"; grep warning /tmp/build82.log | head -5
python3 - <<'EOF'
import gzip
d = gzip.open("/home/usuario/sgo-os-build/initramfs").read()
for n in (b"usr/lib/sgo/sgo-padd", b"usr/lib/sgo/vtshim.so", b"usr/lib/sgo/clock-sync", b"sgo/android/bootanimation.zip"): print(n.decode(), "presente" if n in d else "AUSENTE")
EOF
file $B/bin/vtshim.so | sed 's/,.*BuildID.*//'
for t in test_boot_vm.sh test_bthci.sh test_clock.sh test_qr.sh test_pkg.sh test_android_container.sh; do
  echo "== $t"; bash $T/$t 2>&1 | grep -E 'FALHOU|falhas|TESTE' | tail -3
done
for s in $S/runtime/linux/usr/lib/sgo/*; do head -1 "$s" | grep -q '^#!' || continue; if head -1 "$s" | grep -q python; then python3 -m py_compile "$s"; elif head -1 "$s" | grep -q bash; then bash -n "$s"; else sh -n "$s"; fi || echo "ERRO sintaxe $s"; done; echo "sintaxe ok"
echo "== interface"; bash $T/test_ui_rhos.sh 2>&1 | tail -2
# package
MK=~/sgo-uboot-booti-build-01/tools/mkimage
$MK -A arm -O linux -T script -C none -n "RhOS boot" -d $S/boot/boot.cmd $R/dados/sd/switchroot/rhos/boot.scr > /dev/null
cp $B/initramfs $R/dados/sd/switchroot/rhos/initramfs
# runtime squashfs (only when rebuilt since the package copy)
[ ~/sgo-rootfs/linux.sqfs -nt $R/dados/sd/rhos/runtimes/linux.sqfs ] && cp ~/sgo-rootfs/linux.sqfs $R/dados/sd/rhos/runtimes/linux.sqfs && echo "runtime novo copiado: $(du -h $R/dados/sd/rhos/runtimes/linux.sqfs | cut -f1)"
mkdir -p $R/dados/sd/rhos/runtimes/linux.d/opt/sgo-steam
cp ~/sgo-steam/out/DepotDownloader $R/dados/sd/rhos/runtimes/linux.d/opt/sgo-steam/DepotDownloader
chmod 755 $R/dados/sd/rhos/runtimes/linux.d/opt/sgo-steam/DepotDownloader
cd $R/dados
( cd sd && find . -type f | sort | while read -r f; do sha256sum "$f"; done ) | sed 's#  \./#  ./sd/#' > SHA256SUMS.new && mv SHA256SUMS.new SHA256SUMS.txt
sha256sum --quiet -c SHA256SUMS.txt && echo "SHA-256 do pacote: $(grep -c . SHA256SUMS.txt) arquivos conferem"
grep -E 'initramfs|boot.scr|DepotDownloader|bootlogo' SHA256SUMS.txt
