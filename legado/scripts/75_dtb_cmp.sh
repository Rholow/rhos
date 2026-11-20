#!/bin/bash
# Compara a DTB do RhOS com a DTB oficial do LineageOS (fric = OLED)
cd ~/sgo-lineage/dtb
for f in dt*.dtb; do echo "$f: $(dtc -I dtb -O dts -q $f 2>/dev/null | grep -m1 'compatible = ')"; done
L=lineage_fric.dts; S=sgo_oled.dts
grep -n -A14 "brcmfmac_pcie_wlan {" $L | head -40
grep -n "bluedroid_pm\|bcmdhd_wlan {\|brcmfmac\|nvidia,wifi-mac\|bluetooth-mac" $L | head
# nós de primeiro nível presentes só em um dos dois
nodes(){ awk '/^\t[a-zA-Z0-9_@,.-]+ \{/{gsub(/[\t{ ]/,"");print}' $1 | sort -u; }
echo "== só no Lineage:"; comm -23 <(nodes $L) <(nodes $S)
echo "== só no RhOS:"; comm -13 <(nodes $L) <(nodes $S)
for f in dt*.dtb; do dtc -I dtb -O dts -q $f 2>/dev/null | cmp -s - $L && echo "$f == lineage_fric.dts"; done
