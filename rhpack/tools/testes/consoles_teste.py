#!/usr/bin/env python3
"""Testa o tools/consoles.py: arquivo do rhemu, erros, textos e a comparação com o código."""
import json
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import consoles  # noqa: E402

falhas = []


def confere(cond, txt, extra=""):
    print(("ok    " if cond else "FALHA ") + txt)
    if not cond:
        print(extra)
        falhas.append(txt)


C = {"id": "nes", "nome": "NES", "pasta": "nes", "extensoes": [".nes"], "pronto": True}
with tempfile.TemporaryDirectory() as t:
    j = Path(t) / "consoles.json"

    def ler(consoles_, formato=1, bruto=None):
        j.write_text(bruto or json.dumps({"formato": formato, "consoles": consoles_}), encoding="utf-8")
        try:
            return consoles.carregar(j)
        except consoles.ErroConsoles as e:
            return str(e), None

    try:
        consoles.carregar(Path(t) / "nao-existe.json")
        confere(False, "sem o arquivo do rhemu: para")
    except consoles.ErroConsoles:
        confere(True, "sem o arquivo do rhemu: para")
    cs_git, arq_git = consoles.carregar()
    confere(arq_git == consoles.DO_RHEMU and any(c["pronto"] for c in cs_git), "o rhemu/consoles.json do git é lido")
    cs, arq = ler([C, {**C, "id": "n64", "nome": "Nintendo 64", "pasta": "n64", "pronto": False}])
    confere(arq == j, "com o arquivo do rhemu: usa ele")
    confere(consoles.pastas(cs) == ["switch/rhemu/jogos/nes"], "só o que está pronto ganha pasta")
    confere("NES (.nes)" in consoles.texto_prontos(cs) and "Nintendo 64" not in consoles.texto_prontos(cs), "texto dos prontos")
    confere("Nintendo 64." in consoles.texto_em_breve(cs) and "NES" not in consoles.texto_em_breve(cs), "texto dos (em breve)")
    confere("Chegam na v0.5 do RH Pack." in consoles.texto_em_breve(cs, "0.3").replace("\n ", ""), "em breve: não antes da v0.5 (D4-77)")
    confere("Chegam na v0.6 do RH Pack." in consoles.texto_em_breve(cs, "0.5").replace("\n ", ""), "em breve: na versão seguinte")
    confere(consoles.proxima("v0.9") == "v0.10" and consoles.proxima("x") == "", "versão seguinte")
    confere("já rodam" in consoles.texto_em_breve(ler([C])[0]), "nada em breve")
    for nome, arg in (("JSON quebrado", {"consoles_": [], "bruto": "{"}), ("formato 2", {"consoles_": [C], "formato": 2}),
                      ("nenhum pronto", {"consoles_": [{**C, "pronto": False}]}), ("pasta com barra", {"consoles_": [{**C, "pasta": "../x"}]}),
                      ("pronto que não é true/false", {"consoles_": [{**C, "pronto": "sim"}]}), ("pasta repetida", {"consoles_": [C, {**C, "id": "x"}]}),
                      ("campo faltando", {"consoles_": [{"id": "nes"}]})):
        confere(ler(**arg)[1] is None, f"{nome}: para")
    cpp = Path(t) / "s.cpp"
    cpp.write_text('{"nes", "NES", "NES", "nes", ".nes", "2a03", false, true, false, ""},\n'
                   '{"nds", "Nintendo DS", "DS", "nds", ".nds", "arm946e-s", false, true, false, "x"},\n')
    d = consoles.diferencas([C], cpp)
    confere(len(d) == 2 and "nds: falta" in d[0] and d[1].startswith("nes:"), "diferença com o código (e lê o arm946e-s)", d)
print(f"{len(falhas)} falha(s)")
sys.exit(1 if falhas else 0)
