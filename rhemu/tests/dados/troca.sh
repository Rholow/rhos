#!/bin/bash
# Monta troca.hpp a partir de ps1-troca.c, ps2-troca.c e dc-troca.c, os programas do teste da troca de disco (D-387). Só para quem
# mudar um deles: o .hpp vai no git. Precisa dos pacotes gcc-mipsel-linux-gnu e gcc-sh-elf.
set -euo pipefail
cd "$(dirname "$0")"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
M="mipsel-linux-gnu-gcc -mno-abicalls -fno-pic -G0 -ffreestanding -nostdlib -mno-shared -fno-builtin -fno-toplevel-reorder -Wall -Wl,--build-id=none -Wl,-z,max-page-size=4096 -Wl,-e_start"
L='.reginfo .MIPS.abiflags .pdr .comment .gnu.attributes .note*'
echo "ENTRY(_start) SECTIONS { . = END; .tudo : { *(.text.inicio) *(.text*) *(.rodata*) *(.data*) *(.sdata*) *(.sbss*) *(.bss*) *(COMMON) } /DISCARD/ : { *(*) } }" > "$T/base.ld"
sed 's/END/0x80010000/' "$T/base.ld" > "$T/ps1.ld"; sed 's/END/0x100000/' "$T/base.ld" > "$T/ps2.ld"
$M -Os -march=r3000 -mfp32 -msoft-float -Wl,-T,"$T/ps1.ld" -o "$T/ps1.elf" ps1-troca.c
$M -O2 -march=r5900 -mabi=32 -mfp32 -msingle-float -mhard-float -fno-tree-vectorize -Wl,-T,"$T/ps2.ld" -o "$T/ps2.elf" ps2-troca.c
echo "ENTRY(inicio) SECTIONS { . = 0x8C010000; .tudo : { inicio = .; *(.inicio) *(.text*) *(.rodata*) *(.data*) *(.bss*) *(COMMON) } /DISCARD/ : { *(*) } }" > "$T/dc.ld"
sh-elf-gcc -fno-leading-underscore -ml -m4-single -O2 -Wall -ffreestanding -fno-pic -fno-pie -no-pie -fno-stack-protector -fno-tree-loop-distribute-patterns -fomit-frame-pointer -nostdlib -static \
    -Wl,--no-warn-rwx-segments,--build-id=none,-T,"$T/dc.ld" dc-troca.c -o "$T/dc.elf"
for c in ps1 ps2; do mipsel-linux-gnu-objcopy -O binary -j .tudo "$T/$c.elf" "$T/$c.bin"; done
sh-elf-objcopy -O binary -j .tudo "$T/dc.elf" "$T/dc.bin"
python3 -I - "$T" > troca.hpp <<'P'
import struct, sys
print("// Montado por troca.sh a partir de ps1-troca.c, ps2-troca.c e dc-troca.c (nossos): não edite à mão. Cada programa vai inteiro para o\n// endereço de partida: 0x80010000, 0x100000 e 0x8C010000.\n#pragma once\n#include <cstdint>")
for c, n in ("ps1", "kTrocaPs1"), ("ps2", "kTrocaPs2"), ("dc", "kTrocaDc"):
    b = open(f"{sys.argv[1]}/{c}.bin", "rb").read(); b += bytes(-len(b) % 4)
    w = struct.unpack(f"<{len(b) // 4}I", b)
    print(f"\ninline constexpr uint32_t {n}[{len(w)}] = {{")
    for k in range(0, len(w), 14): print("    " + " ".join(f"0x{x:X}," for x in w[k:k + 14]))
    print("};")
P
ls -l troca.hpp
