#!/usr/bin/env bash
# RhOS (trilha B): monta os arquivos de boot da FAT: bl33.bin (U-Boot), boot.scr, oled.dtb e o .ini do Hekate.
#
#   image/boot/build-boot.sh            # saída em build/boot/ (copiada para o cartão por image/sd.sh)
#
# U-Boot: switchroot/switch-uboot no commit do manifesto + image/boot/uboot-rhos.config (sysboot, booti, ext4).
# bl31.bin (ATF): o do l4s-pipeline (Apache-2.0, binário redistribuído pelo próprio projeto), com SHA-256.
# Requer: aarch64-linux-gnu-gcc, bison, flex, python3 (+ python-is-python3), python3-dev, python3-setuptools,
# swig, mkimage (u-boot-tools) e o DTB de kernel/build-nx.sh.
# Nada é gravado no cartão aqui. Rollback: apagar build/boot.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
U="${SUDO_USER:-$USER}"; UH="$(getent passwd "$U" | cut -d: -f6)"
OUT="$ROOT/build/boot"
W="${WORK:-$UH/rhos-build/uboot}"
SOURCES="${SOURCES:-$UH/rhos-sources}"
KERNEL_OUT="${KERNEL_OUT:-$UH/rhos-build/kernel-nx/saida}"
campo() { awk -v id="$1" -v k="$2" '$0=="- id: "id{f=1;next} /^- id:/{f=0} f&&$1==k":"{print $2; exit}' "$ROOT/manifest/components.yaml"; }
die() { echo "boot: $*" >&2; exit 1; }
command -v mkimage >/dev/null || die "falta o mkimage (apt install u-boot-tools)"
[ -s "$KERNEL_OUT/dtb/tegra210b01-fric.dtb" ] || die "falta o DTB do OLED (kernel/build-nx.sh)"

# --- U-Boot ---------------------------------------------------------------------------------
URL="$(campo switch-uboot url)"; COMMIT="$(campo switch-uboot commit)"
S="$W/src"
if [ "$(git -C "$S" rev-parse HEAD 2>/dev/null)" != "$COMMIT" ]; then
  rm -rf "$S"; mkdir -p "$S"; git -C "$S" init -q; git -C "$S" remote add origin "$URL"
  git -C "$S" fetch -q --depth 1 origin "$COMMIT"; git -C "$S" checkout -q --detach FETCH_HEAD
fi
# correções de ferramentas do HOST para este U-Boot antigo com Python/swig/GCC novos (as mesmas que a
# 2.x usou neste commit; não mudam o binário do aparelho): image/boot/patches-uboot/
git -C "$S" checkout -q -- .
for p in "$ROOT"/image/boot/patches-uboot/*.patch; do
  git -C "$S" apply "$p" || die "patch não aplica: $p"
done
export ARCH=arm CROSS_COMPILE="${CROSS_COMPILE:-aarch64-linux-gnu-}"
# U-Boot antigo + GCC/host novos: o dtc embutido define yylloc duas vezes (-fcommon) e as ferramentas
# do host (mkimage) só linkam com -O2 (sem ele sobram referências ao código de assinatura FIT). Igual à 2.x.
MK=(make -C "$S" O="$W/obj" -j"$(nproc)" HOSTCFLAGS="-O2 -fcommon")
"${MK[@]}" -s nintendo-switch_defconfig
"$S/scripts/kconfig/merge_config.sh" -m -O "$W/obj" "$W/obj/.config" "$ROOT/image/boot/uboot-rhos.config" >/dev/null
"${MK[@]}" -s olddefconfig
for k in CMD_BOOTI CMD_EXT4 CMD_PXE DISTRO_DEFAULTS; do
  grep -q "^CONFIG_$k=y" "$W/obj/.config" || die "CONFIG_$k caiu no olddefconfig"
done
"${MK[@]}" -s KCFLAGS="-Wno-error -fcommon" >/dev/null
rm -rf "$OUT"; mkdir -p "$OUT/switchroot/rhos-b" "$OUT/bootloader/ini"
B="$OUT/switchroot/rhos-b"
grep -q "^#define CONFIG_SUPPORT_RAW_INITRD" "$W/obj/u-boot.cfg" || die "U-Boot sem SUPPORT_RAW_INITRD (initramfs cru)"
cp "$W/obj/u-boot.bin" "$B/bl33.bin"

# --- ATF (bl31) do l4s-pipeline, conferido ----------------------------------------------------
BL31="$SOURCES/l4s-pipeline/scripts/bootloader/assets/bl31.bin"
[ -s "$BL31" ] || die "falta o bl31.bin (tools/fetch-sources.sh --only l4s-pipeline)"
cp "$BL31" "$B/bl31.bin"

# --- boot.scr, DTB e .ini ---------------------------------------------------------------------
mkimage -A arm64 -T script -C none -n "RhOS B" -d "$ROOT/image/boot/boot.txt" "$B/boot.scr" >/dev/null
cp "$KERNEL_OUT/dtb/tegra210b01-fric.dtb" "$B/oled.dtb"
cp "$ROOT/image/boot/RhOS-B.ini" "$OUT/bootloader/ini/RhOS-B.ini"
for a in icon_rhos.bmp bootlogo_rhos.bmp; do
  [ -s "$ROOT/legado/sgo-os/boot/art/$a" ] && cp "$ROOT/legado/sgo-os/boot/art/$a" "$B/$a"
done
( cd "$OUT" && find . -type f ! -name SHA256SUMS -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS )
echo "boot: pronto em $OUT"
cat "$OUT/SHA256SUMS"
