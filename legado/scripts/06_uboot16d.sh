#!/bin/bash
B=~/sgo-audit/x/SGO_UBoot_16_fontes_completas
cd $B/SGO_UBoot_16_fontes || exit 1
echo "== config_distro_bootcmd.h 340-410 =="; sed -n 340,410p include/config_distro_bootcmd.h
echo "== BOOTENV_SHARED_MMC 120-160 =="; sed -n 118,160p include/config_distro_bootcmd.h
echo "== ram_oc em toda a arvore =="; grep -rnI "ram_oc" . | head
echo "== board_env_setup completo =="; sed -n 160,300p board/nintendo/switch/nintendo-switch.c
echo "== quem chama board_env_setup / importa env =="
grep -rnIE "board_env_setup|himport_r|env_import|uenv|bootargs_extra|\.ini" --include=*.c --include=*.h arch/arm/mach-tegra board/nintendo common/board_r.c common/main.c common/autoboot.c | head -40
echo "== outros pacotes: ini do hekate e boot.cmd =="
cd ~/sgo-audit/x
grep -rIl -iE "SGO_DIAGNOSTICO|\[SGO|payload=|l4t=1|boot_prefixes|ram_oc" --include=*.py --include=*.md --include=*.ini --include=*.json --include=*.txt --include=*.cmd --include=*.ps1 . | grep -v fontes_completas/SGO_.*_fontes/ | head -40
