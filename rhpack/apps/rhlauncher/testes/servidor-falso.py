#!/usr/bin/env python3
"""GitHub falso para os testes do RH Updater no PC (testes/updater-pc.sh).

Responde como a API de releases do GitHub, lendo <pasta>/releases.json a cada pedido
(o teste muda o arquivo entre os cenários):

  { "dono/repo": [ {"tag_name": "1.0", "prerelease": false, "published_at": "...",
                    "body": "...", "assets": ["arquivo.zip", ...]}, ... ] }

Os arquivos ficam em <pasta>/assets/<dono>__<repo>/<tag>/<arquivo>.
Rotas: /repos/<dono>/<repo>/releases/latest, /releases/tags/<tag>, /releases?per_page=N
e /dl/<dono>__<repo>/<tag>/<arquivo> (download). Um repo em "privados" responde 404;
um em "limite", 403 (o limite de pedidos). Cada pedido vai para <pasta>/pedidos.txt.

Uso: servidor-falso.py <pasta> <porta>
"""
import hashlib
import json
import os
import sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import unquote, urlparse

PASTA = sys.argv[1]
PORTA = int(sys.argv[2])


def estado():
    with open(os.path.join(PASTA, "releases.json"), encoding="utf-8") as f:
        return json.load(f)


def asset_json(repo, tag, nome, errado):
    caminho = os.path.join(PASTA, "assets", repo.replace("/", "__"), tag, nome)
    dados = open(caminho, "rb").read()
    dig = hashlib.sha256(dados).hexdigest()
    if nome in errado:
        dig = "0" * 64
    return {
        "name": nome,
        "size": len(dados),
        "digest": "sha256:" + dig,
        "browser_download_url": f"http://127.0.0.1:{PORTA}/dl/{repo.replace('/', '__')}/{tag}/{nome}",
    }


def release_json(repo, r, errado):
    return {
        "tag_name": r["tag_name"],
        "prerelease": r.get("prerelease", False),
        "draft": False,
        "published_at": r.get("published_at", "2026-01-01T00:00:00Z"),
        "body": r.get("body", ""),
        "assets": [asset_json(repo, r["tag_name"], a, errado) for a in r.get("assets", [])],
    }


class Pedido(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def responder(self, codigo, corpo, tipo="application/json"):
        if isinstance(corpo, (dict, list)):
            corpo = json.dumps(corpo).encode()
        self.send_response(codigo)
        self.send_header("Content-Type", tipo)
        self.send_header("Content-Length", str(len(corpo)))
        self.end_headers()
        self.wfile.write(corpo)

    def do_GET(self):
        u = urlparse(self.path)
        partes = [unquote(p) for p in u.path.split("/") if p]
        e = estado()
        with open(os.path.join(PASTA, "pedidos.txt"), "a", encoding="utf-8") as f:
            f.write(u.path + "\n")
        errado = set(e.get("digest_errado", []))
        if partes[:1] == ["dl"] and len(partes) == 4:
            caminho = os.path.join(PASTA, "assets", partes[1], partes[2], partes[3])
            if not os.path.isfile(caminho):
                return self.responder(404, b"nao achei", "text/plain")
            return self.responder(200, open(caminho, "rb").read(), "application/octet-stream")
        if len(partes) < 4 or partes[0] != "repos" or partes[3] != "releases":
            return self.responder(404, {"message": "Not Found"})
        repo = partes[1] + "/" + partes[2]
        if repo in e.get("limite", []):
            return self.responder(403, {"message": "API rate limit exceeded"})
        if repo in e.get("privados", []) or repo not in e.get("repos", {}):
            return self.responder(404, {"message": "Not Found"})
        rels = e["repos"][repo]
        if len(partes) == 5 and partes[4] == "latest":
            estaveis = [r for r in rels if not r.get("prerelease")]
            if not estaveis:
                return self.responder(404, {"message": "Not Found"})
            ultima = max(estaveis, key=lambda r: r.get("published_at", ""))
            return self.responder(200, release_json(repo, ultima, errado))
        if len(partes) == 6 and partes[4] == "tags":
            for r in rels:
                if r["tag_name"] == partes[5]:
                    return self.responder(200, release_json(repo, r, errado))
            return self.responder(404, {"message": "Not Found"})
        if len(partes) == 4:
            lista = sorted(rels, key=lambda r: r.get("published_at", ""), reverse=True)
            return self.responder(200, [release_json(repo, r, errado) for r in lista])
        return self.responder(404, {"message": "Not Found"})


ThreadingHTTPServer(("127.0.0.1", PORTA), Pedido).serve_forever()
