#!/bin/bash
cd ~
echo "== painel ativo no dtb =="
dtc -I dtb -O dts SGO_Candidato_PC_01/oled.dtb 2>/dev/null > /tmp/oled.dts
awk '/panel-s-720p-7-0 \{/,/phandle/' /tmp/oled.dts | grep -E "panel-s|phandle|compatible|status" | head
awk '/panel-o-720p-6-2 \{/,/phandle/' /tmp/oled.dts | grep -E "panel-o|phandle|compatible|status" | head
grep -n "phandle = <0x81>" /tmp/oled.dts | head -3
echo "== U-Boot: fixups de FDT na placa =="
U=~/sgo-audit/x/SGO_UBoot_16_fontes_completas/SGO_UBoot_16_fontes
grep -nE "ft_system_setup|ft_board_setup|fdt_setprop|fdt_fixup|active-panel|display_id|fdt_path_offset|bootargs" $U/board/nintendo/switch/*.c $U/arch/arm/mach-tegra/board2.c $U/arch/arm/mach-tegra/*.c 2>/dev/null | head -50
echo "== device tree Android (LineageOS nx) =="
R=~/sgo-audit/ref; mkdir -p $R/nx; cd $R/nx
[ -d a ] || { mkdir a; unzip -q -o /mnt/c/SGO_Work/ref/LineageOS__android_device_nintendo_nx_117052842e0a_fontes.zip -d a; for t in a/*.tar.gz; do tar xzf $t -C a; done; }
find a -maxdepth 3 | head -30
grep -rnE "BOARD_KERNEL_CMDLINE|androidboot|fbcon|tegra_fbmem|booti|bootargs" a --include=*.mk --include=*.txt --include=*.cmd --include=*.sh --include=*.rc 2>/dev/null | head -40
find a -iname "*boot*" | head -20
