#!/bin/bash
B=~/sgo-audit/x/SGO_UBoot_16_fontes_completas
C=$B/SGO_UBoot_16_build/evidence/uboot.config
cd $B/SGO_UBoot_16_fontes || exit 1
echo "== commit =="; cat snapshot.commit
echo "== exfat no config =="; grep -i exfat "$C" || echo "NENHUMA linha exfat no .config"
echo "== exfat nas fontes =="; grep -rIil exfat --include=*.c --include=*.h --include=Kconfig --include=Makefile . | head -20 || true
echo "== FS no config =="; grep -E "CONFIG_(FS_|CMD_EXT|CMD_FAT|CMD_FS|DOS_PARTITION|EFI_PARTITION|MMC|TEGRA_MMC|DISTRO)" "$C"
echo "== nintendo-switch.h =="; cat include/configs/nintendo-switch.h
echo "== tegra210-common.h =="; cat include/configs/tegra210-common.h
echo "== board/nintendo ou switch =="; ls board/nvidia/switch 2>/dev/null || find board -iname '*switch*'
