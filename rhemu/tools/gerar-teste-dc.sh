#!/bin/bash
# Monta o nosso programa de teste do Dreamcast (tests/dados/dc.c) e grava tests/dados/dc.hpp. Só é preciso rodar de novo se o
# dc.c mudar. Precisa do sh-elf-gcc (apt install gcc-sh-elf). Uso: [COPIA=teste.elf] tools/gerar-teste-dc.sh
#   tools/gerar-teste-dc.sh mmu: o mesmo com o teste da MMU (dc-mmu.c, grava dc-mmu.hpp)
#   tools/gerar-teste-dc.sh telas: o dc.c pintando uma tela enquanto mostra a outra, sem parar (dc-telas.hpp, do teste_otimizacoes)
#   tools/gerar-teste-dc.sh chd build/teste_dc: embala o GD-ROM do teste com o chdman (mame-tools) e grava tests/dados/dc-chd.hpp
set -euo pipefail
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
if [ "${1:-}" = chd ]; then
    "$2" gdi "$T" > /dev/null
    chdman createcd -i "$T/teste.gdi" -o "$T/teste.chd" > /dev/null 2>&1
    { echo '// Gerado por tools/gerar-teste-dc.sh: o GD-ROM do teste (dc_disco.hpp) embalado pelo chdman do MAME, em base64.'
      echo '#pragma once'; echo 'inline const char* const kChdDc[] = {'; base64 -w 200 "$T/teste.chd" | sed 's/.*/"&",/'; echo '};'; } > tests/dados/dc-chd.hpp
    ls -l tests/dados/dc-chd.hpp; exit
fi
P=dc N=kProgramaDc F=dc D=()
[ "${1:-}" != mmu ] || P=dc-mmu N=kProgramaDcMmu F=dc-mmu   # o teste da MMU: tests/dados/dc-mmu.c
[ "${1:-}" != telas ] || P=dc-telas N=kProgramaDcTelas D=(-DDUAS_TELAS)
echo "ENTRY(inicio) SECTIONS { . = 0x8C010000; .tudo : { inicio = .; *(.inicio) *(.text*) *(.rodata*) *(.data*) *(.bss*) *(COMMON) fim_do_programa = .; } /DISCARD/ : { *(*) } }" > "$T/liga.ld"
sh-elf-gcc "${D[@]}" -fno-leading-underscore -ml -m4-single -O2 -Wall -Wno-misleading-indentation -ffreestanding -fno-pic -fno-pie -no-pie -fno-stack-protector -fno-tree-loop-distribute-patterns -fomit-frame-pointer -nostdlib -static \
    -Wl,--no-warn-rwx-segments,--build-id=none,-T,"$T/liga.ld" tests/dados/$F.c -o "$T/t.elf"
sh-elf-objcopy -O binary -j .tudo "$T/t.elf" "$T/t.bin"
python3 -I - "$T/t.bin" $F $N > tests/dados/$P.hpp <<'P'
import struct, sys
b = open(sys.argv[1], "rb").read().rstrip(b"\0"); b += bytes(-len(b) % 4)
w = struct.unpack(f"<{len(b) // 4}I", b)
print(f"// Gerado por tools/gerar-teste-dc.sh a partir de {sys.argv[2]}.c (nosso): não edite à mão. Carrega e começa em 0x8C010000.\n#pragma once\n#include <cstdint>\n")
print(f"inline constexpr uint32_t {sys.argv[3]}[{len(w)}] = {{")
i = 0
while i < len(w):
    print("    " + " ".join(f"0x{x:X}," for x in w[i:i + 14])); i += 14
print("};")
P
[ -z "${COPIA:-}" ] || cp "$T/t.elf" "$COPIA"
ls -l tests/dados/$P.hpp
