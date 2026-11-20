#!/bin/bash
# RhOS 2.5 Loja tab under qemu-user on the virtual 720x1280 panel: your apps (icons, names saved at download,
# a download waiting to install), search typed on the on-screen keyboard, results with icons/rating/price,
# app details, Instalar -> download progress -> silent install (sgo-android --install) -> "instalado" -> Abrir,
# and the first-time state (Entrar com Google). play-cli and sgo-android are played by a fake runtime launcher.
set -u
B=~/sgo-os-build; T=$B/uitest_loja
rm -rf $T; mkdir -p $T/root/android $T/shots $T/storesrc
P=$T/root/home/linux/.rhos-play; mkdir -p $P/icons $P/meta $P/pending $P/apk
printf 'ok\tusuario@gmail.com\n' > $P/state
printf 'org.ppsspp.ppsspp\ncom.mojang.minecraftpe\ncom.supercell.brawlstars\n' > $T/root/android/apps.tsv
printf 'org.ppsspp.ppsspp\tPPSSPP - emulador de PSP\tHenrik Rydgård\n' > $P/meta/org.ppsspp.ppsspp.tsv
printf 'com.mojang.minecraftpe\tMinecraft\tMojang\n' > $P/meta/com.mojang.minecraftpe.tsv
printf 'org.mozilla.firefox\tFirefox\tMozilla\n' > $P/meta/org.mozilla.firefox.tsv; touch $P/pending/org.mozilla.firefox
# search answer the fake backend will "receive from Google"
printf 'com.exemplo.corrida\tCorrida Turbo\tEstúdio Exemplo\thttp://x\t31\tGrátis\t3.1\t48230400\t4.6\t10.000.000+\n' > $T/search.tsv
printf 'com.exemplo.puzzle\tPuzzle das Cores\tCores Ltda\thttp://x\t7\tGrátis\t1.7\t20971520\t4.2\t1.000.000+\n' >> $T/search.tsv
printf 'com.exemplo.rpg\tLenda de Aurora\tReino Games\thttp://x\t12\tR$ 14,99\t2.0\t734003200\t4.8\t100.000+\n' >> $T/search.tsv
printf 'com.exemplo.xadrez\tXadrez Mestre\tTabuleiro\thttp://x\t3\tGrátis\t5.2\t9437184\t\t\n' >> $T/search.tsv
python3 - $P/icons <<'EOF'
import sys
from PIL import Image, ImageDraw
d = sys.argv[1]
for pkg, c1, c2 in [("org.ppsspp.ppsspp", (30, 90, 200), (240, 240, 255)), ("com.mojang.minecraftpe", (60, 140, 50), (120, 80, 40)),
                    ("org.mozilla.firefox", (250, 120, 20), (120, 30, 160)), ("com.exemplo.corrida", (220, 30, 40), (255, 210, 0)),
                    ("com.exemplo.puzzle", (40, 180, 170), (250, 90, 160)), ("com.exemplo.rpg", (70, 40, 120), (230, 190, 80))]:
    im = Image.new("RGBA", (256, 256), c1); g = ImageDraw.Draw(im)
    g.ellipse((56, 56, 200, 200), fill=c2); g.rectangle((110, 20, 146, 236), fill=c1)
    open(f"{d}/{pkg}.bgra", "wb").write(im.tobytes("raw", "BGRA"))
