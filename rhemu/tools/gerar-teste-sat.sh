#!/bin/bash
# Monta o nosso programa de teste do Saturn (tests/dados/sat.c) e o do cartucho de ROM (sat-cart.c) e o das memórias lentas (sat-espera.c) e grava os .hpp. Só é preciso rodar de novo se o
# sat.c, o sat-cart.c ou o sat-espera.c mudar. Precisa do sh-elf-gcc (apt install gcc-sh-elf). Uso: [COPIA=teste.elf] tools/gerar-teste-sat.sh
#   tools/gerar-teste-sat.sh chd build/teste_sat: embala o CD do teste com o chdman (mame-tools) e grava tests/dados/sat-chd.hpp
set -euo pipefail
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
if [ "${1:-}" = chd ]; then
    "$2" cue "$T" > /dev/null
    chdman createcd -i "$T/teste.cue" -o "$T/teste.chd" > /dev/null 2>&1
    { echo '// Gerado por tools/gerar-teste-sat.sh: o CD do teste (sat_disco.hpp) embalado pelo chdman do MAME, em base64.'
      echo '#pragma once'; echo 'inline const char* const kChdSat[] = {'; base64 -w 200 "$T/teste.chd" | sed 's/.*/"&",/'; echo '};'; } > tests/dados/sat-chd.hpp
    ls -l tests/dados/sat-chd.hpp; exit
fi
echo "ENTRY(inicio) SECTIONS { . = 0x06004000; .tudo : { inicio = .; *(.inicio) *(.text*) *(.rodata*) *(.data*) } .bss (NOLOAD) : { *(.bss*) *(COMMON) } /DISCARD/ : { *(*) } }" > "$T/liga.ld"
montar() {   # programa, nome da tabela
sh-elf-gcc -m2 -mb -O2 -Wall -Wno-misleading-indentation -Wno-parentheses -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast -ffreestanding -fno-pic -fno-stack-protector -fno-tree-loop-distribute-patterns -fomit-frame-pointer \
    -nostdlib -static -Wl,--no-warn-rwx-segments,--build-id=none,-T,"$T/liga.ld" "tests/dados/$1.c" -lgcc -o "$T/$1.elf"
sh-elf-objcopy -O binary -j .tudo "$T/$1.elf" "$T/t.bin"
python3 -I - "$T/t.bin" "$1" "$2" > "tests/dados/$1.hpp" <<'P'
import struct, sys
b = open(sys.argv[1], "rb").read(); b += bytes(-len(b) % 4)
w = struct.unpack(f">{len(b) // 4}I", b)
print(f"// Gerado por tools/gerar-teste-sat.sh a partir de {sys.argv[2]}.c (nosso): não edite à mão. Palavras na ordem do Saturn; começa em 0x06004000.\n#pragma once\n#include <cstdint>\n")
print(f"inline constexpr uint32_t {sys.argv[3]}[{len(w)}] = {{")
for i in range(0, len(w), 14): print("    " + " ".join(f"0x{x:X}," for x in w[i:i + 14]))
print("};")
P
}
montar sat kProgramaSat
montar sat-cart kCartSat
montar sat-espera kEsperaSat
[ -z "${COPIA:-}" ] || cp "$T/sat.elf" "$COPIA"
ls -l tests/dados/sat.hpp tests/dados/sat-cart.hpp tests/dados/sat-espera.hpp
