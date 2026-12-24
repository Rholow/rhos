#!/usr/bin/env python3
"""Gera src/core/n64/saves.inc: o tipo de save de cada jogo do N64, pelas letras do cabeçalho.

Entrada: mia/medium/nintendo-64.cpp do ares (ISC, docs/origem.md). Uso: gerar-saves-n64.py nintendo-64.cpp > saves.inc
"""
import re
import sys

tipos = {1: set(), 2: set(), 3: set(), 4: set()}
for m in re.finditer(r'if\(id == "(\w{3})"\) *\{([^}]*)\}', open(sys.argv[1], encoding="utf-8").read()):
    jogo, faz = m.groups()
    for k, r in {1: r"eeprom *= *512", 2: r"eeprom *= *2_KiB", 3: r"sram *= *(32_KiB|96_KiB)", 4: r"flash *= *128_KiB"}.items():
        if re.search(r, faz):
            tipos[k].add(jogo)
print("// Gerado por tools/gerar-saves-n64.py a partir do ares (ISC): as três letras do jogo, por tipo de save.")
for k, nome in ((1, "kEeprom512"), (2, "kEeprom2k"), (3, "kSram"), (4, "kFlash")):
    texto = "".join(sorted(tipos[k]))
    print(f"constexpr char {nome}[] =")
    partes = [texto[i:i + 144] for i in range(0, len(texto), 144)]
    print("\n".join(f'    "{p}"' for p in partes) + ";")
