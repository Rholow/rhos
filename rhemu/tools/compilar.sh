#!/usr/bin/env bash
# Compila o RH-Emu e roda os testes. Apaga a build antiga de cada alvo antes (regra do projeto).
#   tools/compilar.sh            -> PC nativo (build/), com testes
#   tools/compilar.sh windows    -> Windows cruzado com MinGW (build-win/), só compila
#   tools/compilar.sh arm64      -> ARM64 Linux cruzado (build-arm64/), testes pelo qemu-aarch64
#   tools/compilar.sh switch     -> Switch com devkitPro (build-switch/rhemu.nro e rhemu-headless.nro)
#   tools/compilar.sh tudo       -> todos
# No Windows nativo (Visual Studio): cmake --preset pc && cmake --build build && ctest --test-dir build
set -euo pipefail
cd "$(dirname "$0")/.."
alvo=${1:-pc}
tests/baixar-externos.sh || echo "aviso: sem internet; o teste do 6502 será pulado"

pc() {
  rm -rf build
  cmake --preset pc
  cmake --build build
  # Em paralelo, menos os dois que medem quadros acima de 33 ms.
  ctest --test-dir build --output-on-failure -j"$(nproc)" -E '^(cache|preconverter)$'
  ctest --test-dir build --output-on-failure -R '^(cache|preconverter)$'
}
windows() {
  rm -rf build-win
  cmake -S . -B build-win -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_NAME=Windows \
    -DCMAKE_C_COMPILER=x86_64-w64-mingw32-gcc-posix -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++-posix
  cmake --build build-win
}
arm64() {
  rm -rf build-arm64
  # Sem -static: o adaptador libretro carrega núcleos com dlopen.
  cmake -S . -B build-arm64 -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
    -DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc -DCMAKE_CXX_COMPILER=aarch64-linux-gnu-g++ \
    -DCMAKE_C_FLAGS="-mcpu=cortex-a57 -mno-outline-atomics" \
    -DCMAKE_CXX_FLAGS="-mcpu=cortex-a57 -mno-outline-atomics" \
    "-DCMAKE_CROSSCOMPILING_EMULATOR=qemu-aarch64;-L;/usr/aarch64-linux-gnu" \
    -DRHEMU_LTO=ON  # D-183: os testes do ARM64 rodam com LTO, como o .nro do Switch
  cmake --build build-arm64
  # No qemu os testes são lentos (nes ~15 min, jit ~8 min): rodam em paralelo, menos os dois que medem
  # quadros acima de 33 ms ("cache" e "preconverter"), que rodam sozinhos depois, sem disputa de CPU.
  ctest --test-dir build-arm64 --output-on-failure -j"$(nproc)" -E '^(cache|preconverter)$'
  ctest --test-dir build-arm64 --output-on-failure -R '^(cache|preconverter)$'
}
switch() {
  export DEVKITPRO=${DEVKITPRO:-/opt/devkitpro}
  [ -f "$DEVKITPRO/cmake/Switch.cmake" ] || { echo "devkitPro não instalado (na nuvem: tools/preparar-nuvem.sh da raiz)"; exit 1; }
  rm -rf build-switch
  cmake --preset switch
  cmake --build build-switch
  ls -la build-switch/*.nro
  echo "Para o cartão: build-switch/rhemu.nro -> sdmc:/switch/rhemu/rhemu.nro (teste no Switch, uma vez só depois da v0.1 do RH Pack: docs/teste-final.md)"
}
case $alvo in
  pc) pc ;;
  windows) windows ;;
  arm64) arm64 ;;
  switch) switch ;;
  tudo) pc; windows; arm64; switch ;;
  *) echo "uso: $0 [pc|windows|arm64|switch|tudo]"; exit 2 ;;
esac
