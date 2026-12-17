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
echo "externos ok"
