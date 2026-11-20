#!/bin/bash
# (root) Reconstroi linux.sqfs em gzip e confere a compressao
set -e
T0=$(date +%s)
bash /mnt/c/SGO_Work/sgo-os/tools/mkruntime.sh
unsquashfs -s /home/usuario/sgo-rootfs/linux.sqfs | grep -i "compression\|Block size"
echo "tempo: $(( $(date +%s) - T0 )) s"
