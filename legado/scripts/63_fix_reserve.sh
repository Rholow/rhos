#!/bin/bash
# Fast volume reservation fix: rebuild init/initramfs and the installer, then patch the RhOS 1.0 release in place.
set -euo pipefail
R=/mnt/c/SGO_Work/release/RhOS_1.0; B=~/sgo-os-build
tasklist.exe 2>/dev/null | grep -qi "Instalar RhOS" && { echo "ERRO: feche o instalador antes"; exit 1; }
bash /mnt/c/SGO_Work/sgo-os/build.sh > /tmp/build63.log 2>&1 || { tail -20 /tmp/build63.log; exit 1; }
grep -a -c "lazy_journal_init" $B/initramfs && { echo "ERRO: initramfs antigo"; exit 1; } || true
bash /mnt/c/SGO_Work/scripts/49_installer_build.sh | tail -3
cp $B/initramfs $R/dados/sd/switchroot/rhos/initramfs
cp "$HOME/rhos-installer/out/Instalar RhOS.exe" "$R/"
cd $R/dados
H=$(sha256sum sd/switchroot/rhos/initramfs | cut -d' ' -f1)
sed -i -E "s#^[0-9a-f]{64}(  \./sd/switchroot/rhos/initramfs)\$#$H\1#" SHA256SUMS.txt
grep initramfs SHA256SUMS.txt
sha256sum --quiet -c SHA256SUMS.txt && echo "SHA-256: todos conferem"
sha256sum "$R/Instalar RhOS.exe"
echo FIX63_DONE
