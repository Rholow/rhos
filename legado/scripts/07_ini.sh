#!/bin/bash
cd ~/sgo-audit/x
echo "== BOOTENV_MEMORY defs =="
grep -rnE "BOOTENV_MEMORY" SGO_UBoot_16_fontes_completas/SGO_UBoot_16_fontes/include | grep define
echo "== prepare_boot_stage.py (ini / paths) =="
grep -nE "ini|boot_prefixes|ram_oc|payload|l4t|id=|switchroot|uart|logs|0x8|emc|\[" SGO_Integracao_04_PC/SGO_Integracao_04/prepare_boot_stage.py | head -80
echo "== docs que citam o ini: UBoot_09 LEIA =="
grep -nE "ini|boot_prefixes|ram_oc|Logs|More configs" SGO_Diagnostico_UBoot_09/SGO_Diagnostico_UBoot_09/LEIA.md SGO_Diagnostico_Visual_06/SGO_Diagnostico_Visual_06/LEIA.md SGO_Diagnostico_ATF_12/SGO_Diagnostico_ATF_12/LEIA.md | head -40
echo "== install 12 (pode gravar ini) =="
grep -nE "ini|Assert-Hash|Copy-Item" SGO_Diagnostico_ATF_12/SGO_Diagnostico_ATF_12/install_diagnostic.ps1 SGO_Diagnostico_Visual_06/SGO_Diagnostico_Visual_06/*.ps1 2>/dev/null | head -40
find . -iname "*.ini" -not -path "*fontes_completas*" | head
