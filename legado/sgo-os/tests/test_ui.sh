#!/bin/bash
# Runs the real aarch64 sgo-ui under qemu-user with a scripted controller on a virtual
# 720x1280 portrait panel (same geometry as the Switch), captures screens and checks results.
set -u
S=/mnt/c/SGO_Work/sgo-os; B=~/sgo-os-build; T=$B/uitest
rm -rf $T; mkdir -p $T/root $T/shots
cat > $T/script <<'EOF'
wait 2
shot 01_inicio
key down
shot 02_biblioteca
key right
key a
shot 03_pacote
key a
wait 1
shot 04_instalado
key right
key a
key a
wait 1
shot 05_dois_instalados
key left
key a
shot 06_detalhe
key a
wait 1
shot 07_apos_app
key b
key up
shot 08_inicio_recentes
key down
key down
shot 09_runtimes
key down
shot 10_sistema
key down
key right
key down
shot 11_config
key b
key down
key right
key right
key a
shot 12_energia
key b
touch 100 180
wait 1
touch 380 250
shot 13_toque_abre_detalhe
key right
key a
shot 14_confirma_remover
key left
key a
wait 1
shot 15_removido
quit
EOF
cat > $T/script.app <<'EOF'
wait 3
key a
hold left 6
wait 2
touch 900 500
wait 2
shot app_em_execucao
quit
EOF
export SGO_ROOT=$T/root SGO_FB_GEOM=720x1280 SGO_INPUT_SCRIPT=$T/script SGO_SHOT_DIR=$T/shots SGO_PKG_DIR=$B/pkg SGO_SHOT_PHYS=1
qemu-aarch64 $B/bin/sgo-ui; RC=$?
echo "sgo-ui saiu com $RC"
python3 - $T/shots <<'EOF'
import sys, os
from PIL import Image
d = sys.argv[1]
for n in sorted(os.listdir(d)):
    if n.endswith(".ppm"):
        im = Image.open(f"{d}/{n}"); im.save(f"{d}/{n[:-4]}.png"); os.remove(f"{d}/{n}")
# rotation check: physical portrait frame rotated back must equal the logical frame
a = Image.open(f"{d}/01_inicio.png"); p = Image.open(f"{d}/01_inicio.phys.png")
print("fisico", p.size, "logico", a.size, "rotacao_ok", list(p.rotate(-90, expand=True).getdata()) == list(a.getdata()))
EOF
ls $T/shots | tr '\n' ' '; echo
echo "apps instalados ao final:"; SGO_ROOT=$T/root qemu-aarch64 $B/bin/sgo-pkg list
echo "recentes:"; cat $T/root/state/recent 2>/dev/null
mkdir -p /mnt/c/SGO_Work/shots && cp $T/shots/*.png /mnt/c/SGO_Work/shots/ && rm -f /mnt/c/SGO_Work/shots/*.phys.png && cp $T/shots/01_inicio.phys.png /mnt/c/SGO_Work/shots/
