#!/bin/bash
cd ~/sgo-audit/x
D=SGO_Diagnostico_BootScript_16/SGO_Diagnostico_BootScript_16
for f in $D/LEIA.md $D/evidence/original-stageA-boot.cmd $D/evidence/uboot16-report.json \
  $D/evidence/visibility-verification.json $D/evidence/commands.json $D/evidence/test-addresses.json \
  $D/SHA256SUMS.txt $D/install_diagnostic.ps1 \
  SGO_Integracao_04_PC/SGO_Integracao_04/LEIA.md SGO_Integracao_04_PC/SGO_Integracao_04/VERIFICACOES.json \
  SGO_Diagnostico_UBoot_15/SGO_Diagnostico_UBoot_15/LEIA.md; do
  echo; echo "######## $f"; cat "$f"
done
