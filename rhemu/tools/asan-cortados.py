#!/usr/bin/env python3
"""Do log do ctest com --stop-time, as linhas dos testes que falharam de verdade (D-240). Um "Timeout" abaixo do limite
do próprio teste foi a hora de parar que cortou, e não conta.
Uso: asan-cortados.py testes.json ctest.log   (testes.json = ctest --show-only=json-v1)"""
import json
import re
import sys

PADRAO = 1800.0  # o --timeout do compilar.sh asan


def ruins(testes, log):
    limite = {t["name"]: float(p["value"]) for t in testes["tests"] for p in t.get("properties", []) if p["name"] == "TIMEOUT"}
    for linha in log.splitlines():
        m = re.search(r"Test +#\d+: (\S+) .*\*\*\*(.*?)\s+([\d.]+) sec", linha)
        if not m or m[2].startswith("Skipped"):
            continue
        if m[2].startswith("Timeout") and float(m[3]) < limite.get(m[1], PADRAO):
            continue
        yield linha


if __name__ == "__main__":
    with open(sys.argv[1], encoding="utf-8") as a, open(sys.argv[2], encoding="utf-8", errors="replace") as b:
        print("\n".join(ruins(json.load(a), b.read())))
