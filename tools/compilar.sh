#!/usr/bin/env bash
# Compila os apps do RH Pack para o Switch, no GitHub (Actions ou Claude Code na nuvem).
#   tools/compilar.sh switch                     -> todos
#   tools/compilar.sh switch rhlauncher rhemu    -> só estes (rhboot rhlauncher rhtransfer rhsetup rhuvok rhemu)
# Apaga a build antiga de cada app antes. Sai em build/apps/ (fora do git), nos caminhos que o
# rhpack/build.py espera: python3 rhpack/build.py --prontos build/apps
set -euo pipefail
cd "$(dirname "$0")/.."
[ "${1:-}" = switch ] || { echo "uso: $0 switch [rhboot|rhlauncher|rhtransfer|rhsetup|rhuvok|rhemu ...]"; exit 2; }
shift
[ $# -gt 0 ] || set -- rhboot rhlauncher rhtransfer rhsetup rhuvok rhemu
export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
mkdir -p build/apps

nro() {  # app, .nro (mesmo caminho em rhpack/build/, em build/apps/ e no microSD)
  local app="${1:?}" nro="${2:?}"
  rm -f "build/apps/${nro:?}" "rhpack/build/${nro:?}"
  make -C "rhpack/apps/$app" clean
  "rhpack/apps/$app/compilar.sh"
  mkdir -p "$(dirname "build/apps/$nro")"
  cp "rhpack/build/$nro" "build/apps/$nro"
}

for app in "$@"; do
  echo "== $app =="
  case $app in
    # O build_rhboot.py faz "make clean" e apaga a pasta de saída antes.
    rhboot) python3 -I rhpack/apps/rhboot/build_rhboot.py build/apps/rhboot ;;
    rhlauncher) nro rhlauncher hbmenu.nro ;;
    rhtransfer) nro rhtransfer switch/rh-transfer/rh-transfer.nro ;;
    rhsetup) nro rhsetup switch/rhsetup/rhsetup.nro ;;
    # Sysmodule do sinal do undervolt (D3-62): exefs.nsp e flags/boot2.flag, só na emuNAND.
    rhuvok)
      d=atmosphere/contents/4200000000525548
      rm -rf "build/apps/$d" "rhpack/build/$d"
      make -C rhpack/apps/rhuvok clean
      rhpack/apps/rhuvok/compilar.sh
      mkdir -p "build/apps/$d"
      cp -r "rhpack/build/$d/." "build/apps/$d/" ;;
    # O testar-ci.sh switch chama o rhemu/tools/compilar.sh switch (que apaga a build antiga) e ainda falha
    # se houver aviso de compilação ou arquivo proibido no git.
    rhemu)
      rm -f build/apps/switch/rhemu/rhemu.nro
      rhemu/tools/testar-ci.sh switch
      mkdir -p build/apps/switch/rhemu
      cp rhemu/build-switch/rhemu.nro build/apps/switch/rhemu/rhemu.nro ;;
    *) echo "app desconhecido: $app"; exit 2 ;;
  esac
done
find build/apps -type f -exec ls -l {} +
