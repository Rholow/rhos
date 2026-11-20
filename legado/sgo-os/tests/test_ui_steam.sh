#!/bin/bash
# RhOS 2.6 Steam tab under qemu-user (720x1280 panel): search typed on the on-screen keyboard, game page with store
# details, paused / stopped downloads keep their bar (with the reason), Retomar -> downloading, Pausar -> paused,
# loading screen when a game opens and the reason when it closes. steam-cli is played by a fake runtime launcher.
set -u
B=~/sgo-os-build; T=$B/uitest_steam
rm -rf $T; mkdir -p $T/root $T/shots $T/steam/installed $T/steam/progress $T/steam/status $T/steam/details $T/steam/runner
St=$T/steam
echo "contaexemplo" > $St/account
printf '220\tHalf-Life 2\twindows,linux\thl2.exe\thl2.sh\tValve\t2004\tfull\t97\n400\tPortal\twindows,linux\tportal.exe\tportal.sh\tValve\t2007\tfull\t98\n413150\tStardew Valley\twindows,linux\tStardew Valley.exe\t\tConcernedApe\t2016\tfull\t98\n105600\tTerraria\twindows,linux\tTerraria.exe\tTerraria\tRe-Logic\t2011\tfull\t97\n620\tPortal 2\twindows,linux\tportal2.exe\tportal2.sh\tValve\t2011\tfull\t98\n1145360\tHades\twindows\tHades.exe\t\tSupergiant Games\t2020\tfull\t98\n504230\tCeleste\twindows,linux\tCeleste.exe\tCeleste\tMaddy Makes Games\t2018\tfull\t97\n' > $St/library.tsv
touch $St/installed/413150; echo windows > $St/installed/413150
echo pausado > $St/status/105600; echo 42 > $St/progress/105600
echo "erro: sem espaço no cartão" > $St/status/1145360; echo 63 > $St/progress/1145360; echo windows > $St/status/1145360.os
printf 'Você herdou a antiga fazenda do seu avô em Stardew Valley. Armado com ferramentas de segunda mão e algumas moedas, você parte para começar uma nova vida. Será que você consegue aprender a viver da terra?\tRPG, Simulação, Indie\t26 fev. 2016\tConcernedApe\t89\t500\n' > $St/details/413150.tsv
cp -r $B/uitest_rhos/steam/covers $St/ 2>/dev/null || python3 /mnt/c/SGO_Work/sgo-os/runtime/linux/usr/lib/sgo/steam-covers $St > /dev/null 2>&1
cat > $T/fake_rt <<EOF
#!/bin/bash
St=$St
echo "\$*" >> $T/calls
case "\$*" in
  *"steam-cli install "*) id=\$(echo "\$*" | sed 's/.*install \([0-9]*\).*/\1/'); echo baixando > \$St/status/\$id; echo 71 > \$St/progress/\$id; sleep 30; exit 0;;
  *"steam-cli run 413150"*) sleep 1; printf '413150\t5\t12\tfalta a biblioteca d3dx9_43.dll do Windows\n' > \$St/last-result; exit 5;;
esac
exit 0
EOF
chmod +x $T/fake_rt
cat > $T/script <<'EOF'
wait 3
key r
key r
key r
wait 3
shot s01_steam_biblioteca
key x
wait 2
key right
key right
key right
key right
key right
key right
key right
key right
key right
key a
key left
key a
key left
key left
key left
key left
key left
key a
key start
wait 3
shot s02_busca_por
key b
wait 2
key right
key right
key a
wait 3
shot s03_pagina_do_jogo
key b
key right
key right
key right
key a
wait 3
shot s04_pagina_parado_motivo
key a
sleep 2
wait 5
shot s05_retomado_baixando
key a
wait 5
shot s06_pausado
key b
wait 2
shot s07_grade_pausados
key left
key left
key left
key a
wait 3
key a
sleep 2
wait 5
shot s08_motivo_jogo_fechou
quit
EOF
export SGO_ROOT=$T/root SGO_FB_GEOM=720x1280 SGO_INPUT_SCRIPT=$T/script SGO_SHOT_DIR=$T/shots SGO_NO_ANIM=1 SGO_NO_SOUND=1 SGO_RT_LAUNCHER=$T/fake_rt SGO_FAKE_STEAM=1 SGO_STEAM_DIR=$St SGO_SHOT_LOADING=1
qemu-aarch64 $B/bin/sgo-ui; echo "rhos-ui saiu com $?"
python3 - $T/shots <<'EOF'
import sys, os
from PIL import Image
d = sys.argv[1]
for n in sorted(os.listdir(d)):
    if n.endswith(".ppm"): Image.open(f"{d}/{n}").save(f"{d}/{n[:-4]}.png"); os.remove(f"{d}/{n}")
print(len([n for n in os.listdir(d) if n.endswith('.png')]), "capturas")
EOF
pass=0; fail=0; ok() { echo "ok: $1"; pass=$((pass+1)); }; no() { echo "FALHOU: $1"; fail=$((fail+1)); }
grep -q "steam-cli install 1145360 windows" $T/calls && ok "Retomar continua o download parado (mesmo sistema)" || no "retomar: $(grep install $T/calls)"
[ "$(cat $St/status/1145360)" = pausado ] && ok "Pausar grava 'pausado' e para o download" || no "pausar: $(cat $St/status/1145360)"
pgrep -f "uitest_steam/fake_rt" > /dev/null && no "job do download ficou vivo" || ok "o job do download foi encerrado"
grep -q "steam-cli run 413150" $T/calls && ok "Jogar abre o jogo" || no "jogar"
[ -f $T/shots/carregando.png ] && ok "tela de carregamento desenhada antes do jogo" || no "sem tela de carregamento"
[ $(ls $T/shots/*.png | wc -l) -ge 9 ] && ok "telas capturadas: $(ls $T/shots/*.png | wc -l)" || no "capturas: $(ls $T/shots | wc -l)"
# a download cut by a shutdown (status still "baixando") continues by itself once there is internet
echo baixando > $St/status/504230; echo 18 > $St/progress/504230; : > $T/calls
printf 'wait 3\nsleep 3\nwait 20\nquit\n' > $T/script3
SGO_FAKE_ONLINE=1 SGO_INPUT_SCRIPT=$T/script3 qemu-aarch64 $B/bin/sgo-ui > /dev/null 2>&1
grep -q "steam-cli install 504230 linux" $T/calls && ok "download interrompido pelo desligamento continua sozinho com internet" || no "retomada automática: $(cat $T/calls)"
pkill -f "uitest_steam/fake_rt" 2>/dev/null
mkdir -p /mnt/c/SGO_Work/shots/steam26 && rm -f /mnt/c/SGO_Work/shots/steam26/*.png && cp $T/shots/*.png /mnt/c/SGO_Work/shots/steam26/
echo "test_ui_steam: $pass ok, $fail falhas"; [ $fail -eq 0 ]
