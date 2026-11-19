#!/usr/bin/env bash
# RhOS: build reproduzível do kernel principal (ADR 0002: L4S 4.9 + nvgpu r32.5 + DT do Switch).
#
#   kernel/build.sh                 # baixa, aplica patches, configura e compila em build/kernel
#   WORK=/outro/lugar kernel/build.sh
#   JOBS=8 kernel/build.sh
#
# Saída em $WORK/saida/: Image, uImage (se houver mkimage), DTBs do Switch (fric = OLED),
# modules-<versão>.tar.gz e o .config usado. NADA é gravado no Switch nem no cartão.
#
# Compilador: aarch64-linux-gnu-gcc (testado com GCC 13.3 em Ubuntu 24.04, cruzado a partir de x86_64).
# GCC >= 12 gera avisos novos que a árvore NVIDIA trata como erro: WFLAGS só os devolve a aviso.
#
# A árvore é a mesma do CI do L4S (l4s-pipeline/scripts/kernel/kernel.sh), fixada por commit.
# Rollback: apagar $WORK. Instalar no aparelho é outro passo (docs/testes/), sempre numa
# entrada Hekate separada da atual.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${WORK:-$ROOT/build/kernel}"
JOBS="${JOBS:-$(nproc)}"
export ARCH=arm64 CROSS_COMPILE="${CROSS_COMPILE:-aarch64-linux-gnu-}"

# repositório | commit | destino (relativo a $WORK/src)
REPOS=(
  "https://gitlab.com/l4t-community/kernel/l4t-kernel-4.9.git|8698702252c4752759bc85d11237aed3cd52c821|kernel-4.9"
  "https://gitlab.com/l4t-community/kernel/switch-l4t-kernel-nvidia.git|54e79a487dc76fdcf09b98bfe4191ca7688ea021|nvidia"
  "https://gitlab.com/switchroot/kernel/l4t-kernel-nvgpu.git|1ae0167d360287ca78f5a2572f0de42594140312|nvgpu"
  "https://gitlab.com/l4t-community/kernel/switch-l4t-platform-t210-nx.git|0eec94ae2bcfecc54d9dcaa1a0d6e71c1c88daf2|hardware/nvidia/platform/t210/nx"
  "https://gitlab.com/switchroot/kernel/l4t-soc-t210.git|0d7816046cb06b637a3b70381a5e4994fd897c35|hardware/nvidia/soc/t210"
  "https://gitlab.com/switchroot/kernel/l4t-soc-tegra.git|d2692b96d3a89e26d3bad94eb7e6bc4caccbdbdb|hardware/nvidia/soc/tegra"
  "https://gitlab.com/switchroot/kernel/l4t-platform-tegra-common.git|1677f40a0b1bfa7c7273143b0f4944de28b73444|hardware/nvidia/platform/tegra/common"
  "https://gitlab.com/switchroot/kernel/l4t-platform-t210-common.git|846ce66ee941b49ff32bc721e4c8cc99eea2e979|hardware/nvidia/platform/t210/common"
)
# Branch de cada repositório, usada se o servidor não aceitar busca direta por commit.
BRANCHES=(fedora-dev linux-6.0.0 linux-3.4.0-r32.5 linux-6.0.0 l4t/l4t-r32.5 l4t/l4t-r32.5 l4t/l4t-r32.5 l4t/l4t-r32.5)

# Mesmas flags de CPU do L4S (Cortex-A57, L1 32 KiB, L2 2 MiB)
CPUFLAGS="-march=armv8-a+simd+crypto+crc -mtune=cortex-a57 --param=l1-cache-line-size=64 --param=l1-cache-size=32 --param=l2-cache-size=2048"
WFLAGS="-Wno-error=maybe-uninitialized -Wno-error=array-bounds -Wno-error=stringop-overflow -Wno-error=address -Wno-error=misleading-indentation -Wno-error=address-of-packed-member -Wno-error=stringop-overread -Wno-error=stringop-truncation"

log() { echo "[kernel] $*"; }
command -v "${CROSS_COMPILE}gcc" >/dev/null || { echo "falta ${CROSS_COMPILE}gcc (Ubuntu: apt install gcc-aarch64-linux-gnu)" >&2; exit 1; }

