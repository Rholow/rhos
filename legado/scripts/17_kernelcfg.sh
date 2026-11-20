#!/bin/bash
cd ~/sgo-kernel-build-01
python3 - <<'EOF'
import json
r=json.load(open('result.json'))
for c in r['commands']: print(c.get('returncode'), ' '.join(c['argv']))
print({k:v for k,v in r.items() if k not in ('sources','commands')})
EOF
echo "== driver joycon =="
grep -rn "JOYSTICK_JOYCON_SERDEV\|JOYCON_SERDEV_FF" kernel/drivers/input/joystick/Kconfig kernel/drivers/input/joystick/Makefile nvidia-nx/drivers/input/joystick/Kconfig nvidia-nx/drivers/input/joystick/Makefile 2>/dev/null
grep -rn -A8 "config JOYSTICK_JOYCON_SERDEV" kernel nvidia-nx --include=Kconfig* 2>/dev/null | head -20
echo "== dtb joycon nodes =="
dtc -I dtb -O dts ~/SGO_Candidato_PC_01/oled.dtb 2>/dev/null | grep -n -B3 -A8 'nintendo,joycon-serdev' | grep -E "joycon|status|compatible|charger|detect" | head -20
echo "== bc/ferramentas =="; ls ~/sgo-build-tools; which bc flex bison; ls build/.config && grep -c . build/.config
echo "== touch: resolucao declarada pelo driver =="
grep -rn "ABS_MT_POSITION_X\|ABS_MT_POSITION_Y\|X_AXIS_MAX\|Y_AXIS_MAX" nvidia-nx/drivers/input/touchscreen/ftm4*/ kernel/drivers/input/touchscreen/ftm4* 2>/dev/null | head -12
