#!/bin/bash
# RhOS 2.6.0 (Steam: busca, página do jogo, pausa/retomada com motivo; jogo: tela de carregamento e motivo ao fechar;
# HOME volta dos apps da Loja; diagnóstico do NVIDIA; Vulkan em tela cheia): build + ALL PC tests + package.
# Package folder: release/RhOS_2.6 (a copy of RhOS_2.0 made first; RhOS_2.0 stays the 2.5.0 the user is installing).
set -uo pipefail
R=/mnt/c/SGO_Work/release/RhOS_2.6; B=~/sgo-os-build; S=/mnt/c/SGO_Work/sgo-os; T=$S/tests
FAILS=0
[ -d $R/dados ] || { echo "faltando $R (copie RhOS_2.0 para RhOS_2.6 antes)"; exit 1; }
rm -rf $S/runtime/linux/usr/lib/sgo/__pycache__
bash $S/build.sh > /tmp/build108.log 2>&1 || { grep -E 'error|Error' /tmp/build108.log | head -30; exit 1; }
echo "== avisos do compilador: $(grep -c warning /tmp/build108.log)"; grep warning /tmp/build108.log | head -5
python3 - <<'EOF'
import gzip
d = gzip.open("/home/usuario/sgo-os-build/initramfs").read()
for n in (b"usr/lib/sgo/play-cli", b"usr/lib/sgo/steam-details", b"usr/lib/sgo/x11-app", b"nvdiag()", b"vkcube --c 3600 --width 1280 --height 720",
          b"VERSION_ID=2.6.0", b"Buscar na biblioteca Steam", b"Apagar download", b"HOME: voltando ao RhOS", b"WINEDEBUG=fixme-all"):
    print(n.decode(), "presente" if n in d else "AUSENTE")
EOF
for t in test_boot_vm.sh test_bthci.sh test_clock.sh test_qr.sh test_pkg.sh test_android_container.sh test_steam_covers.sh test_steam_download.sh test_play.sh test_store_queue.sh test_steam_flow.sh; do
  out=$(bash $T/$t 2>&1); rc=$?
  echo "== $t (rc=$rc)"; echo "$out" | grep -E 'FALHOU|falhas|TESTE|PULADO' | tail -3
  [ $rc -eq 0 ] || FAILS=$((FAILS+1))
done
for s in $S/runtime/linux/usr/lib/sgo/*; do head -1 "$s" | grep -q '^#!' || continue; if head -1 "$s" | grep -q python; then python3 -c 'import ast,sys; ast.parse(open(sys.argv[1]).read())' "$s"; elif head -1 "$s" | grep -q bash; then bash -n "$s"; else sh -n "$s"; fi || { echo "ERRO sintaxe $s"; FAILS=$((FAILS+1)); }; done; echo "== sintaxe dos scripts do runtime ok"
echo "== interface"; bash $T/test_ui_rhos.sh 2>&1 | tail -2
for t in test_ui_loja.sh test_ui_steam.sh; do out=$(bash $T/$t 2>&1); rc=$?; echo "== $t (rc=$rc)"; echo "$out" | grep -E 'FALHOU|falhas'; [ $rc -eq 0 ] || FAILS=$((FAILS+1)); done
# package
MK=~/sgo-uboot-booti-build-01/tools/mkimage
$MK -A arm -O linux -T script -C none -n "RhOS boot" -d $S/boot/boot.cmd $R/dados/sd/switchroot/rhos/boot.scr > /dev/null
cp $B/initramfs $R/dados/sd/switchroot/rhos/initramfs
cmp -s ~/sgo-rootfs/linux.sqfs $R/dados/sd/rhos/runtimes/linux.sqfs || { cp ~/sgo-rootfs/linux.sqfs $R/dados/sd/rhos/runtimes/linux.sqfs && echo "runtime novo copiado (com strace): $(du -h $R/dados/sd/rhos/runtimes/linux.sqfs | cut -f1)"; }
cp ~/sgo-steam/out/DepotDownloader $R/dados/sd/rhos/runtimes/linux.d/opt/sgo-steam/DepotDownloader; chmod 755 $R/dados/sd/rhos/runtimes/linux.d/opt/sgo-steam/DepotDownloader
cmp -s ~/sgo-rootfs/linux.sqfs $R/dados/sd/rhos/runtimes/linux.sqfs && echo "runtime do pacote = runtime gerado ($(sha256sum < ~/sgo-rootfs/linux.sqfs | cut -c1-16))" || { echo "FALHOU: runtime do pacote difere"; FAILS=$((FAILS+1)); }
cd $R/dados
( cd sd && find . -type f | sort | while read -r f; do sha256sum "$f"; done ) | sed 's#  \./#  ./sd/#' > SHA256SUMS.new && mv SHA256SUMS.new SHA256SUMS.txt
sha256sum --quiet -c SHA256SUMS.txt && echo "SHA-256 do pacote: $(grep -c . SHA256SUMS.txt) arquivos conferem" || FAILS=$((FAILS+1))
grep -E 'initramfs|boot.scr|linux.sqfs' SHA256SUMS.txt
echo "== RESULTADO: $FAILS falhas"; exit $FAILS
