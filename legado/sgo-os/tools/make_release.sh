#!/bin/bash
# Assembles RhOS 2.0: "Instalar RhOS.exe" + dados/sd (everything the installer copies to the card) + sources.
# Writes only inside the release folder. Needs: ~/sgo-rootfs/linux.sqfs (tools/mkruntime.sh, root),
# ~/sgo-lineage/img-gapps (scripts/47_android_gapps.sh), ~/sgo-lineage/Image, ~/rhos-installer/out.
set -euo pipefail
export SOURCE_DATE_EPOCH=1794700800
S=/mnt/c/SGO_Work/sgo-os; B=~/sgo-os-build; X=~/sgo-audit/x; L=~/sgo-lineage; SNAP=/mnt/c/SGO_Work/card_snapshot
R=/mnt/c/SGO_Work/release/RhOS_2.0; D=$R/dados/sd; OLD=/mnt/c/SGO_Work/release/RhOS_1.0/dados/sd
MK=~/sgo-uboot-booti-build-01/tools/mkimage
if tasklist.exe 2>/dev/null | grep -qi "Instalar RhOS"; then echo "O instalador do RhOS está aberto: feche-o antes de regerar o pacote (nada foi alterado)."; exit 2; fi
for f in ~/sgo-rootfs/linux.sqfs $L/Image $L/img-gapps/system.img "$HOME/rhos-installer/out/Instalar RhOS.exe" $B/initramfs; do [ -s "$f" ] || { echo "falta $f"; exit 1; }; done
rm -rf "$R"; mkdir -p "$D/bootloader/ini" "$D/switchroot/rhos" "$D/rhos/runtimes" "$D/rhos/android" "$D/rhos/packages" "$R/fontes"
echo "== Hekate"
cp "$SNAP/hekate_ctcaer_6.5.5.bin" "$SNAP/payload.bin" "$D/"
(cd "$SNAP" && find bootloader -type f ! -path 'bootloader/ini/*' ! -name hekate_ipl.ini) | while read -r f; do mkdir -p "$D/$(dirname "$f")"; cp "$SNAP/$f" "$D/$f"; done
cp $S/boot/hekate_ipl.ini "$D/bootloader/hekate_ipl.ini"
cp $S/boot/RhOS.ini "$D/bootloader/ini/RhOS.ini"
echo "== boot RhOS"
$MK -A arm -O linux -T script -C none -n "RhOS boot" -d $S/boot/boot.cmd "$D/switchroot/rhos/boot.scr" > "$R/fontes/mkimage.log"
cp "$SNAP/switchroot/sgo/bl31.bin" "$SNAP/switchroot/sgo/oled.dtb" "$D/switchroot/rhos/"   # audited ATF 13 + OLED DTB (old card copy)
cp $X/SGO_Diagnostico_BootScript_16/SGO_Diagnostico_BootScript_16/binaries/bl33.bin "$D/switchroot/rhos/bl33.bin"
cp $L/Image "$D/switchroot/rhos/Image"
cp $B/initramfs "$D/switchroot/rhos/initramfs"
cp $S/boot/art/icon_rhos.bmp $S/boot/art/bootlogo_rhos.bmp "$D/switchroot/rhos/"
echo "== Android (LineageOS 22.2 + Play Store), imagens compactadas ao mínimo"
for p in system system_ext product odm vendor; do
  if [ $p = vendor ]; then prev=$OLD/rhos/vendor.img; dst="$D/rhos/vendor.img"; else prev=$OLD/rhos/android/$p.img; dst="$D/rhos/android/$p.img"; fi
  if [ -s "$prev" ] && /sbin/e2fsck -fn "$prev" > /dev/null 2>&1; then cp "$prev" "$dst"; echo "$p.img: reaproveitada do pacote 1.0 (e2fsck ok)"; continue; fi
  cp --sparse=always $L/img-gapps/$p.img /tmp/rhos-$p.img
  /sbin/e2fsck -fy /tmp/rhos-$p.img > /dev/null 2>&1 || true
  /sbin/resize2fs -M /tmp/rhos-$p.img > /dev/null 2>&1 || true
  /sbin/e2fsck -fn /tmp/rhos-$p.img > /dev/null 2>&1 || { echo "$p.img com erro após compactar"; exit 1; }
  if [ $p = vendor ]; then mv /tmp/rhos-$p.img "$D/rhos/vendor.img"; else mv /tmp/rhos-$p.img "$D/rhos/android/$p.img"; fi
done
echo "== runtime Linux"
cp ~/sgo-rootfs/linux.sqfs "$D/rhos/runtimes/linux.sqfs"
for f in $(find "$D" -type f -size +4294967294c); do echo "MAIOR QUE O LIMITE DO FAT32: $f"; exit 1; done
echo "== instalador e documentos"
cp "$HOME/rhos-installer/out/Instalar RhOS.exe" "$R/"
cp $S/boot/LEIA.md "$R/LEIA.md"
cp ~/sgo-rootfs/linux.packages.txt "$R/fontes/runtime-linux-pacotes.txt" 2>/dev/null || true
cp $L/build-manifest.xml "$R/fontes/lineageos-build-manifest.xml" 2>/dev/null || cp /mnt/c/SGO_Work/android/lineage/build-manifest.xml "$R/fontes/lineageos-build-manifest.xml"
(cd /mnt/c/SGO_Work && tar czf "$R/fontes/rhos-2.0-fontes.tar.gz" --exclude='*.pyc' --exclude='sgo-os/boot/art/preview*' sgo-os scripts)
cp -r $X/SGO_Diagnostico_BootScript_16/SGO_Diagnostico_BootScript_16/Licenses "$R/fontes/Licencas_UBoot"
(cd "$R/dados" && find . -type f ! -name SHA256SUMS.txt | sort | xargs -d '\n' sha256sum > SHA256SUMS.txt)
du -sh "$R" "$D"; ls -la "$R"
grep -E "Image|initramfs|boot.scr|linux.sqfs|vendor.img|product.img" "$R/dados/SHA256SUMS.txt"
echo RELEASE_DONE
