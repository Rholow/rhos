#!/bin/bash
# Busca somente leitura por artefatos do SGO dentro do WSL.
echo "== home =="; ls -la ~ | head -60
echo "== candidatos =="
find / -xdev \( -path /proc -o -path /sys -o -path /usr -o -path /var/lib -o -path /snap \) -prune -o \
  \( -iname 'SGO_Candidato*' -o -iname 'sgo-toolchain*' -o -iname 'sgo-gcc9*' -o -iname 'sgo-uboot*' -o -iname 'sgo-atf*' -o -iname 'sgo-kernel*' -o -iname 'SGO_Prepar*' -o -iname 'SGO_DevBase*' -o -iname 'SGO_Integracao*' -o -name 'oled.dtb' -o -name 'aarch64-buildroot-linux-gnu-gcc' -o -name 'mkimage' -o -name 'nvgpu.ko' -o -iname '*l4t-kernel*' \) -print 2>/dev/null | head -60
echo "== Image grandes =="
find / -xdev \( -path /proc -o -path /sys -o -path /usr -o -path /snap \) -prune -o -type f -name 'Image' -size +5M -printf '%s %p\n' 2>/dev/null | head
echo "== ferramentas =="
for t in qemu-system-aarch64 aarch64-linux-gnu-gcc mkimage dtc cpio python3 gcc-aarch64-linux-gnu; do printf '%s: ' $t; command -v $t || echo NAO; done
python3 --version; nproc; free -g | head -2
