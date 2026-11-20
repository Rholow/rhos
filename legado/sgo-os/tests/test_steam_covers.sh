#!/bin/bash
# steam-covers on the PC with a tiny library: real downloads from Steam's public CDN, 256x256 BGRA output.
T=$(mktemp -d); printf '220\tHalf-Life 2\twindows\n413150\tStardew Valley\twindows\n999999999\tNao existe\twindows\n' > $T/library.tsv
python3 /mnt/c/SGO_Work/sgo-os/runtime/linux/usr/lib/sgo/steam-covers $T
ok=0; for a in 220 413150; do s=$(stat -c %s $T/covers/$a.bgra 2>/dev/null); [ "$s" = 262144 ] && ok=$((ok+1)); done
[ -f $T/covers/999999999.none ] && ok=$((ok+1))
python3 -c "from PIL import Image; d=open('$T/covers/220.bgra','rb').read(); Image.frombytes('RGBA',(256,256),d,'raw','BGRA').save('/mnt/c/SGO_Work/shots/capa_220.png')" 2>/dev/null
echo "TESTE CAPAS: $ok de 3"
rm -rf $T
