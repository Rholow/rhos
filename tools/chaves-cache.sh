#!/usr/bin/env bash
# Chaves do cache do GitHub Actions: cada parte compilada vale enquanto o código dela for o mesmo (C9-11).
# Imprime "nome=chave", uma por linha (vai direto para o GITHUB_OUTPUT). Lê o último commit, não a pasta.
# Usado pelo build.yml e pelo rhemu.yml: os dois têm de chegar na mesma chave do rhemu.nro.
set -euo pipefail
cd "$(dirname "$0")/.."
tudo() {  # hash do conteúdo dos caminhos no commit atual, sem os .md
  { git ls-tree -r HEAD -- "$@" | grep -vE '\.md$' || true; } | sha256sum | cut -c1-40
}
h() {  # o mesmo, sem os testes: mudar um teste não recompila o app
  { git ls-tree -r HEAD -- "$@" | grep -vE '\.md$|/testes/' || true; } | sha256sum | cut -c1-40
}
git cat-file -e HEAD:rhpack/terceiros.lock   # tem o digest das imagens do devkitPro
imagem() { git show HEAD:rhpack/terceiros.lock | grep -A1 "\"$1\"" | sha256sum | cut -c1-8; }
a64="$(imagem devkitpro/devkita64)" arm="$(imagem devkitpro/devkitarm)"
echo "rhboot=rhpack-rhboot-$arm-$(h rhpack/apps/rhboot tools/compilar.sh)"
# O RH Transfer lê a lista dos consoles do rhemu/consoles.json; o rhpack/apps/comum tem o nuvem_ini.c (D3-12, D3-17).
echo "nros=rhpack-nros-$a64-$(h rhpack/apps/rhlauncher rhpack/apps/rhtransfer rhpack/apps/rhsetup rhpack/apps/comum rhpack/apps/rhuvok \
  rhpack/sd-overlay/switch/rh-launcher rhemu/consoles.json tools/compilar.sh)"
# Prompt N (D-580): o rhemu.nro leva o cliente do Google dos secrets RHEMU_GOOGLE_ID e RHEMU_GOOGLE_SEGREDO. Trocar ou pôr
# os secrets tem de compilar de novo: a chave ganha um resumo dos dois (sha256, 12 letras, que não deixa chegar aos
# valores; "g0" = sem os secrets). Os valores nunca são impressos.
if [ -n "${RHEMU_GOOGLE_ID:-}" ] && [ -n "${RHEMU_GOOGLE_SEGREDO:-}" ]; then
  g="g$(printf 'rhemu-cliente\n%s\n%s\n' "$RHEMU_GOOGLE_ID" "$RHEMU_GOOGLE_SEGREDO" | sha256sum | cut -c1-12)"
else
  g=g0
fi
echo "rhemu=rhpack-rhemu-$a64-$(h rhemu/src rhemu/include rhemu/config rhemu/third_party rhemu/patches rhemu/cmake rhemu/pack \
  rhemu/tools rhemu/CMakeLists.txt rhemu/CMakePresets.json tools/compilar.sh)-$g"
echo "testes=rhpack-testes-$(tudo rhpack tools rhemu/consoles.json .github/workflows/build.yml)"
