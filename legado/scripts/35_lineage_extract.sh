#!/bin/bash
# Extracts the LineageOS 22.2 nx_tab block-based OTA into partition images (own extractor + Ubuntu's brotli).
set -euo pipefail
A=/mnt/c/SGO_Work/android/lineage; W=~/sgo-lineage; mkdir -p $W/img
command -v brotli >/dev/null || { echo "falta brotli"; exit 1; }
python3 -I /mnt/c/SGO_Work/sgo-os/tools/sdat_extract.py $A/lineage-22.2-20261115-nightly-nx_tab-signed.zip $W/img
ls -l $W/img
for p in $W/img/*.img; do echo "$(basename $p): $(file -b $p | cut -c1-90)"; /sbin/e2fsck -fn $p > /dev/null 2>&1 && echo "  ext4 íntegro" || echo "  (não é ext4 ou fsck falhou)"; done
echo "== nvgpu no kernel do LineageOS:"; grep -E 'GK20A|NVGPU' $W/lineage.config | head
echo LINEAGE_EXTRACT_DONE
