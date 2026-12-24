#!/usr/bin/env python3
"""RH Transfer: gera source/consoles_rhemu.h a partir do rhemu/consoles.json (destino "Jogos do RH-Emu").

O consoles.json é gerado pelo build do RH-Emu (não é editado à mão); aqui só se lê. Rodado pelo compilar.sh e
pelos testes do PC, antes de compilar. Uso: python3 -I gerar-consoles.py [consoles.json] [saída.h]
"""
import json
import re
import sys
from pathlib import Path

APP = Path(__file__).resolve().parent
ENTRADA = Path(sys.argv[1]) if len(sys.argv) > 1 else APP.parent.parent.parent / "rhemu" / "consoles.json"
SAIDA = Path(sys.argv[2]) if len(sys.argv) > 2 else APP / "source" / "consoles_rhemu.h"


def c(s: str) -> str:
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def main():
    d = json.loads(ENTRADA.read_text(encoding="utf-8"))
    linhas, pagina = [], []
    for k in d["consoles"]:
        if not re.fullmatch(r"[a-z0-9]+", k["id"]) or not re.fullmatch(r"[a-z0-9]+", k["pasta"]):
            raise SystemExit(f"console com id ou pasta inválidos: {k}")
        exts = [e.lower() for e in k["extensoes"]]
        if not all(re.fullmatch(r"\.[a-z0-9]+", e) for e in exts):
            raise SystemExit(f"extensão inválida em {k['id']}: {exts}")
        pronto = bool(k.get("pronto"))
        linhas.append(f"    {{ {c(k['id'])}, {c(k['nome'])}, {c(k['pasta'])}, {c(' ' + ' '.join(exts) + ' ')}, "
                      f"{'true' if pronto else 'false'} }},")
        pagina.append({"id": k["id"], "nome": k["nome"], "pasta": k["pasta"], "ext": exts, "pronto": pronto})
    js = json.dumps(pagina, ensure_ascii=False, separators=(",", ":"))
    SAIDA.write_text(
        "// Gerado pelo gerar-consoles.py a partir do rhemu/consoles.json: não edite à mão.\n"
        "#pragma once\n#include \"destinos.h\"   // ConsoleRhemu\n\n"
        "static const ConsoleRhemu g_consoles_rhemu[] = {\n" + "\n".join(linhas) + "\n};\n"
        "#define N_CONSOLES_RHEMU (int)(sizeof g_consoles_rhemu / sizeof g_consoles_rhemu[0])\n\n"
        "// A mesma lista para a página (GET /api/consoles).\n"
        f"static const char g_consoles_rhemu_json[] = {c(js)};\n", encoding="utf-8")
    print(f"{SAIDA.name}: {len(linhas)} consoles do {ENTRADA.name}")


if __name__ == "__main__":
    main()
