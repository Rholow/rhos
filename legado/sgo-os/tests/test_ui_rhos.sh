#!/bin/bash
# RhOS 2.0 interface under qemu-user on a virtual 720x1280 panel: every page, focus moves, modals, quick panel,
# Wi-Fi keyboard, Bluetooth list, volume indicator, Steam QR and library.
# Test-only data: Android app list, a Steam QR captured from a real Steam session, a sample library, Wi-Fi scan, BT devices.
set -u
B=~/sgo-os-build; T=$B/uitest_rhos
rm -rf $T; mkdir -p $T/root/android $T/shots $T/steam $T/steam_qr
echo 3918273645012345678 > $T/root/android/gsf_id
mkdir -p $T/root/home/linux/.rhos-update $T/root/home/linux/.rhos-net $T/root/home/linux/.rhos-bt
printf 'proton-arm\tGE-Proton11-12\tGE-Proton11-12\tatual\nproton-x86\tGE-Proton11-12\tGE-Proton11-13\tdisponivel\nwine\twine-11.22-staging\twine-11.22-staging\tatual\n' > $T/root/home/linux/.rhos-update/available.tsv
echo "ok 1794962114" > $T/root/home/linux/.rhos-update/state
printf 'conectado\tCasa 5G\t192.168.0.42\t-52\n' > $T/root/home/linux/.rhos-net/status
printf -- '-52\t1\tCasa 5G\n-61\t1\tVizinho_2G\n-70\t0\tCafe Livre\n-82\t1\tNET_VIRTUA_77\n' > $T/root/home/linux/.rhos-net/scan.tsv
printf 'Casa 5G\n' > $T/root/home/linux/.rhos-net/saved.tsv
printf 'ligado\tJoy-Con (L)\n' > $T/root/home/linux/.rhos-bt/status
printf 'AA:BB:CC:00:11:22\tJoy-Con (L)\t1\t1\tcontrole\nAA:BB:CC:00:11:23\tJoy-Con (R)\t1\t0\tcontrole\n10:20:30:40:50:60\tFone Bluetooth\t1\t0\tfone\n' > $T/root/home/linux/.rhos-bt/devices.tsv
printf 'com.supercell.brawlstars\tBrawl Stars\ncom.mojang.minecraftpe\tMinecraft\norg.ppsspp.ppsspp\tPPSSPP\n' > $T/root/android/apps.tsv
cp ~/sgo-steam/qr_sample.txt $T/steam_qr/qr.txt 2>/dev/null
echo "contaexemplo" > $T/steam/account
printf '220\tHalf-Life 2\twindows,linux\thl2.exe\thl2.sh\n400\tPortal\twindows,linux\tportal.exe\tportal.sh\n413150\tStardew Valley\twindows,linux\tStardew Valley.exe\tStardewValley\n105600\tTerraria\twindows,linux\tTerraria.exe\tTerraria\n620\tPortal 2\twindows,linux\tportal2.exe\tportal2.sh\n1145360\tHades\twindows\tHades.exe\t\n504230\tCeleste\twindows,linux\tCeleste.exe\tCeleste\n' > $T/steam/library.tsv
mkdir -p $T/steam/installed $T/steam/progress; touch $T/steam/installed/413150; echo 42 > $T/steam/progress/105600
python3 /mnt/c/SGO_Work/sgo-os/runtime/linux/usr/lib/sgo/steam-covers $T/steam > /dev/null 2>&1   # real artwork (Steam CDN)
for p in $B/pkg/*.sgo; do SGO_ROOT=$T/root qemu-aarch64 $B/bin/sgo-pkg install $p > /dev/null; done
mkdir -p $T/rt && ln -s /home/usuario/sgo-rootfs/noble $T/rt/linux
mkdir -p $T/root/state; printf 'org.sgo.jogo.orbe\norg.sgo.linux.glxgears\n' > $T/root/state/recent
cat > $T/script <<'EOF'
wait 3
shot r01_inicio
key right
wait 2
shot r02_inicio_prateleira
key up
key up
wait 2
shot r03_inicio_atalhos
key a
wait 2
shot r04_biblioteca
key r
wait 2
shot r05_android
key a
wait 2
shot r06_liberar_play_store
key b
key r
wait 2
shot r07_steam
key right
key right
wait 2
shot r08_steam_foco
key a
wait 2
shot r09_steam_jogo
key b
key r
wait 2
shot r10_sistema
key r
wait 2
shot r11_config_wifi_lista
key right
key down
key down
key down
wait 2
shot r12_config_wifi_rede
key a
wait 2
key a
key right
key a
wait 2
shot r13_teclado
key b
key left
key down
wait 2
key right
key down
wait 2
shot r14_config_bluetooth
key left
key down
key right
wait 2
shot r15_config_som
key b
key down
key down
key down
key down
wait 2
shot r16_config_sobre
key y
wait 3
shot r17_painel_rapido
key down
key right
wait 2
shot r18_painel_volume
key b
key volup
wait 2
shot r19_osd_volume
key r
wait 2
shot r20_energia
key b
wait 2
shot r21_volta_inicio
quit
EOF
export SGO_ROOT=$T/root SGO_FB_GEOM=720x1280 SGO_INPUT_SCRIPT=$T/script SGO_SHOT_DIR=$T/shots SGO_PKG_DIR=$B/pkg SGO_FAKE_ANDROID=1 SGO_FAKE_STEAM=1 SGO_STEAM_DIR=$T/steam SGO_NO_ANIM=1 SGO_RT_DIR=$T/rt SGO_NO_SOUND=1
S0=$(date +%s%N)
qemu-aarch64 $B/bin/sgo-ui; echo "rhos-ui saiu com $?"
echo "tempo total: $(( ($(date +%s%N) - S0) / 1000000 )) ms"
python3 - $T/shots <<'EOF'
import sys, os
from PIL import Image
d = sys.argv[1]
for n in sorted(os.listdir(d)):
    if n.endswith(".ppm"): Image.open(f"{d}/{n}").save(f"{d}/{n[:-4]}.png"); os.remove(f"{d}/{n}")
print(len([n for n in os.listdir(d) if n.endswith('.png')]), "capturas")
EOF
# QR screen: login state without account
rm -f $T/steam/account; cp $T/steam_qr/qr.txt $T/steam/qr.txt 2>/dev/null
printf 'wait 3\nkey r\nkey r\nkey r\nkey a\nwait 3\nshot r22_steam_login\nquit\n' > $T/script2
printf '#!/bin/sh\nsleep 20\n' > $T/fake_rt; chmod +x $T/fake_rt     # login job that stays running: the QR is shown
SGO_RT_LAUNCHER=$T/fake_rt SGO_INPUT_SCRIPT=$T/script2 qemu-aarch64 $B/bin/sgo-ui > /dev/null
python3 -c "from PIL import Image; Image.open('$T/shots/r22_steam_login.ppm').save('$T/shots/r22_steam_login.png')" 2>/dev/null; rm -f $T/shots/*.ppm
mkdir -p /mnt/c/SGO_Work/shots/rhos && rm -f /mnt/c/SGO_Work/shots/rhos/*.png && cp $T/shots/*.png /mnt/c/SGO_Work/shots/rhos/
ls /mnt/c/SGO_Work/shots/rhos | wc -l
