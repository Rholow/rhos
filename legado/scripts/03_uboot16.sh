#!/bin/bash
cd ~/sgo-audit
echo "== hashes dos ZIPs de fontes =="
grep -E "fontes_completas|BootScript_16|UBoot_15.zip|Handoff" SHA256SUMS.pkgs
S=x/SGO_UBoot_16_fontes_completas
echo "== topo fontes 16 =="
find $S -maxdepth 2 | head -40
SRC=$(find $S -maxdepth 3 -name Makefile -path '*fontes*' | head -1 | xargs dirname)
echo "SRC=$SRC"
cd "$SRC" || exit 1
echo "== CONFIG relevantes =="
C=$(find ~/sgo-audit/$S -name uboot.config | head -1); echo "$C"
grep -E "^CONFIG_(DEFAULT_DEVICE_TREE|SYS_BOARD|SYS_CONFIG_NAME|BOOTDELAY|BOOTCOMMAND|USE_BOOTCOMMAND|CMD_BOOTI|CMD_SOURCE|DM_VIDEO|VIDEO|SYS_CONSOLE|CONSOLE_MUX|SYS_STDIO|CMD_FAT|FS_EXFAT|CMD_EXFAT|FS_FAT|CMD_FS_GENERIC|HUSH|AUTOBOOT|PREBOOT|USE_PREBOOT|SILENT|CFB|LCD|SIMPLEFB|SYS_TEXT_BASE|ENV_IS|OF_BOARD_SETUP|OF_SYSTEM_SETUP|ARCH_FIXUP|CMD_MISC|CMD_BDI|CMD_FDT)" "$C"
echo "== configs de board =="
ls include/configs | grep -iE "nx|switch|nintendo|icosa|p2371|tegra210"
echo "== grep sku/t210b01/ram_oc/bootcmd =="
grep -rnE "t210b01|\"sku\"|ram_oc|distro_bootpart|boot_prefixes|boot_scripts|\"prefix\"|stdout=|stderr=|stdin=" include/configs/ board/nvidia board/nintendo arch/arm/mach-tegra include/config_distro_bootcmd.h 2>/dev/null | head -80
