#!/usr/bin/env bash
# RhOS: recompila o Proton 11 ARM64 inteiro para ARMv8.0 (Cortex-A57), de forma reproduzível.
#
#   tools/build-a57/proton-a57.sh <pasta-de-trabalho>
#
# Usa o build do Azkali/proton-arm64-a57 (pasta standalone/, commit fixado no manifesto):
# o build em contêiner do próprio Proton (SDK steamrt4 arm64) + 1 patch nas flags
# (-march=armv8-a -mtune=cortex-a57; FEX com TUNE_CPU=cortex-a57).
#
# Onde roda:
#   - máquina ARM64 (recomendado: runner ARM64 do GitHub, ou Linux ARM64): nativo, horas;
#   - x86_64 com qemu-user-static registrado no binfmt: o autor estima 10+ horas;
#   - NÃO roda nesta sessão na nuvem (sem podman com binfmt privilegiado).
# Requer: git, make, podman, zstd, llvm-objdump, ~40 GB livres.
# Saída: <pasta>/Proton11-ARM64-A57-v80.tar.zst + .sha256, já verificado pelo verificar-lse.sh.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
WORK="${1:?uso: proton-a57.sh <pasta-de-trabalho>}"
mkdir -p "$WORK"; WORK="$(cd "$WORK" && pwd)"
COMMIT="$(awk '/^- id: proton-arm64-a57$/{f=1} f&&/^  commit:/{print $2; exit}' "$ROOT/manifest/components.yaml")"
SRC="$WORK/proton-arm64-a57"
if [ "$(git -C "$SRC" rev-parse HEAD 2>/dev/null)" != "$COMMIT" ]; then
  rm -rf "$SRC"; mkdir -p "$SRC"; git -C "$SRC" init -q
  git -C "$SRC" remote add origin https://github.com/Azkali/proton-arm64-a57.git
  git -C "$SRC" fetch -q --depth 1 origin "$COMMIT"; git -C "$SRC" checkout -q FETCH_HEAD
fi
bash "$SRC/standalone/build.sh" "$WORK"
mkdir -p "$WORK/verificar" && tar --zstd -xf "$WORK/Proton11-ARM64-A57-v80.tar.zst" -C "$WORK/verificar"
"$ROOT/tools/build-a57/verificar-lse.sh" "$WORK/verificar"
echo "[proton-a57] pronto e verificado: $WORK/Proton11-ARM64-A57-v80.tar.zst"
