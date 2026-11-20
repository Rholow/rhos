#!/bin/bash
cd ~
K=sgo-kernel-build-01
echo "== exfat no kernel =="; grep -iE "EXFAT|NTFS|FUSE_FS|F2FS" $K/build/.config; ls $K/kernel 2>/dev/null | head -3
KS=$(readlink -f $K/build/source); echo "KS=$KS"; ls $KS/fs | grep -iE "exfat|sdfat" ; grep -rn "config EXFAT_FS\|config SDFAT_FS" $KS/fs/*/Kconfig 2>/dev/null | head
echo "== joycon / serdev =="; grep -E "SERIAL_DEV_BUS|JOYCON|HID_NINTENDO|NINTENDO" $K/build/.config
echo "== =m relevantes =="; grep -E "=m$" $K/build/.config | head -60
echo "== result.json =="; cat $K/result.json | head -60
echo "== python/PIL/fontes =="; python3 -c "import PIL;print('PIL',PIL.__version__)" 2>&1; fc-list 2>/dev/null | head -5; ls /usr/share/fonts/truetype 2>/dev/null; pip3 --version 2>&1 | head -1
echo "== dtb: bootargs/chosen e fb =="
dtc -I dtb -O dts SGO_Candidato_PC_01/oled.dtb 2>/dev/null | grep -nE "bootargs|stdout-path|model =|compatible = \"nintendo|nvidia,fb-|rotation|fb-flags|linux,initrd" | head -20
echo "== DevBase init.c =="; cat SGO_DevBase_0.7.0/system/init.c | head -60
