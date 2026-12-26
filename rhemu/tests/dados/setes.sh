#!/bin/sh
# Refaz tests/dados/setes.hpp: três arquivos nossos (teste_formatos --gravar) num .7z de cada tipo.
#   sh tests/dados/setes.sh <build/teste_formatos> <7za do ip7z/7zip, montado de CPP/7zip/Bundles/Alone>
set -e
t=$(mktemp -d)
"$1" --gravar "$t"
z=$(realpath "$2")
cd "$(dirname "$0")"
um() { n=$1; shift; (cd "$t" && "$z" a -mx=9 "$@" "$n.7z" leia.txt sub/outro.nes sub/jogo.nes >/dev/null); }
um lzma -m0=lzma
um lzma2 -m0=lzma2
um separado -m0=lzma2 -ms=off
um ppmd -m0=ppmd
um copia -m0=copy
um bcj -m0=bcj -m1=lzma
um delta -m0=delta:2 -m1=lzma2
um cabeca -m0=lzma -mhc=off
{
  echo '// Gerado por setes.sh: arquivos nossos em .7z feitos pelo 7-Zip, em base64.'
  echo '#pragma once'
  echo '#include <cstddef>'
  k=0; lista=
  for f in "$t"/*.7z; do
    echo "inline const char* const kSete$k[] = {"
    base64 -w 200 "$f" | sed 's/.*/"&",/'
    echo '};'
    lista="$lista    {\"$(basename "$f")\", kSete$k, sizeof kSete$k / sizeof kSete$k[0]},\n"
    k=$((k + 1))
  done
  printf 'inline const struct { const char* nome; const char* const* linhas; size_t n; } kSetes[] = {\n'"$lista"'};\n'
} > setes.hpp
rm -r "$t"