fetch() { # url commit dir branch
  local d="$WORK/src/$3"
  if [ -d "$d/.git" ] && [ "$(git -C "$d" rev-parse HEAD 2>/dev/null)" = "$2" ]; then log "ok $3"; return; fi
  rm -rf "$d"; mkdir -p "$d"
  git -C "$d" init -q; git -C "$d" remote add origin "$1"
  if ! git -C "$d" fetch -q --depth 1 origin "$2" 2>/dev/null; then git -C "$d" fetch -q --depth 50 origin "$4"; fi
  git -C "$d" checkout -q --detach "$2"
  [ "$(git -C "$d" rev-parse HEAD)" = "$2" ] || { echo "commit errado em $3" >&2; exit 1; }
  log "baixado $3 @ ${2:0:12}"
}

for i in "${!REPOS[@]}"; do IFS='|' read -r url c dir <<<"${REPOS[$i]}"; fetch "$url" "$c" "$dir" "${BRANCHES[$i]}"; done

K="$WORK/src/kernel-4.9"
# patches do RhOS, em ordem (kernel/patches/<tema>/NNNN-*.patch)
if [ ! -e "$K/.rhos-patches-aplicados" ]; then
  for p in "$ROOT"/kernel/patches/*/*.patch; do
    [ -e "$p" ] || continue
    log "patch $(basename "$(dirname "$p")")/$(basename "$p")"
    git -C "$K" -c user.name=RhOS -c user.email=rhos@localhost am -q --keep-cr "$p"
  done
  touch "$K/.rhos-patches-aplicados"
fi

cd "$K"
make -s tegra_linux_defconfig
scripts/kconfig/merge_config.sh -m .config "$ROOT/kernel/rhos.config" >/dev/null
sed -i 's/^CONFIG_LOCALVERSION=.*/CONFIG_LOCALVERSION="-rhos"/' .config
make -s olddefconfig
# confere que o fragmento sobreviveu ao olddefconfig
for k in PSI LRU_GEN_ENABLED TCP_CONG_BBR BINFMT_MISC ARM64_VA_BITS_48 BT_HCIUART_BCM HID_NINTENDO; do
  grep -q "^CONFIG_$k=" .config || { echo "CONFIG_$k caiu no olddefconfig" >&2; exit 1; }
done

log "compilando com $JOBS jobs"
make -j"$JOBS" Image modules dtbs tegra-dtstree="../hardware/nvidia" KCFLAGS="$CPUFLAGS $WFLAGS"

OUT="$WORK/saida"; rm -rf "$OUT"; mkdir -p "$OUT/dtb"
KVER="$(make -s kernelrelease)"
cp arch/arm64/boot/Image .config "$OUT/"
for n in tegra210-odin tegra210b01-odin tegra210b01-vali tegra210b01-fric; do
  f="$(find arch/arm64/boot/dts -name "$n.dtb" | head -1)"; [ -n "$f" ] && cp "$f" "$OUT/dtb/"
done
if command -v mkimage >/dev/null; then
  gzip -9 -k -c arch/arm64/boot/Image > "$OUT/Image.gz"
  mkimage -A arm64 -O linux -T kernel -C gzip -a 0x80200000 -e 0x80200000 -n "RhOS-$KVER" -d "$OUT/Image.gz" "$OUT/uImage" >/dev/null
fi
make -s modules_install INSTALL_MOD_PATH="$OUT/mods" INSTALL_MOD_STRIP=1 tegra-dtstree="../hardware/nvidia"
# firmware que vem na árvore do 4.9 (como no CI do L4S): BT BCM4356A3.hcd e Wi-Fi brcmfmac4356A3-pcie.bin
make -s firmware_install INSTALL_MOD_PATH="$OUT/mods" INSTALL_FW_PATH="$OUT/mods/lib/firmware" tegra-dtstree="../hardware/nvidia"
for fw in brcm/BCM4356A3.hcd brcm/brcmfmac4356A3-pcie.bin; do
  [ -f "$OUT/mods/lib/firmware/$fw" ] || { echo "firmware ausente: $fw (sem Bluetooth/Wi-Fi)" >&2; exit 1; }
done
tar -C "$OUT/mods" --owner=0 --group=0 -czf "$OUT/modules-$KVER.tar.gz" . && rm -rf "$OUT/mods"
( cd "$OUT" && arq=(Image "modules-$KVER.tar.gz" dtb/*.dtb); [ -e uImage ] && arq+=(uImage); sha256sum "${arq[@]}" > SHA256SUMS )
log "pronto: $OUT (kernel $KVER)"
