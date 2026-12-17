#!/usr/bin/env bash
# Compila o RH-Emu e roda os testes. Apaga as builds antigas antes (regra do projeto).
#   tools/compilar.sh            -> PC nativo (build/)
#   tools/compilar.sh arm64      -> ARM64 Linux cruzado (build-arm64/), testes pelo qemu-aarch64
#   tools/compilar.sh tudo       -> os dois
set -euo pipefail
cd "$(dirname "$0")/.."
alvo=${1:-pc}
tests/baixar-externos.sh || echo "aviso: sem internet; o teste do 6502 será pulado"

pc() {
  rm -rf build
  cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
  cmake --build build
  (cd build && ctest --output-on-failure)
}
arm64() {
  rm -rf build-arm64
  cmake -S . -B build-arm64 -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
    -DCMAKE_CXX_COMPILER=aarch64-linux-gnu-g++ \
    -DCMAKE_CXX_FLAGS="-mcpu=cortex-a57 -mno-outline-atomics" \
    -DCMAKE_EXE_LINKER_FLAGS="-static" \
    -DCMAKE_CROSSCOMPILING_EMULATOR=qemu-aarch64
  cmake --build build-arm64
  (cd build-arm64 && ctest --output-on-failure)
}
case $alvo in
  pc) pc ;;
  arm64) arm64 ;;
  tudo) pc; arm64 ;;
  *) echo "uso: $0 [pc|arm64|tudo]"; exit 2 ;;
esac
