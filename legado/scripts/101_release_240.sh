#!/bin/bash
# RhOS 2.4.0: build + ALL PC tests + package (release/RhOS_2.0). Root tests: scripts/101r_root_tests.sh.
set -uo pipefail
R=/mnt/c/SGO_Work/release/RhOS_2.0; B=~/sgo-os-build; S=/mnt/c/SGO_Work/sgo-os; T=$S/tests
FAILS=0
rm -rf $S/runtime/linux/usr/lib/sgo/__pycache__     # never into the initramfs
bash $S/build.sh > /tmp/build101.log 2>&1 || { grep -E 'error|Error' /tmp/build101.log | head -30; exit 1; }
echo "== avisos do compilador: $(grep -c warning /tmp/build101.log)"; grep warning /tmp/build101.log | head -5
python3 - <<'EOF'
import gzip
d = gzip.open("/home/usuario/sgo-os-build/initramfs").read()
for n in (b"usr/lib/sgo/sgo-padd", b"usr/lib/sgo/vtshim.so", b"usr/lib/sgo/xthreads.so", b"usr/lib/sgo/dotnet_env", b"usr/lib/sgo/x11-app", b"usr/lib/sgo/clock-sync", b"sgo/android/bootanimation.zip", b"VERSION_ID=2.4.0"):
    print(n.decode(), "presente" if n in d else "AUSENTE")
print("l4t-fallback", "AUSENTE (ok)" if b"usr/lib/sgo/l4t-fallback" not in d else "PRESENTE (deveria ter saído)")
EOF
for t in test_boot_vm.sh test_bthci.sh test_clock.sh test_qr.sh test_pkg.sh test_android_container.sh test_steam_covers.sh test_steam_download.sh test_play.sh; do
  out=$(bash $T/$t 2>&1); rc=$?
  echo "== $t (rc=$rc)"; echo "$out" | grep -E 'FALHOU|falhas|TESTE|ok:|PULADO' | tail -4
  [ $rc -eq 0 ] || FAILS=$((FAILS+1))
done
for s in $S/runtime/linux/usr/lib/sgo/*; do head -1 "$s" | grep -q '^#!' || continue; if head -1 "$s" | grep -q python; then python3 -c 'import ast,sys; ast.parse(open(sys.argv[1]).read())' "$s"; elif head -1 "$s" | grep -q bash; then bash -n "$s"; else sh -n "$s"; fi || { echo "ERRO sintaxe $s"; FAILS=$((FAILS+1)); }; done; echo "== sintaxe dos scripts do runtime ok"
echo "== interface"; bash $T/test_ui_rhos.sh 2>&1 | tail -2
# package
MK=~/sgo-uboot-booti-build-01/tools/mkimage
$MK -A arm -O linux -T script -C none -n "RhOS boot" -d $S/boot/boot.cmd $R/dados/sd/switchroot/rhos/boot.scr > /dev/null
cp $B/initramfs $R/dados/sd/switchroot/rhos/initramfs
[ ~/sgo-rootfs/linux.sqfs -nt $R/dados/sd/rhos/runtimes/linux.sqfs ] && cp ~/sgo-rootfs/linux.sqfs $R/dados/sd/rhos/runtimes/linux.sqfs && echo "runtime novo copiado: $(du -h $R/dados/sd/rhos/runtimes/linux.sqfs | cut -f1)"
mkdir -p $R/dados/sd/rhos/runtimes/linux.d/opt/sgo-steam
cp ~/sgo-steam/out/DepotDownloader $R/dados/sd/rhos/runtimes/linux.d/opt/sgo-steam/DepotDownloader
chmod 755 $R/dados/sd/rhos/runtimes/linux.d/opt/sgo-steam/DepotDownloader
cmp -s ~/sgo-rootfs/linux.sqfs $R/dados/sd/rhos/runtimes/linux.sqfs && echo "runtime do pacote = runtime gerado ($(sha256sum < ~/sgo-rootfs/linux.sqfs | cut -c1-16))" || { echo "FALHOU: runtime do pacote difere"; FAILS=$((FAILS+1)); }
cd $R/dados
( cd sd && find . -type f | sort | while read -r f; do sha256sum "$f"; done ) | sed 's#  \./#  ./sd/#' > SHA256SUMS.new && mv SHA256SUMS.new SHA256SUMS.txt
sha256sum --quiet -c SHA256SUMS.txt && echo "SHA-256 do pacote: $(grep -c . SHA256SUMS.txt) arquivos conferem" || FAILS=$((FAILS+1))
grep -E 'initramfs|boot.scr|DepotDownloader|linux.sqfs' SHA256SUMS.txt
echo "== RESULTADO: $FAILS falhas"; exit $FAILS
