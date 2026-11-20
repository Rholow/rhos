#!/bin/bash
D=/tmp/oled.dts
node() { awk -v n="$1" '$0 ~ "^\t"n" \\{" {p=1} p {print} p && /^\t\};/ {exit}' $D; }
echo "== eMMC (sdhci@700b0600) =="; node "sdhci@700b0600" | grep -E "status|bus-width" | head -3
echo "== SD (sdhci@700b0000) =="; node "sdhci@700b0000" | grep -E "status|bus-width|uhs-mask|ddr200" | head -5
echo "== clocks no dtb =="; grep -nE "max-frequency = |gpu-max-freq-khz|gpu-max-volt" $D | head
echo "== caminhos usados nos fixups =="
for p in "xusb@70090000" "xudc@700d0000" "xusb_padctl@7009f000" "host1x" "cpufreq" "dvfs" "chosen" "serial@70006040" "serial@70006200" "rtc"; do printf '%-24s %s\n' "$p" "$(grep -cE "^\t$p \{" $D)"; done
grep -nE "usb2-0 \{|usb3-0 \{|fbmem-size|usb3-no-mapping-war|usb3-port-fake" $D | head
echo "== gpio-keys (volume/power) =="; grep -nE "gpio-keys|linux,code|label = \"(Power|Volume|power|volume)" $D | head -12
echo "== U-Boot fdt get value formato =="
U=~/sgo-audit/x/SGO_UBoot_16_fontes_completas/SGO_UBoot_16_fontes
grep -nE "CONFIG_CMD_(GPIO|INI|SETEXPR|PART|MMC|ECHO|ITEST|DTIMG|BOOTM)=|CONFIG_SYS_BOOTM_LEN|CONFIG_SYS_CBSIZE|CONFIG_SYS_MAXARGS" ~/sgo-audit/x/SGO_UBoot_16_fontes_completas/SGO_UBoot_16_build/evidence/uboot.config
grep -n "booti_setup\|image_size\|text_offset" $U/arch/arm/lib/image.c | head -12
strings ~/SGO_Candidato_PC_01/Image | grep -m3 -iE "ftm4|joycon-serdev"
python3 - <<'EOF'
import struct
d=open('/home/usuario/SGO_Candidato_PC_01/Image','rb').read(64)
to,sz,fl=struct.unpack_from('<QQQ',d,8)
print("Image text_offset=0x%x image_size=0x%x (%.1f MiB) flags=0x%x magic=%r"%(to,sz,sz/2**20,fl,d[56:60]))
EOF