EOF
cat > $T/fake_rt <<EOF
#!/bin/sh
# fake runtime launcher: "sgo-rt linux /bin/sh -c '<play-cli ...>'" for jobs, "--install" / <pkg> for sgo-android
P=$P; T=$T
echo "\$*" >> \$T/calls
case "\$*" in
  *"play-cli search"*) sleep 1; cp \$T/search.tsv \$P/search.tsv; exit 0;;
  *"play-cli download com.exemplo.corrida"*)
     mkdir -p \$P/progress; echo 37 > \$P/progress/com.exemplo.corrida; sleep 6
     printf 'com.exemplo.corrida\tCorrida Turbo\tEstúdio Exemplo\n' > \$P/meta/com.exemplo.corrida.tsv
     echo 100 > \$P/progress/com.exemplo.corrida; touch \$P/pending/com.exemplo.corrida; exit 0;;
  *"play-cli status"*) printf 'sem-conta\tnenhuma conta Google\n' > \$P/state; exit 1;;
  "--install")
     sleep 1; mkdir -p \$P/result
     for f in \$P/pending/*; do [ -e "\$f" ] || continue; n=\$(basename \$f); rm -f \$f; echo \$n >> $T/root/android/apps.tsv; echo instalado > \$P/result/\$n; done
     exit 0;;
esac
exit 0
EOF
chmod +x $T/fake_rt
cat > $T/script <<'EOF'
wait 3
key r
key r
wait 2
shot l01_loja_seus_apps
key x
wait 2
key down
key right
key right
key right
key right
key right
key right
key a
key up
key right
key right
key a
key down
key left
key left
key left
key left
key a
key up
key right
key right
key right
key right
key a
wait 2
shot l02_teclado_busca
key start
wait 3
shot l03_buscando
sleep 3
wait 5
shot l04_resultados
key right
key a
wait 3
shot l05_detalhes
key a
sleep 2
wait 5
shot l06_baixando
sleep 8
wait 10
shot l07_instalado
key b
wait 3
shot l08_seus_apps_com_novo
key right
key right
key right
key a
wait 2
shot l09_detalhes_baixado
key b
key r
key l
wait 2
quit
EOF
export SGO_ROOT=$T/root SGO_FB_GEOM=720x1280 SGO_INPUT_SCRIPT=$T/script SGO_SHOT_DIR=$T/shots SGO_FAKE_ANDROID=1 SGO_NO_ANIM=1 SGO_NO_SOUND=1 SGO_RT_LAUNCHER=$T/fake_rt SGO_STORE_SRC=$T/storesrc SGO_FAKE_STEAM=1 SGO_STEAM_DIR=$T/steam
qemu-aarch64 $B/bin/sgo-ui; echo "rhos-ui saiu com $?"
# first time: no account yet -> "Entrar com Google" + status check
rm -f $P/state; rm -rf $P/pending/*
printf 'wait 3\nkey r\nkey r\nwait 4\nshot l10_primeira_vez\nquit\n' > $T/script2
SGO_INPUT_SCRIPT=$T/script2 qemu-aarch64 $B/bin/sgo-ui > /dev/null
python3 - $T/shots <<'EOF'
import sys, os
from PIL import Image
d = sys.argv[1]
for n in sorted(os.listdir(d)):
    if n.endswith(".ppm"): Image.open(f"{d}/{n}").save(f"{d}/{n[:-4]}.png"); os.remove(f"{d}/{n}")
print(len([n for n in os.listdir(d) if n.endswith('.png')]), "capturas")
EOF
pass=0; fail=0; ok() { echo "ok: $1"; pass=$((pass+1)); }; no() { echo "FALHOU: $1"; fail=$((fail+1)); }
grep -q "play-cli search 'jogo'" $T/calls && ok "busca digitada no teclado da tela chega ao play-cli (entre aspas)" || no "busca: $(grep search $T/calls)"
grep -q "play-cli download com.exemplo.corrida" $T/calls && ok "Instalar baixa o app escolhido" || no "download não chamado"
grep -qx -- "--install" $T/calls && ok "instalação silenciosa (sgo-android --install) logo depois do download" || no "--install não chamado"
grep -q "com.exemplo.corrida" $T/root/android/apps.tsv && ok "app instalado aparece na lista" || no "apps.tsv"
grep -q "play-cli status" $T/calls && ok "primeira vez: verifica a conta ao abrir a Loja" || no "status não chamado"
[ $(ls $T/shots/*.png | wc -l) -ge 10 ] && ok "10 telas capturadas" || no "capturas: $(ls $T/shots | wc -l)"
mkdir -p /mnt/c/SGO_Work/shots/loja && rm -f /mnt/c/SGO_Work/shots/loja/*.png && cp $T/shots/*.png /mnt/c/SGO_Work/shots/loja/
echo "test_ui_loja: $pass ok, $fail falhas"; [ $fail -eq 0 ]
