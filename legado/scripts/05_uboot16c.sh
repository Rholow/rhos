#!/bin/bash
B=~/sgo-audit/x/SGO_UBoot_16_fontes_completas
cd $B/SGO_UBoot_16_fontes || exit 1
echo "== tegra-common-post.h =="; cat include/configs/tegra-common-post.h
echo "== boot_prefixes / scripts em config_distro_bootcmd.h =="
grep -nE "boot_prefixes|boot_scripts|boot_script_dhcp|scan_dev_for_scripts|scan_dev_for_boot=|boot_a_script|distro_bootpart|BOOT_TARGET|bootcmd_mmc|mmc_boot|shared_bootenv|\"prefix|part list" include/config_distro_bootcmd.h
echo "== board: env setados =="
grep -nE "env_set|setenv|\"sku\"|t210b01|ram_oc|\"id\"|prefix|hekate|nyx|bl33|0xFFFFF000|scratch" board/nintendo/switch/nintendo-switch.c | head -120
echo "== outros lugares com env sku =="
grep -rnE "\"(sku|t210b01|ram_oc|boot_prefixes|prefix)\"" --include=*.c --include=*.h . | grep -v "^./test" | head -40
