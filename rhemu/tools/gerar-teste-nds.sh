#!/bin/bash
# Monta a nossa ROM de teste do DS (tests/dados/nds.c) e grava tests/dados/nds.hpp. Só é preciso rodar de novo se o nds.c
# mudar. Precisa do devkitARM (na nuvem: /opt/devkitpro/devkitARM). Uso: tools/gerar-teste-nds.sh [cópia .nds]
set -euo pipefail
cd "$(dirname "$0")/.."
G=${DEVKITARM:-/opt/devkitpro/devkitARM}/bin/arm-none-eabi-
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
for x in "9 arm946e-s 0x02000000" "7 arm7tdmi 0x02380000"; do
    set -- $x
    echo "ENTRY(inicio) SECTIONS { . = $3; .tudo : { *(.inicio) *(.text*) *(.rodata*) *(.data*) } .bss (NOLOAD) : { *(.bss*) } /DISCARD/ : { *(*) } }" > "$T/liga.ld"
    "${G}gcc" -mcpu="$2" -mthumb -mthumb-interwork -Os -Wall -ffreestanding -fno-tree-loop-distribute-patterns -fomit-frame-pointer -nostdlib -DARM"$1" \
        -Wl,--no-warn-rwx-segments,-T,"$T/liga.ld" tests/dados/nds.c -lgcc -o "$T/$1.elf"
    "${G}objcopy" -O binary -j .tudo "$T/$1.elf" "$T/$1.bin"
done
python3 - "$T" > tests/dados/nds.hpp <<'P'
import sys, struct
a, b = (open(f"{sys.argv[1]}/{n}.bin", "rb").read() for n in "97")
a += bytes(-len(a) % 512); b += bytes(-len(b) % 512)
h = bytearray(512)
h[0:12] = b"TESTE RHEMU "; h[12:16] = b"####"; h[0x14] = 0
struct.pack_into("<8I", h, 0x20, 512, 0x02000000, 0x02000000, len(a), 512 + len(a), 0x02380000, 0x02380000, len(b))
struct.pack_into("<2I", h, 0x60, 0x00586000, 0x001808F8)
struct.pack_into("<2I", h, 0x80, 512 + len(a) + len(b), 0x200)
def crc(d):
    c = 0xFFFF
    for x in d:
        c ^= x
        for _ in range(8): c = c >> 1 ^ 0xA001 if c & 1 else c >> 1
    return c
struct.pack_into("<H", h, 0x15E, crc(h[:0x15E]))
r = bytes(h) + a + b
open(f"{sys.argv[1]}/t.nds", "wb").write(r)
r += bytes(-len(r) % 4)
w = struct.unpack(f"<{len(r) // 4}I", r)
while w[-1] == 0: w = w[:-1]
print("// Gerado por tools/gerar-teste-nds.sh a partir de nds.c (nosso): não edite à mão.\n#pragma once\n#include <cstdint>\n")
print(f"inline constexpr uint32_t kRomNds[{len(w)}] = {{")
for i in range(0, len(w), 14): print("    " + " ".join(f"0x{x:X}," for x in w[i:i + 14]))
print("};")
P
[ -z "${COPIA:-}" ] || cp "$T/t.nds" "$COPIA"
ls -l tests/dados/nds.hpp
