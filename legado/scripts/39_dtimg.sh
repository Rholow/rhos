#!/bin/bash
# Extracts the device trees from LineageOS nx-plat.dtimg and compares the OLED (index 3, "fric") one with SGO's oled.dtb.
set -euo pipefail
W=~/sgo-lineage; mkdir -p $W/dtb; cd $W/dtb
python3 -I - /mnt/c/SGO_Work/android/lineage/nx-plat.dtimg <<'EOF'
import struct,sys
d=open(sys.argv[1],'rb').read()
magic,total,hsz,esz,cnt,eoff,page,ver=struct.unpack_from('>8I',d,0)
print(hex(magic),'entries',cnt,'ver',ver)
for i in range(cnt):
    sz,off,id_,rev=struct.unpack_from('>4I',d,eoff+i*esz)
    open(f'dt{i}.dtb','wb').write(d[off:off+sz]); print(i,'size',sz,'id',hex(id_),'rev',hex(rev))
EOF
for f in dt*.dtb; do echo "$f: $(fdtget -t s $f / model 2>/dev/null) | $(fdtget -t s $f / nvidia,fdt-id-text 2>/dev/null || true)"; done
sha256sum dt3.dtb ~/SGO_Candidato_PC_01/oled.dtb
dtc -I dtb -O dts -o lineage_fric.dts dt3.dtb 2>/dev/null; dtc -I dtb -O dts -o sgo_oled.dts ~/SGO_Candidato_PC_01/oled.dtb 2>/dev/null
diff sgo_oled.dts lineage_fric.dts | head -60; diff sgo_oled.dts lineage_fric.dts | wc -l
fdtget dt3.dtb /cpufreq/cpu-scaling-data max-frequency; fdtget dt3.dtb /dvfs nvidia,gpu-max-freq-khz
fdtget -t s dt3.dtb /sdhci@700b0600 status
