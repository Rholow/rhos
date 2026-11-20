#!/bin/bash
# O xxd do Ubuntu 24.04 imprime a declaracao junto com os bytes: gera o cabecalho do nvhost do jeito esperado
K=~/sgo-kernel-build-01; O=$K/build-lineage
J=$K/nvidia-nx/drivers/video/tegra/host/nvhost_events.json
H=$O/drivers/video/tegra/host/nvhost_events_json.h
python3 - "$J" "$H" <<'EOF'
import sys
data = open(sys.argv[1], "rb").read()
rows = [", ".join("0x%02x" % b for b in data[i:i + 12]) for i in range(0, len(data), 12)]
open(sys.argv[2], "w").write("unsigned char nvhost_events_json[] = {\n  " + ",\n  ".join(rows) + "\n};\nunsigned int nvhost_events_json_len = %d;\n" % len(data))
EOF
head -2 $H; tail -2 $H
touch -d '+1 hour' $H
bash /mnt/c/SGO_Work/scripts/85_kernel_lineage_build.sh
