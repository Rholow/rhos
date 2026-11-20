#!/bin/bash
# Loop/device-mapper fix (1.0.1): rebuild userspace + initramfs, VM boot test, patch the release in place.
set -euo pipefail
R=/mnt/c/SGO_Work/release/RhOS_1.0; B=~/sgo-os-build
bash /mnt/c/SGO_Work/sgo-os/build.sh > /tmp/build68.log 2>&1 || { grep -E 'error|warning' /tmp/build68.log | head -20; tail -5 /tmp/build68.log; exit 1; }
grep -cE 'warning' /tmp/build68.log || true
bash /mnt/c/SGO_Work/sgo-os/tests/test_boot_vm.sh 2>&1 | tail -3
cp $B/initramfs $R/dados/sd/switchroot/rhos/initramfs
cd $R/dados
H=$(sha256sum sd/switchroot/rhos/initramfs | cut -d' ' -f1)
sed -i -E "s#^[0-9a-f]{64}(  \./sd/switchroot/rhos/initramfs)\$#$H\1#" SHA256SUMS.txt
sha256sum --quiet -c SHA256SUMS.txt && echo "SHA-256: todos conferem"
echo "initramfs $H"
echo FIX68_DONE
