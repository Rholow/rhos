#!/bin/bash
# Extrai cada pacote em diretorio proprio dentro do WSL e confere hashes. Somente leitura sobre pkgs/.
set -e
W=~/sgo-audit
P=/mnt/c/SGO_Work/pkgs
mkdir -p "$W/x"
cd "$P"
sha256sum * > "$W/SHA256SUMS.pkgs"
for z in *.zip; do
  d="$W/x/${z%.zip}"
  if [ ! -d "$d" ]; then
    mkdir -p "$d"
    unzip -q -o "$z" -d "$d"
  fi
done
cd "$W"
echo "== sha256 declarado (.sha256) x real =="
for s in "$P"/*.sha256; do
  decl=$(tr -d '\r' < "$s" | awk '{print $1}')
  z=$(basename "${s%.sha256}.zip")
  real=$(grep " $z\$" SHA256SUMS.pkgs | awk '{print $1}')
  if [ "$decl" = "$real" ]; then echo "OK   $z"; else echo "DIFF $z decl=$decl real=$real"; fi
done
echo "== tamanho extraido =="
du -sh x/* | sort -k2
echo "== LEIA =="
cat "$P/14_Entregas_e_Versoes_LEIA.md"
echo
echo "== Auditoria 03 =="
cat "$P/SGO_Auditoria_Integracao_03.json"
echo
echo "== conteudo dos pacotes pequenos =="
for d in x/SGO_Integracao_04_PC x/SGO_Correcao_ATF_05 x/SGO_Diagnostico_BootScript_16 x/SGO_Diagnostico_UBoot_15 x/SGO_Correcao_Handoff_ATF_13; do
  echo "--- $d"; (cd "$d" && find . -type f -printf '%10s %p\n' | sort -k2)
done
