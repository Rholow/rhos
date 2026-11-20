#!/bin/bash
# Screenshot of the controller test app with ZL held (layout check of the new buttons).
B=~/sgo-os-build; T=/tmp/rhos-ctl; rm -rf $T; mkdir -p $T
printf 'wait 2\nkey minus\nkey zr\nhold zl 60\nwait 1\nshot controles\nquit\n' > $T/script
SGO_FB_GEOM=720x1280 SGO_INPUT_SCRIPT=$T/script SGO_SHOT_DIR=$T SGO_ROTATE=3 qemu-aarch64 $B/bin/controles
python3 -c "from PIL import Image; Image.open('$T/controles.ppm').save('/mnt/c/SGO_Work/shots/controles_2.0.1.png')" && echo ok
