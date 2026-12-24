#!/bin/bash
# Monta a BIOS livre do DS (src/core/nds/bios/bios.c) nas duas CPUs e grava src/core/nds/bios_livre.hpp. Só é preciso rodar
# de novo se o bios.c mudar. Precisa do devkitARM (na nuvem: /opt/devkitpro/devkitARM).
set -euo pipefail
cd "$(dirname "$0")/.."
G=${DEVKITARM:-/opt/devkitpro/devkitARM}/bin/arm-none-eabi-
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
python3 - > "$T/tabelas.h" <<'P'
from math import sin, pi
def tab(t, n, v): print(f"static const {t} {n}[] = {{{','.join(map(str, v))}}};")
tab("u16", "kSeno", [int(sin(i * pi / 128) * 32767 + .5) for i in range(64)])
tab("u16", "kTom", [int(65536 * 2 ** (i / 768) - 65536 + .5) for i in range(768)])
def vol(i):   # décimos de dB abaixo do máximo, já com o divisor do canal (1, 2, 4 ou 16)
    d = i - 723
    return 0 if i == 0 else min(127, int(127 * 10 ** (d / 200) * (1 if d >= -60 else 2 if d >= -120 else 4 if d >= -240 else 16) + .5))
tab("u8", "kVolume", [vol(i) for i in range(724)])
P
monta() {   # nome cpu base definição
    "${G}gcc" -mcpu="$2" -mthumb -mthumb-interwork -Os -ffreestanding -fno-tree-loop-distribute-patterns -fomit-frame-pointer -nostdlib -I"$T" $4 \
        -Wl,--section-start=.vetores="$3" -Wl,--no-warn-rwx-segments,-T,"$T/liga.ld" src/core/nds/bios/bios.c -o "$T/$1.elf"
    "${G}objcopy" -O binary "$T/$1.elf" "$T/$1.bin"
}
for x in "arm9 arm946e-s 0xFFFF0000 -DARM9" "arm7 arm7tdmi 0 -DARM7"; do
    set -- $x
    echo "SECTIONS { . = $3; .tudo : { *(.vetores) *(.text*) *(.rodata*) *(.data*) *(.bss*) } /DISCARD/ : { *(*) } }" > "$T/liga.ld"
    monta $1 $2 $3 $4
done
python3 - "$T" > src/core/nds/bios_livre.hpp <<'P'
import sys, struct
print("// Gerado por tools/gerar-bios-nds.sh a partir de bios/bios.c (nosso): não edite à mão.\n#pragma once\n#include <cstdint>\n\nnamespace rhemu::nds {")
for n in ("arm9", "arm7"):
    b = open(f"{sys.argv[1]}/{n}.bin", "rb").read(); b += bytes(-len(b) % 4)
    w = struct.unpack(f"<{len(b) // 4}I", b)
    print(f"inline constexpr uint32_t kBios{n.capitalize()}[{len(w)}] = {{")
    for i in range(0, len(w), 12): print("    " + " ".join(f"0x{x:X}," for x in w[i:i + 12]))
    print("};")
print("}  // namespace rhemu::nds")
P
ls -l "$T"/*.bin
