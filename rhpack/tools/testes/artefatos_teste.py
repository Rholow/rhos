#!/usr/bin/env python3
"""Testa o tools/artefatos.py contra uma API do GitHub falsa (nada sai para a internet)."""
import json
import os
import subprocess
import sys
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

ALVO = Path(__file__).resolve().parent.parent / "artefatos.py"
QUOTA = ("Failed to CreateArtifact: Artifact storage quota has been hit. Unable to upload any new artifacts. "
         "Usage is recalculated every 6-12 hours.")
E = {}


class Pedido(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def responder(self, codigo, corpo=None):
        b = b"" if corpo is None else json.dumps(corpo).encode()
        self.send_response(codigo)
        self.send_header("Content-Length", str(len(b)))
        self.end_headers()
        self.wfile.write(b)

    def do_GET(self):
        u = urlparse(self.path)
        q = parse_qs(u.query)
        p = u.path.removeprefix("/repos/dono/repo/")
        ini = (int(q.get("page", ["1"])[0]) - 1) * 100
        if E.get("fora"):
            return self.responder(500, {"message": "erro"})
        if p == "actions/artifacts":
            return self.responder(200, {"artifacts": E["artifacts"][ini:ini + 100]})
        if p == "actions/runs/99/jobs":
            return self.responder(200, {"jobs": [{"id": 7, "name": "Limpar"}, {"id": 8, "name": "Gerar forwarders (todos)"}]})
        if p.startswith("actions/runs/"):
            s = E["runs"].get(p.rsplit("/", 1)[-1])
            return self.responder(200, {"status": s[0], "created_at": s[1]}) if s else self.responder(404, {})
        if p == "check-runs/8/annotations":
            return self.responder(200, [{"message": m} for m in E["anotacoes"]])
        self.responder(404, {})

    def do_DELETE(self):
        E["apagados"].append(int(self.path.rsplit("/", 1)[-1]))
        self.responder(204)


def rodar(*args):
    env = {**os.environ, "GITHUB_API_URL": f"http://127.0.0.1:{srv.server_port}", "GITHUB_REPOSITORY": "dono/repo",
           "GITHUB_RUN_ID": "99", "GITHUB_TOKEN": "x", "NO_PROXY": "127.0.0.1", "no_proxy": "127.0.0.1",
           "RHPACK_AGORA": "2026-12-23T20:00:00+00:00"}
    r = subprocess.run([sys.executable, "-I", str(ALVO), *args], env=env, capture_output=True, text=True, timeout=60)
    return r.returncode, r.stdout + r.stderr


def confere(cond, txt, saida=""):
    print(("ok    " if cond else "FALHA ") + txt)
    if not cond:
        print(saida)
        falhas.append(txt)


falhas = []
srv = ThreadingHTTPServer(("127.0.0.1", 0), Pedido)
threading.Thread(target=srv.serve_forever, daemon=True).start()


def art(i, run, **k):
    return {"id": i, "name": f"a{i}", "size_in_bytes": 1000000, "expired": False, "workflow_run": {"id": run},
            "created_at": "2026-12-23T10:00:00Z", **k}


VELHA, NOVA = "2026-12-23T09:00:00Z", "2026-12-23T19:00:00Z"   # "agora" nos testes: 20:00
E.update(artifacts=[art(i, 10) for i in range(1, 121)] + [art(200, 99), art(201, 11), art(202, 12), art(203, 10, expired=True),
                                                          art(204, 13), art(205, 10, created_at="2026-12-23T19:59:30Z")],
         runs={"10": ("completed", VELHA), "11": ("in_progress", VELHA), "13": ("completed", NOVA)}, anotacoes=[], apagados=[])
rc, s = rodar("limpar")
confere(rc == 0 and sorted(E["apagados"]) == list(range(1, 121)) + [202],
        "limpar: apaga os antigos (2 páginas e o de execução já apagada); ficam o desta execução, o de uma em andamento, "
        "o de uma execução terminada criada há menos de 2 horas e o enviado há 30 s", s)
E["fora"] = True
rc, s = rodar("limpar")
confere(rc == 0 and "::warning::" in s, "limpar: API fora do ar só avisa", s)
rc, s = rodar("explicar", "--job", "Gerar forwarders", "--envio", "failure")
confere(rc == 1 and "Não consegui ler a mensagem" in s, "explicar: sem API, erro que diz isso", s)
E["fora"] = False
rc, s = rodar("explicar", "--job", "Gerar forwarders", "--envio", "success")
confere(rc == 0 and "::error::" not in s, "explicar: envio certo termina verde", s)
E["anotacoes"] = ["Node.js 20 is deprecated.", QUOTA]
rc, s = rodar("explicar", "--job", "Gerar forwarders", "--envio", "failure")
confere(rc == 1 and "::error::COTA DE ARTIFACTS CHEIA" in s and "12 horas" in s and QUOTA in s, "explicar: cota cheia, mensagem clara", s)
E["anotacoes"] = ["Node.js 20 is deprecated.", "Failed to CreateArtifact: Unable to make request: ECONNRESET"]
rc, s = rodar("explicar", "--job", "Gerar forwarders", "--envio", "failure")
confere(rc == 1 and "não foi por cota" in s and "ECONNRESET" in s, "explicar: outra falha mostra a mensagem do GitHub", s)
rc, s = rodar("explicar", "--job", "Gerar forwarders", "--envio", "skipped")
confere(rc == 1 and "passo anterior" in s, "explicar: envio nem começou", s)
srv.shutdown()
print(f"{len(falhas)} falha(s)")
sys.exit(1 if falhas else 0)
