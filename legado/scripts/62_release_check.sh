#!/bin/bash
R=/mnt/c/SGO_Work/release/RhOS_1.0
cd $R/dados
echo "arquivos: $(grep -c . SHA256SUMS.txt)"; du -sh $R | cut -f1
sha256sum --quiet -c SHA256SUMS.txt && echo "SHA-256: todos conferem"
grep -E '\./sd/(sgo/|switchroot/sgo)' SHA256SUMS.txt && echo "ERRO: caminhos sgo" || echo "caminhos: só rhos/"
for f in sd/bootloader/hekate_ipl.ini sd/bootloader/ini/RhOS.ini sd/hekate_ctcaer_6.5.5.bin sd/payload.bin sd/switchroot/rhos/{Image,initramfs,boot.scr,bl31.bin,bl33.bin,oled.dtb,icon_rhos.bmp,bootlogo_rhos.bmp} sd/rhos/vendor.img sd/rhos/runtimes/linux.sqfs sd/rhos/android/{system,system_ext,product,odm}.img; do [ -s "$f" ] || echo "FALTA $f"; done
/sbin/debugfs -R "ls /priv-app" sd/rhos/android/product.img 2>/dev/null | tr -s ' ' '\n' | grep -ciE '^aurora' | sed 's/^/aurora: /'
/sbin/debugfs -R "ls /priv-app" sd/rhos/android/product.img 2>/dev/null | tr -s ' ' '\n' | grep -E '^(Phonesky|GmsCore)$' | tr '\n' ' '; echo
grep -a -c "rhos/wifi.conf" sd/switchroot/rhos/initramfs > /dev/null && echo "initramfs usa rhos/"
cat sd/bootloader/ini/RhOS.ini
ls -la $R
