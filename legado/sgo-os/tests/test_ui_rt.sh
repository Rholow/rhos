#!/bin/bash
# Runtime apps in the Library: the real sgo-ui (qemu-user) lists apps from a runtime tree and launches them
# through the runtime launcher with the right arguments (a recording stub stands in for sgo-rt).
set -u
S=/mnt/c/SGO_Work/sgo-os; B=~/sgo-os-build; T=$B/uitest_rt
rm -rf $T; mkdir -p $T/root $T/shots $T/rt/linux/usr/share/sgo/apps
cp $S/runtime/linux/usr/share/sgo/apps/*.app $T/rt/linux/usr/share/sgo/apps/
sed -i 's/\r$//' $T/rt/linux/usr/share/sgo/apps/*.app
printf '#!/bin/sh\nprintf "%%s|" "$@" > %s/launched\necho >> %s/launched\nexit 0\n' $T $T > $T/stub; chmod +x $T/stub
cat > $T/script <<'EOF'
wait 2
key down
shot rt_01_biblioteca
key right
key a
shot rt_02_detalhe
key a
wait 2
shot rt_03_apos
quit
EOF
export SGO_ROOT=$T/root SGO_FB_GEOM=720x1280 SGO_INPUT_SCRIPT=$T/script SGO_SHOT_DIR=$T/shots SGO_RT_DIR=$T/rt SGO_RT_LAUNCHER=$T/stub
qemu-aarch64 $B/bin/sgo-ui; echo "sgo-ui saiu com $?"
python3 - $T/shots <<'EOF'
import sys, os
from PIL import Image
d = sys.argv[1]
for n in sorted(os.listdir(d)):
    if n.endswith(".ppm"): Image.open(f"{d}/{n}").save(f"{d}/{n[:-4]}.png"); os.remove(f"{d}/{n}")
EOF
echo "lançado: $(cat $T/launched 2>/dev/null)"
P=0; F=0
grep -q '^linux|/bin/sh|-c|/usr/lib/sgo/x11-app' $T/launched 2>/dev/null && P=$((P+1)) || { F=$((F+1)); echo "FALHOU: lançamento pelo runtime"; }
[ -f $T/shots/rt_01_biblioteca.png ] && P=$((P+1)) || { F=$((F+1)); echo "FALHOU: captura"; }
mkdir -p /mnt/c/SGO_Work/shots && cp $T/shots/*.png /mnt/c/SGO_Work/shots/
echo "TESTES UI-RUNTIME: $P ok, $F falhas"
