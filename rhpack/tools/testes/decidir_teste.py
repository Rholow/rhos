#!/usr/bin/env python3
"""Testa o tools/decidir.py e o tools/chaves-cache.sh num repositório de mentira, com a API do GitHub falsa."""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

RAIZ = Path(__file__).resolve().parents[3]
RUNS, falhas = [], []


class Pedido(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def do_GET(self):
        b = json.dumps({"workflow_runs": RUNS}).encode()
        self.send_response(200)
        self.send_header("Content-Length", str(len(b)))
        self.end_headers()
        self.wfile.write(b)


srv = ThreadingHTTPServer(("127.0.0.1", 0), Pedido)
threading.Thread(target=srv.serve_forever, daemon=True).start()
T = Path(tempfile.mkdtemp())


def git(*a):
    return subprocess.run(["git", "-C", str(T), "-c", "user.name=t", "-c", "user.email=t@t", *a], check=True,
                          capture_output=True, text=True).stdout.strip()


def commit(**arquivos):
    for nome, texto in arquivos.items():
        p = T / nome.replace("__", "/").replace("_dot_", ".")
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(texto)
    git("add", "-A")
    git("commit", "-q", "-m", "x")
    return git("rev-parse", "HEAD")


def decidir(evento, **amb):
    env = {**os.environ, "RHPACK_REPO": str(T), "GITHUB_API_URL": f"http://127.0.0.1:{srv.server_port}", "GITHUB_REPOSITORY": "a/b",
           "GITHUB_EVENT_NAME": evento, "GITHUB_REF_TYPE": "branch", "GITHUB_REF_NAME": "main", "NO_PROXY": "127.0.0.1",
           "no_proxy": "127.0.0.1", "GITHUB_OUTPUT": "", **amb}
    r = subprocess.run([sys.executable, "-I", str(RAIZ / "rhpack/tools/decidir.py")], env=env, capture_output=True, text=True)
    d = dict(l.split("=", 1) for l in r.stdout.splitlines() if "=" in l and not l.startswith("::"))
    return r.returncode, (d.get("versao"), d.get("final"), d.get("montar"), d.get("rhemu_ok")), r.stdout + r.stderr


def chaves():
    r = subprocess.run([str(T / "tools/chaves-cache.sh")], capture_output=True, text=True, check=True)
    return dict(l.split("=", 1) for l in r.stdout.splitlines())


def confere(cond, txt, extra=""):
    print(("ok    " if cond else "FALHA ") + txt)
    if not cond:
        print(extra)
        falhas.append(txt)


try:
    git("init", "-q", "-b", "main")
    (T / "tools").mkdir()
    shutil.copy(RAIZ / "tools/chaves-cache.sh", T / "tools/chaves-cache.sh")
    (T / "rhpack").mkdir()
    shutil.copy(RAIZ / "rhpack/terceiros.lock", T / "rhpack/terceiros.lock")
    a = commit(rhpack__packages_dot_json='{"pack": {"versao": "0.1"}}', rhemu__src__x_dot_cpp="1", rhemu__tests__t_dot_cpp="1",
               rhpack__apps__rhboot__m_dot_c="1", rhpack__apps__rhlauncher__m_dot_c="1", tools__compilar_dot_sh="1")
    rc, s, t = decidir("push")
    confere(s == ("v0.1", "0", "1", "0"), "push, RH-Emu ainda sem run verde: monta e não publica", t)
    RUNS[:] = [{"id": 1, "event": "pull_request", "head_sha": a}]
    confere(decidir("push")[1][3] == "0", "run verde de pull request não vale")
    RUNS[:] = [{"id": 2, "event": "push", "head_sha": a}]
    confere(decidir("push")[1] == ("v0.1", "0", "1", "1"), "push com o RH-Emu verde: monta e publica")
    k = chaves()
    b = commit(rhpack__apps__rhlauncher__m_dot_c="2")
    k2 = chaves()
    confere(decidir("push")[1][3] == "1", "commit novo só no rhpack: o run do RH-Emu continua valendo")
    confere(k2["nros"] != k["nros"] and k2["testes"] != k["testes"] and k2["rhboot"] == k["rhboot"] and k2["rhemu"] == k["rhemu"],
            "só o RH Launcher mudou: recompila só os .nro do RH", f"{k} {k2}")
    git("tag", "rhpack-teste")
    confere(decidir("workflow_run")[1][2] == "0", "RH-Emu verde sem nada novo: não monta")
    commit(rhemu__tests__t_dot_cpp="2", rhemu__docs__p_dot_md="x", rhpack__docs__x_dot_md="x")
    confere(decidir("workflow_run")[1][2] == "0", "só testes e textos do RH-Emu: não monta")
    confere(chaves()["rhemu"] == k["rhemu"], "e o rhemu.nro do cache continua valendo")
    c = commit(rhemu__src__x_dot_cpp="2")
    confere(decidir("workflow_run")[1] == ("v0.1", "0", "1", "0"), "RH-Emu mudou, e o run verde é do código velho: não publica")
    RUNS.insert(0, {"id": 3, "event": "push", "head_sha": c})
    confere(decidir("workflow_run")[1] == ("v0.1", "0", "1", "1"), "rhemu.nro novo e testado: monta e publica")
    confere(chaves()["rhemu"] != k["rhemu"], "e recompila o rhemu.nro")
    confere(decidir("workflow_dispatch", ENTRADA="v0.2")[1] == ("v0.2", "1", "1", "1"), "Run workflow com versão: final")
    confere(decidir("push", GITHUB_REF_TYPE="tag", GITHUB_REF_NAME="v0.3")[1][:2] == ("v0.3", "1"), "tag: final")
    confere(decidir("workflow_dispatch", ENTRADA="abc")[0] == 1, "versão inválida: para")
    for nome, muda, espera in (
            ("main igual: a tag vai neste commit", {}, "HEAD"),
            ("main andou só no pack: a tag vai neste commit", {"rhpack__a": "1"}, "HEAD"),
            ("main mudou só um workflow: a tag vai no main", {"_dot_github__workflows__x_dot_yml": "1"}, "main"),
            ("main mudou workflow e pack: espera o build dele", {"_dot_github__workflows__x_dot_yml": "2", "rhpack__a": "2"}, "")):
        aqui = git("rev-parse", "HEAD")
        novo = commit(**muda) if muda else aqui
        git("update-ref", "refs/remotes/origin/main", novo)
        git("checkout", "-q", aqui)
        r = subprocess.run([sys.executable, "-I", str(RAIZ / "rhpack/tools/decidir.py"), "alvo"], capture_output=True, text=True,
                           env={**os.environ, "RHPACK_REPO": str(T)}).stdout.strip()
        confere(r == {"HEAD": aqui, "main": novo, "": ""}[espera], nome, r)
        git("checkout", "-q", "main")
finally:
    srv.shutdown()
    shutil.rmtree(T)
print(f"{len(falhas)} falha(s)")
sys.exit(1 if falhas else 0)
