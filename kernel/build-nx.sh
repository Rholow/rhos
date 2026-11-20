#!/usr/bin/env bash
# RhOS: build da TRILHA B (kernel novo linux-nx 7.4 + nouveau), experimental (ADR 0002).
#
#   kernel/build-nx.sh            # saída em build/kernel-nx/saida/
#
# Requer: aarch64-linux-gnu-gcc, bc, bison, flex, libssl-dev, libelf-dev, libdw-dev, pahole >= 1.24 (dwarves),
# e para o binder em Rust: rustc >= 1.85 + rust-src (rustup component add rust-src), bindgen-cli >= 0.71.1
# (cargo install --locked bindgen-cli) e libclang-dev. `make rustavailable` confere tudo.
# Nada é gravado no Switch. Instalar = entrada Hekate separada (docs/testes/).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${WORK:-$ROOT/build/kernel-nx}"
JOBS="${JOBS:-$(nproc)}"
export ARCH=arm64 CROSS_COMPILE="${CROSS_COMPILE:-aarch64-linux-gnu-}"
# LOCALVERSION vazio e definido: sem ele o setlocalversion põe "+" na versão (árvore com patches)
export LOCALVERSION=
URL=https://gitlab.com/l4t-community/kernel/linux-nx.git
COMMIT=07e0c419b9f53fd74c82cf918dab939e45484f73   # nx/v7.4 (2026-11-07)
CPUFLAGS="-march=armv8-a+simd+crypto+crc -mtune=cortex-a57"

command -v pahole >/dev/null || { echo "falta pahole (apt install dwarves)" >&2; exit 1; }
S="$WORK/src"
if [ "$(git -C "$S" rev-parse HEAD 2>/dev/null)" != "$COMMIT" ]; then
  rm -rf "$S"; mkdir -p "$S"; git -C "$S" init -q; git -C "$S" remote add origin "$URL"
  git -C "$S" fetch -q --depth 1 origin "$COMMIT" || git -C "$S" fetch -q --depth 20 origin nx/v7.4
  git -C "$S" checkout -q --detach "$COMMIT"
fi
cd "$S"
# patches do RhOS (kernel/patches/nx/), em série e sempre a partir do commit fixado: volta só os
# arquivos rastreados (os objetos compilados ficam; recompila só o que mudou) e aplica todos.
# Conferir patch por patch com --reverse não serve: dois patches no fim do mesmo arquivo mudam o
# contexto um do outro (0001 e 0002 no tegra210b01-fric.dts).
git checkout -q -- .
for p in "$ROOT"/kernel/patches/nx/*.patch; do
  [ -e "$p" ] || continue
  git apply "$p" || { echo "patch não aplica: $p" >&2; exit 1; }
done
make -s nintendo_switch_defconfig
scripts/kconfig/merge_config.sh -m .config "$ROOT/kernel/rhos-nx.config" >/dev/null
sed -i 's/^CONFIG_LOCALVERSION=.*/CONFIG_LOCALVERSION="-rhos-nx"/' .config
make -s olddefconfig
make -s rustavailable
for k in EROFS_FS PSI LRU_GEN_ENABLED NTSYNC SCHED_CLASS_EXT MQ_IOSCHED_KYBER IOSCHED_BFQ HID_NINTENDO DRM_NOUVEAU RUST ANDROID_BINDER_IPC_RUST; do
  grep -q "^CONFIG_$k=" .config || { echo "CONFIG_$k caiu no olddefconfig" >&2; exit 1; }
done
make -j"$JOBS" Image modules dtbs KCFLAGS="$CPUFLAGS"

OUT="$WORK/saida"; rm -rf "$OUT"; mkdir -p "$OUT/dtb"
KVER="$(make -s kernelrelease)"
cp arch/arm64/boot/Image .config "$OUT/"
cp arch/arm64/boot/dts/nvidia/tegra210b01-fric.dtb "$OUT/dtb/"        # Switch OLED
make -s modules_install INSTALL_MOD_PATH="$OUT/mods" INSTALL_MOD_STRIP=1
tar -C "$OUT/mods" --owner=0 --group=0 -czf "$OUT/modules-$KVER.tar.gz" . && rm -rf "$OUT/mods"
( cd "$OUT" && sha256sum Image "modules-$KVER.tar.gz" dtb/*.dtb > SHA256SUMS )
echo "[kernel-nx] pronto: $OUT (kernel $KVER)"
