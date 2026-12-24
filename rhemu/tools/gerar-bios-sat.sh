#!/bin/bash
# Monta a BIOS livre do Saturn (src/core/sat/bios) e grava src/core/sat/bios_livre.hpp. Só é preciso rodar de novo se ela mudar.
# Precisa do sh-elf-gcc (apt install gcc-sh-elf). COPIA=arquivo.bin grava também a imagem de 512 KB (para outro emulador).
set -euo pipefail
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
echo 'SECTIONS { . = 0; .tudo : { *(.vetores) *(.text*) *(.rodata*) } /DISCARD/ : { *(.comment*) } }' > "$T/liga.ld"
sh-elf-gcc -m2 -mb -Os -Wall -Wextra -ffreestanding -fno-tree-loop-distribute-patterns -fomit-frame-pointer -fno-pic -nostdlib -Wl,-T,"$T/liga.ld" \
    src/core/sat/bios/inicio.s src/core/sat/bios/bios.c -lgcc -o "$T/b.elf"
if sh-elf-size -A "$T/b.elf" | awk '/\.(data|bss)/ && $2 { r = 1 } END { exit !r }'; then echo "a BIOS mora em ROM: não pode ter dados graváveis"; exit 1; fi
sh-elf-objcopy -O binary -j .tudo "$T/b.elf" "$T/b.bin"
python3 -I - "$T/b.bin" "${COPIA:-}" > src/core/sat/bios_livre.hpp <<'P'
import struct, sys
b = open(sys.argv[1], "rb").read(); b += bytes(-len(b) % 4)
if sys.argv[2]: open(sys.argv[2], "wb").write(b + bytes(0x80000 - len(b)))
w = struct.unpack(f">{len(b) // 4}I", b)
print("// Gerado por tools/gerar-bios-sat.sh a partir de bios/ (nosso): não edite à mão. Palavras na ordem do Saturn (o byte mais alto primeiro).\n#pragma once\n#include <cstdint>\n\nnamespace rhemu::sat {")
print(f"inline constexpr uint32_t kBiosSat[{len(w)}] = {{")
for i in range(0, len(w), 12): print("    " + " ".join(f"0x{x:X}," for x in w[i:i + 12]))
print("};\n}  // namespace rhemu::sat")
P
ls -l "$T/b.bin"
