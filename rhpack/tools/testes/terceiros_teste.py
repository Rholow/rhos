#!/usr/bin/env python3
"""Testa o tools/terceiros.py com uma API e downloads falsos: o build tem de parar com mensagem clara se um
arquivo mudar, sumir ou faltar na lista (nada sai para a internet)."""
import hashlib
import json
import os
import sys
import tempfile
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

E = {"api": True, "digest": True, "arquivos": {"DBI.nro": b"dbi 921"}, "baixou": 0}
os.environ["NO_PROXY"] = os.environ["no_proxy"] = "127.0.0.1"


class Pedido(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def do_GET(self):
        nome = self.path.rsplit("/", 1)[-1]
        if self.path.startswith("/repos/"):
            corpo = json.dumps({"tag_name": "921", "published_at": "2026-12-21", "author": {"login": "autor"}, "assets": [
                {"name": n, "browser_download_url": f"{BASE}/dl/{n}", "updated_at": "2026-12-21", "created_at": "2026-12-21",
                 "uploader": {"login": "autor"}, "digest": "sha256:" + soma(d) if E["digest"] else None}
                for n, d in E["arquivos"].items()]}).encode()
            codigo = 200 if E["api"] else 403
        else:
            corpo, codigo = E["arquivos"].get(nome, b""), 200 if nome in E["arquivos"] else 404
            E["baixou"] += 1
        self.send_response(codigo)
        self.send_header("Content-Length", str(len(corpo)))
        self.end_headers()
        self.wfile.write(corpo)


def soma(b):
    return hashlib.sha256(b).hexdigest()


srv = ThreadingHTTPServer(("127.0.0.1", 0), Pedido)
BASE = f"http://127.0.0.1:{srv.server_port}"
threading.Thread(target=srv.serve_forever, daemon=True).start()
os.environ["GITHUB_API_URL"] = BASE
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import terceiros  # noqa: E402

FIXO = {"nome": "DBI (PT-BR)", "repositorio": "a/b", "tag": "921",
        "arquivos": [{"nome": "DBI.nro", "url": f"{BASE}/dl/DBI.nro", "sha256": soma(b"dbi 921"), "bytes": 7}]}
falhas = []


def confere(cond, txt, extra=""):
    print(("ok    " if cond else "FALHA ") + txt)
    if not cond:
        print(extra)
        falhas.append(txt)


def tentar(cache=None, **estado):
    E.update({"api": True, "digest": True, "arquivos": {"DBI.nro": b"dbi 921"}, "baixou": 0, **estado})
    with tempfile.TemporaryDirectory() as t:
        try:
            return [d for _, _, d in terceiros.obter(FIXO, Path(t), cache)], ""
        except terceiros.ErroTerceiros as e:
            return None, str(e)


with tempfile.TemporaryDirectory() as c:
    c = Path(c)
    r, e = tentar(c)
    confere(r == ["baixado"], "arquivo certo: baixa", e)
    r, e = tentar(c)
    confere(r == ["cache"] and E["baixou"] == 0, "segunda vez: cache, sem baixar", e)
    r, e = tentar(c, digest=False)
    confere(r == ["baixado"], "API sem digest: não confia no cache e baixa de novo", e)
    r, e = tentar(c, api=False)
    confere(r == ["baixado"], "sem API: baixa e confere", e)
    for nome, k in (("com API", {}), ("sem digest", {"digest": False}), ("sem API", {"api": False})):
        r, e = tentar(c, arquivos={"DBI.nro": b"dbi 921 de novo"}, **k)
        confere(r is None and "MUDOU NA ORIGEM" in e and soma(b"dbi 921") in e and soma(b"dbi 921 de novo") in e
                and "terceiros.py fixar" in e, f"arquivo trocado pelo autor, mesmo com o certo no cache ({nome}): para", e)
    for nome, k in (("com API", {}), ("sem API", {"api": False})):
        r, e = tentar(c, arquivos={"outro.nro": b"x"}, **k)
        confere(r is None and "SUMIU" in e, f"arquivo apagado da release ({nome}): para", e)

cfg = json.loads(terceiros.PACOTES.read_text(encoding="utf-8"))
fixos = terceiros.carregar()
confere(len(terceiros.conferir_lista(cfg, fixos)) == len(fixos["itens"]), "terceiros.lock bate com o packages.json")
for nome, muda in (("item fora da lista", lambda c, f: f["itens"].pop(0)),
                   ("versão nova no packages.json sem fixar", lambda c, f: c["itens"][0].update(versao="v9")),
                   ("SHA-256 faltando", lambda c, f: f["itens"][0]["arquivos"][0].update(sha256="")),
                   ("endereço fora da página original", lambda c, f: f["itens"][0]["arquivos"][0].update(url="https://x/y"))):
    c2, f2 = json.loads(json.dumps(cfg)), json.loads(json.dumps(fixos))
    muda(c2, f2)
    try:
        terceiros.conferir_lista(c2, f2)
        confere(False, nome)
    except terceiros.ErroTerceiros as e:
        confere(True, f"{nome}: para")

# Temas do Themezer (D2-1): lista, SHA-256 e o info.json. O download é do servidor falso.
import io  # noqa: E402
import zipfile  # noqa: E402


def nxtheme(codigo, alvo):
    b = io.BytesIO()
    with zipfile.ZipFile(b, "w") as z:
        z.writestr("info.json", json.dumps({"Id": f"Themezer:{codigo}:1", "Target": alvo}))
        z.writestr("layout.json", "{}")
    return b.getvalue()


pares = terceiros.conferir_temas(cfg, fixos)
confere(len(pares) == 5 and all(f["url"] == terceiros.url_tema(t["codigo"]) for t, f in pares),
        "os 5 temas do terceiros.lock batem com o packages.json, todos do Themezer")
for nome, muda in (("tema fora do terceiros.lock", lambda c, f: f["temas"].pop(0)),
                   ("tema com SHA-256 faltando", lambda c, f: f["temas"][0].update(sha256="")),
                   ("tema fora do Themezer", lambda c, f: f["temas"][0].update(url="https://x/y.nxtheme")),
                   ("tema com nome especial", lambda c, f: c["temas"][0].update(arquivo="themes/TOTK (Home).nxtheme")),
                   ("tema fora de themes/", lambda c, f: c["temas"][0].update(arquivo="switch/totk.nxtheme"))):
    c2, f2 = json.loads(json.dumps(cfg)), json.loads(json.dumps(fixos))
    muda(c2, f2)
    try:
        terceiros.conferir_temas(c2, f2)
        confere(False, nome)
    except terceiros.ErroTerceiros:
        confere(True, f"{nome}: para")
TEMA = {"nome": "Tema de teste", "codigo": "11B10", "alvo": "home", "arquivo": "themes/totk-home.nxtheme"}
certo = nxtheme("11B10", "home")
with tempfile.TemporaryDirectory() as t:
    def tema(dado, fixo_dado=certo, alvo="home"):
        E["arquivos"] = {"download": dado} if dado is not None else {}
        f = {"codigo": "11B10", "url": f"{BASE}/switch/themes/11B10/download", "sha256": soma(fixo_dado),
             "bytes": len(fixo_dado)}
        try:
            terceiros.obter_tema(dict(TEMA, alvo=alvo), f, Path(t) / "x.nxtheme")
            return ""
        except terceiros.ErroTerceiros as e:
            return str(e)
    confere(tema(certo) == "", "tema certo: baixa e confere")
    e = tema(nxtheme("11B10", "lock"), nxtheme("11B10", "lock"))
    confere("Target" in e, "tema com outra tela no info.json: para", e)
    e = tema(nxtheme("11B11", "home"))
    confere("MUDOU NO THEMEZER" in e and "fixar-temas" in e, "tema trocado no Themezer: para", e)
    e = tema(None)
    confere("recusou" in e, "Themezer recusa (404): para com mensagem clara", e)

srv.shutdown()
print(f"{len(falhas)} falha(s)")
sys.exit(1 if falhas else 0)
