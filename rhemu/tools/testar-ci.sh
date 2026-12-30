#!/usr/bin/env bash
# Testes do RH-Emu para a nuvem e o GitHub Actions (o dono não roda nada no PC).
#   tools/testar-ci.sh          -> PC (testes), ARM64 pelo qemu (testes), Windows (só compila)
#   tools/testar-ci.sh switch   -> Switch (rhemu.nro e rhemu-headless.nro; precisa do devkitPro)
#   tools/testar-ci.sh tudo     -> os quatro
# Falha se: algum teste falhar; os testes "cache" (S3) e "preconverter" (S3b) não passarem de verdade no
# ARM64 (a comparação dos quadros acima de 33 ms é exigida lá); a compilação tiver algum aviso; ou o git tiver chave, firmware, BIOS,
# jogo, ROM, ISO, NSP ou tema. Nada daqui vira artefato nem release.
set -euo pipefail
cd "$(dirname "$0")/.."
alvo=${1:-pc}
log=$(mktemp)
trap 'rm -f "$log"' EXIT

echo "== conferindo o git: nada de chaves, firmware, BIOS, jogos ou ROMs =="
raiz=$(git rev-parse --show-toplevel)
proibidos=$(git -C "$raiz" ls-files | grep -iE '\.(keys|nsp|xci|nca|nes|sfc|smc|gba|gb|gbc|cgb|sms|gg|gen|smd|cue|pbp|img|gdi|cdi|iso|chd|cso|bin|szs)$|(^|/)bios/[^/]+$|prod\.keys|title\.keys' || true)
if [ -n "$proibidos" ]; then
  echo "ERRO: arquivos proibidos no git:"; echo "$proibidos"; exit 1
fi

rodar() {  # alvo
  echo "== $1 =="
  tools/compilar.sh "$1" 2>&1 | tee -a "$log"
}

case $alvo in
  pc) rodar pc; rodar arm64; rodar windows ;;
  switch) rodar switch ;;
  tudo) rodar pc; rodar arm64; rodar windows; rodar switch ;;
  *) echo "uso: $0 [pc|switch|tudo]"; exit 2 ;;
esac

avisos=$(grep -cE '(^|[^a-z])warning:' "$log" || true)
if [ "$avisos" != "0" ]; then
  echo "ERRO: $avisos aviso(s) de compilação:"; grep -E '(^|[^a-z])warning:' "$log" | head -20; exit 1
fi
if [ "$alvo" != switch ]; then
  # O ctest conta um teste pulado (77) como "não falhou": no ARM64 o "cache" e o "preconverter" têm de PASSAR.
  for t in cache preconverter preconverter-2d preconverter-gba preconverter-ps1 preconverter-3d; do
    if ! grep -qE "Test +#[0-9]+: $t \.+ +Passed" <(sed -n '/build-arm64/,$p' "$log"); then
      echo "ERRO: o teste \"$t\" não passou no ARM64 (qemu)"; exit 1
    fi
  done
  # S6: o PS2 (EE, VUs, console e disco) tem de rodar de verdade nos dois, com o gerador ARM64 no segundo.
  for t in ee vu iop ps2-cpu ps2-dma ps2-kernel ps2-memory ps2-gs ps2-vu ps2-vu-thread ps2-disco gs-rapido ipu ps2-video imagens; do
    if [ "$(grep -cE "Test +#[0-9]+: $t \.+ +Passed" "$log" || true)" -lt 2 ]; then
      echo "ERRO: o teste \"$t\" não passou no PC e no ARM64"; exit 1
    fi
  done
  # S7: o app inteiro, a nuvem e as conquistas, com os servidores falsos.
  for t in espera-cpu espera-gba espera-nds espera-n64 espera-dc espera-saturn espera-ps1 espera-psp snes-chips snes-programas psp psp-cifra psp-midia n64 n64-comparar nds nds-cenas nds-comparar dc dc-disco dc-cenas dc-comparar sat sat-disco sat-espera sat-cenas-0 sat-cenas-1 sat-comparar app nuvem app-nuvem conquistas app-conquistas clocks fila-som som som-caminho headless-psp-cubo; do
    if [ "$(grep -cE "Test +#[0-9]+: $t \.+ +Passed" "$log" || true)" -lt 2 ]; then
      echo "ERRO: o teste \"$t\" não passou no PC e no ARM64"; exit 1
    fi
  done
  # E o ubershader (D-99) tem de rodar de verdade no PC: sem OpenGL ele seria pulado.
  for t in g3d psp-placa gs-placa gs-casos rdp-placa n64-placa-0 n64-placa-1 nds-raster-placa nds-placa dc-pvr-placa dc-placa sat-placa sat-cenas-placa-0 sat-cenas-placa-1 video; do
    if ! grep -qE "Test +#[0-9]+: $t \.+ +Passed" "$log"; then
      echo "ERRO: o teste \"$t\" não passou (pacotes: libegl-dev libgl-dev libegl-mesa0 libgl1-mesa-dri)"; exit 1
    fi
  done
fi
echo "testar-ci: tudo certo ($alvo)"
