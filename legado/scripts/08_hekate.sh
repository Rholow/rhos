#!/bin/bash
set -e
W=~/sgo-audit
mkdir -p $W/hekate
cd $W/hekate
[ -d src ] || { mkdir src; unzip -q -o /mnt/c/SGO_Work/ref/hekate_v6.5.5_fontes_oficiais.zip -d src; }
L=$(find src -name l4t.c | head -1); echo "L=$L"
echo "== chaves do ini / env bl33 =="
grep -nE "boot_prefixes|ram_oc|bl33_env|BL33_ENV|0xA9FC0000|0xA9FBFFFC|33334c42|BL33_ENV_MAGIC|\"id\"|\"uart_port\"|\"sld_type\"|\"emmc\"|strcat|s_printf|path" "$L" | head -120
