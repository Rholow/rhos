#!/bin/bash
cd ~/sgo-audit/x
echo "== cadeia de hashes dos instaladores =="
for d in SGO_Diagnostico_UBoot_08 SGO_Diagnostico_UBoot_09 SGO_Diagnostico_UBoot_10 SGO_Diagnostico_UBoot_11 SGO_Diagnostico_ATF_12 SGO_Correcao_Handoff_ATF_13 SGO_Diagnostico_UBoot_14 SGO_Diagnostico_UBoot_15 SGO_Diagnostico_BootScript_16; do
  f=$d/$d/install_diagnostic.ps1
  echo "--- $d"
  grep -oE "sgoTarget = '[^']+'|sgo(Old|New)Hash = '[0-9a-f]+'|Assert-Hash 'D:[^']+' '[0-9a-f]+'" $f | sed -E "s/([0-9a-f]{12})[0-9a-f]{52}/\1/"
  for b in $d/$d/binaries/*.bin; do [ -f "$b" ] && echo "  bin real: $(sha256sum "$b" | cut -c1-12) $(basename $b) $(stat -c%s "$b")"; done
done
echo "== rev16: SHA256SUMS confere? =="
(cd SGO_Diagnostico_BootScript_16/SGO_Diagnostico_BootScript_16 && sha256sum -c SHA256SUMS.txt 2>&1 | grep -v ": OK" ; echo "falhas acima (vazio = tudo OK)")
echo "== rev16 bl33.bin: strings de ambiente =="
B=SGO_Diagnostico_BootScript_16/SGO_Diagnostico_BootScript_16/binaries/bl33.bin
strings -n 6 $B | grep -E "^(stdout|stderr|stdin|bootcmd|boot_prefixes|boot_targets|bootdelay|boot_scripts)=|U-Boot 20|SGO_" | sort -u
echo "== fontes16 x fontes15: arquivos diferentes =="
diff -rq SGO_UBoot_15_fontes_completas/SGO_UBoot_15_fontes SGO_UBoot_16_fontes_completas/SGO_UBoot_16_fontes | head -20
echo "== relatorio de video 15 dentro do pacote 16? =="
find . -iname "*video*" -not -path "*_fontes/*" | head -20
echo "== DevBase 0.7.0 docs =="
ls SGO_DevBase_0.7.0_storage_checkpoint/SGO_DevBase_0.7.0/docs SGO_DevBase_0.7.0_storage_checkpoint/SGO_DevBase_0.7.0
