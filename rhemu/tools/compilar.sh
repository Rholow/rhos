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
# v0.4, Prompt 1 (D-240): o PC com AddressSanitizer e UBSan (job "PC com ASan e UBSan" do rhemu.yml), em Release como o
# build de sempre (com -O2 os hashes de imagem do DS mudam). A bateria do PC inteira; um erro de memória ou um
# comportamento indefinido para o teste (halt_on_error), menos o que está em tools/ubsan-supressoes.txt (terceiros, D-241).
# Vazamentos não contam (detect_leaks=0): os núcleos guardam tabelas estáticas até o fim de propósito. Com
# RHEMU_ASAN_MIN=<minutos>, nenhum teste começa depois desse tempo (o job tem limite; os que ficaram aparecem no fim).
asan() {
  rm -rf build-asan
  local f="-fsanitize=address,undefined -fno-omit-frame-pointer -g1" lanc=()
  command -v ccache > /dev/null && lanc=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache)
  cmake -S . -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS="$f" -DCMAKE_CXX_FLAGS="$f" \
    -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined" -DCMAKE_SHARED_LINKER_FLAGS="-fsanitize=address,undefined" "${lanc[@]}"
  cmake --build build-asan
  export ASAN_OPTIONS=detect_leaks=0:abort_on_error=0:strict_string_checks=1
  export UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1:suppressions=$PWD/tools/ubsan-supressoes.txt
  local ate=()
  [ -n "${RHEMU_ASAN_MIN:-}" ] && ate=(--stop-time "$(date -d "+${RHEMU_ASAN_MIN} min" +%H:%M:%S)")
  # Fora: só os dois que medem tempo.
  # Com RHEMU_ASAN_MIN, o ctest para de começar testes nessa hora e corta os que estão rodando, contando-os como
  # "Timeout": esses não são achado. Só falha um teste que falhou de verdade (ou um Timeout antes da hora de parar).
  # RHEMU_ASAN_PARTE=1/2 roda só os testes 1, 3, 5...; 2/2, os 2, 4, 6...: os dois jobs do rhemu.yml, para a bateria inteira caber (D-490).
  local parte=()
  [ -n "${RHEMU_ASAN_PARTE:-}" ] && parte=(-I "${RHEMU_ASAN_PARTE%/*},,${RHEMU_ASAN_PARTE#*/}")
  local log=build-asan/ctest.log rc=0
  ctest --test-dir build-asan --output-on-failure -j"$(nproc)" --timeout 1800 "${ate[@]}" "${parte[@]}" \
    -E '^(cache|preconverter)$' 2>&1 | tee "$log" || rc=$?
  [ "$rc" = 0 ] && return 0
  local ruins
  # O primeiro cortado sai uma linha ANTES do aviso da hora de parar; por isso quem decide é o limite de cada teste (o
  # TIMEOUT dele, ou os 1800 s): "Timeout" antes dele = foi a hora de parar que cortou. "Skipped" (77) não é falha.
  ctest --test-dir build-asan --show-only=json-v1 > build-asan/testes.json
  ruins=$(python3 tools/asan-cortados.py build-asan/testes.json "$log")
  if grep -q "The stop time has been passed" "$log" && [ -z "$ruins" ]; then
    local feitos todos
    feitos=$(grep -cE 'Test +#[0-9]+: .* Passed' "$log")
    todos=$(ctest --test-dir build-asan -N "${parte[@]}" -E '^(cache|preconverter)$' | sed -n 's/^Total Tests: //p')
    echo "ASan e UBSan: $feitos de $todos passaram sem achado; o resto não coube nos ${RHEMU_ASAN_MIN} min (não é falha):"
    grep -E '\*\*\*Timeout' "$log" | sed 's/^ */  cortado: /'
    return 0
  fi
  return 1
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
  asan) asan ;;
  tudo) pc; windows; arm64; switch ;;
  *) echo "uso: $0 [pc|windows|arm64|switch|asan|tudo]"; exit 2 ;;
esac
