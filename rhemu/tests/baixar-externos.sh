#!/usr/bin/env bash
# Baixa os arquivos de teste de terceiros para tests/externos/ (fora do git; licença própria, não
# redistribuímos). Cada arquivo tem o sha256 conferido.
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p externos
baixar() {  # url arquivo sha256
    local url=$1 arq=externos/$2 sha=$3
    if [ -f "$arq" ] && echo "$sha  $arq" | sha256sum -c --status 2>/dev/null; then return 0; fi
    curl -fsSL -o "$arq.tmp" "$url"
    echo "$sha  $arq.tmp" | sha256sum -c --status || { echo "sha256 diferente: $arq" >&2; rm -f "$arq.tmp"; exit 1; }
    mv "$arq.tmp" "$arq"
}
# Teste funcional do 6502 (Klaus Dormann, GPL-3.0): sucesso = laço em $3469, modo decimal ligado.
baixar https://raw.githubusercontent.com/Klaus2m5/6502_65C02_functional_tests/master/bin_files/6502_functional_test.bin \
    6502_functional_test.bin fa12bfc761e6f9057e4cc01a665a7b800ff01ae91f598af1e39a1201d01953fd
# ROMs de teste do NES (nes-test-roms, commit fixo; D-52): nestest (kevtris) e instr_test-v5 (blargg).
NTR=https://raw.githubusercontent.com/christopherpow/nes-test-roms/95d8f621ae55cee0d09b91519a8989ae0e64753b
baixar $NTR/other/nestest.nes nestest.nes f67d55fd6b3cf0bad1cc85f1df0d739c65b53e79cecb7fea8f77ec0eadab0004
baixar $NTR/other/nestest.log nestest.log 442c4dd5539c7e88b3fd73c7b732a7eadbd22b47c2cd9e58397ef147f64f6f8f
baixar $NTR/instr_test-v5/official_only.nes instr_official_only.nes 589b8835deb5cbc69618dac193a3dbd675540f7f2794e2d2a92e97beb8abc3cb
baixar $NTR/instr_test-v5/all_instrs.nes instr_all_instrs.nes 353870c157242e3d428ef7387109deaee0d2e158bdb432ab9aae4e657072c785
# 240p test suite do NES (Damian Yerrick, licença zlib; cópia do mesmo commit fixo): um programa de
# verdade com o código na ROM, para o teste do cache em disco (S3).
baixar $NTR/240pee/240pee.nes 240pee.nes 228a370b32daacec4c95927aa18243a57be2d45d1d038479ba9d4bb19d05985e
echo "externos ok"
