#!/usr/bin/env bash
# RhOS: compila o Box64 para o Switch (Tegra X1 / Cortex-A57) com o perfil oficial TEGRAX1
# (-march=armv8-a+crc+simd+crypto -mcpu=cortex-a57+crypto, dynarec ARM64).
#   tools/build-a57/box64.sh           # saída: build/a57/box64 (sem símbolos de debug)
# Requer: aarch64-linux-gnu-gcc, cmake, ninja, git. Compilação cruzada a partir de x86_64.
# O binário escolhe atômicos LSE ou LL/SC em tempo de execução (HWCAP_ATOMICS): no A57, LL/SC.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build/a57}"; SRC="$OUT/src/box64"; mkdir -p "$OUT/src"
COMMIT="$(awk '/^- id: box64$/{f=1} f&&/^  commit:/{print $2; exit}' "$ROOT/manifest/components.yaml")"
if [ "$(git -C "$SRC" rev-parse HEAD 2>/dev/null)" != "$COMMIT" ]; then
  rm -rf "$SRC"; mkdir -p "$SRC"; git -C "$SRC" init -q; git -C "$SRC" remote add origin https://github.com/ptitSeb/box64.git
  git -C "$SRC" fetch -q --depth 1 origin "$COMMIT"; git -C "$SRC" checkout -q FETCH_HEAD
fi
cmake -S "$SRC" -B "$SRC/build" -G Ninja -DTEGRAX1=ON -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc -DCMAKE_ASM_COMPILER=aarch64-linux-gnu-gcc \
  -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 >/dev/null
ninja -C "$SRC/build" box64
aarch64-linux-gnu-strip -o "$OUT/box64" "$SRC/build/box64"
( cd "$OUT" && sha256sum box64 > box64.sha256 )
echo "[box64] pronto: $OUT/box64 ($("$OUT/box64" --version 2>/dev/null || echo 'aarch64; rode com qemu-aarch64 para ver a versão'))"
