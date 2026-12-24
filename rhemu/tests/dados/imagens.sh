#!/bin/sh
# Refaz tests/dados/imagens-chd.hpp: as imagens pequenas do próprio teste, embaladas pelo chdman (pacote mame-tools).
#   sh tests/dados/imagens.sh <build/teste_imagens>
set -e
t=$(mktemp -d)
"$1" --gravar "$t"
cd "$(dirname "$0")"
for c in zlib lzma zstd huff flac; do chdman createdvd -i "$t/dvd.iso" -o "$t/dvd-$c.chd" -c $c >/dev/null 2>&1; done
for c in cdzl cdlz cdzs cdfl cdlz,cdzl,cdfl; do chdman createcd -i "$t/cd.cue" -o "$t/cd-$c.chd" -c $c >/dev/null 2>&1; done
{
  echo '// Gerado por imagens.sh: imagens nossas (imagens_disco.hpp) embaladas pelo chdman do MAME, em base64.'
  echo '#pragma once'
  echo '#include <cstddef>'
  k=0; lista=
  for f in "$t"/dvd-*.chd "$t"/cd-*.chd; do
    echo "inline const char* const kChd$k[] = {"
    base64 -w 200 "$f" | sed 's/.*/"&",/'
    echo '};'
    lista="$lista    {\"$(basename "$f")\", kChd$k, sizeof kChd$k / sizeof kChd$k[0]},\n"
    k=$((k + 1))
  done
  printf 'inline const struct { const char* nome; const char* const* linhas; size_t n; } kChds[] = {\n'"$lista"'};\n'
} > imagens-chd.hpp
rm -r "$t"
