#!/bin/bash
# Monta a BIOS livre do Dreamcast (src/core/dc/bios/bios.s) e grava src/core/dc/bios_livre.hpp, com a fonte de domínio público
# de third_party/font8x8. Só é preciso rodar de novo se o bios.s mudar. Precisa do sh4-linux-gnu-gcc (apt install gcc-sh4-linux-gnu).
set -euo pipefail
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
sh4-linux-gnu-as -little -o "$T/b.o" src/core/dc/bios/bios.s
sh4-linux-gnu-objcopy -O binary -j .text "$T/b.o" "$T/b.bin"
python3 -I - "$T/b.bin" > src/core/dc/bios_livre.hpp <<'P'
import re, struct, sys
b = open(sys.argv[1], "rb").read(); b += bytes(-len(b) % 4)
w = struct.unpack(f"<{len(b) // 4}I", b)
print("// Gerado por tools/gerar-bios-dc.sh a partir de bios/bios.s (nosso): não edite à mão. A fonte é a font8x8 (domínio público).\n#pragma once\n#include <cstdint>\n\nnamespace rhemu::dc {")
print(f"inline constexpr uint32_t kBiosSh4[{len(w)}] = {{")
for i in range(0, len(w), 12): print("    " + " ".join(f"0x{x:X}," for x in w[i:i + 12]))
print("};\n// ASCII 0x20 a 0x7F e Latin-1 0xA0 a 0xFF, 8 linhas cada; o bit 0 é o ponto da esquerda.")
l = []
for arq, de in (("font8x8_basic.h", 32), ("font8x8_ext_latin.h", 0)):
    t = open("third_party/font8x8/" + arq, encoding="utf-8", errors="replace").read()
    g = [[int(x, 16) for x in m.split(",")[:8]] for m in re.findall(r"\{\s*(0x[0-9A-Fa-f]{2}\s*(?:,\s*0x[0-9A-Fa-f]{2}\s*){7})\}", t)]
    l += g[de:de + 96]
assert len(l) == 192
print("inline constexpr uint8_t kFonteDc[192][8] = {")
for i in range(0, 192, 6): print("    " + " ".join("{" + ", ".join(map(str, g)) + "}," for g in l[i:i + 6]))
print("};\n}  // namespace rhemu::dc")
P
ls -l "$T/b.bin"
