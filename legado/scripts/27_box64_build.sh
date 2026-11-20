#!/bin/bash
# Cross-builds Box64 (with BOX32, needed for the 32-bit Steam client) for Tegra X1 / Ubuntu 24.04 arm64.
set -uo pipefail
S=~/sgo-box64/src; B=~/sgo-box64/build
command -v aarch64-linux-gnu-gcc >/dev/null || { echo "falta aarch64-linux-gnu-gcc"; exit 1; }
rm -rf $B; mkdir -p $B; cd $B
cmake $S -DTEGRAX1=1 -DBOX32=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc -DCMAKE_ASM_COMPILER=aarch64-linux-gnu-gcc \
  -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 -DNOGIT=1 > cmake.log 2>&1 || { tail -20 cmake.log; exit 1; }
make -j12 > make.log 2>&1 || { grep -n "error" make.log | head; tail -15 make.log; exit 1; }
aarch64-linux-gnu-strip -o box64.stripped box64
file box64.stripped; ls -l box64 box64.stripped; sha256sum box64.stripped
ls $B | head -30
echo BOX64_DONE
