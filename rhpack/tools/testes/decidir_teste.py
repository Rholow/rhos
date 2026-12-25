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
from urllib.parse import parse_qs, urlparse

RAIZ = Path(__file__).resolve().parents[3]
# RUNS: runs do RH-Emu (sem "status", terminado e verde). BUILDS, JOBS e LOGS: os outros builds (D3-6).
RUNS, BUILDS, JOBS, LOGS, falhas = [], [], {}, {}, []


class Pedido(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def responder(self, codigo, corpo, texto=False, onde=None):
        b = corpo.encode() if texto else json.dumps(corpo).encode()
        self.send_response(codigo)
        if onde:
            self.send_header("Location", onde)
        self.send_header("Content-Length", str(len(b)))
        self.end_headers()
        self.wfile.write(b)

    def do_GET(self):
        u = urlparse(self.path)
        q = parse_qs(u.query)
        if u.path.endswith("/actions/workflows/rhemu.yml/runs"):
            r = [{"status": "completed", "conclusion": "success", **x} for x in RUNS]
            if "status" in q:
                r = [x for x in r if x["status"] == "completed" and x["conclusion"] == "success"]
            return self.responder(200, {"workflow_runs": r})
        if u.path.endswith("/actions/workflows/build.yml/runs"):
            return self.responder(200, {"workflow_runs": [x for x in BUILDS if x["head_sha"] == q["head_sha"][0]]})
        if "/actions/runs/" in u.path and u.path.endswith("/jobs"):
            return self.responder(200, {"jobs": JOBS.get(u.path.split("/")[-2], [])})
        if u.path.endswith("/logs"):   # como o GitHub: 302 para outro endereço, que não quer o token
            return self.responder(302, "", texto=True, onde=f"http://127.0.0.1:{srv.server_port}/blob/{u.path.split('/')[-2]}")
        if u.path.startswith("/blob/"):
            if self.headers.get("Authorization"):
                return self.responder(400, "token no blob", texto=True)
            return self.responder(200, LOGS[u.path.split("/")[-1]], texto=True)
        self.responder(404, {})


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
           "no_proxy": "127.0.0.1", "GITHUB_OUTPUT": "", "GITHUB_SHA": "", "GITHUB_RUN_ID": "1000", "GITHUB_TOKEN": "x",
           **amb}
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
    confere(chaves()["forwarders"] == k["forwarders"], "mas não refaz os forwarders (D3-5)")
    confere(decidir("workflow_dispatch", ENTRADA="v0.3")[1] == ("v0.3", "1", "1", "1"), "Run workflow com versão: final")
    confere(decidir("push", GITHUB_REF_TYPE="tag", GITHUB_REF_NAME="v0.3")[1][:2] == ("v0.3", "1"), "tag: final")
    confere(decidir("workflow_dispatch", ENTRADA="abc")[0] == 1, "versão inválida: para")

    # Forwarders só quando mudam (D3-5).
    kf = chaves()["forwarders"]
    commit(rhpack__tools__forwarders_ci_dot_py='APPS = {"x": {"icone": ("pack", "OpenNOW"), "tid": "1"}}\n')
    kf2 = chaves()["forwarders"]
    confere(kf2 != kf and kf2.startswith("rhpack-forwarders-"), "forwarders_ci.py mudou: refaz os forwarders", f"{kf} {kf2}")
    commit(rhpack__tools__forwarders_ci_dot_py='APPS = {"x": {"icone": ("pack", "OpenNOW"), "tid": "2"}}\n')
    kf3 = chaves()["forwarders"]
    confere(kf3 != kf2, "Title ID mudou: refaz", f"{kf2} {kf3}")
    lock = json.loads((T / "rhpack/terceiros.lock").read_text())
    for x in lock["itens"]:
        if x["nome"] == "Hekate":
            x["tag"] = "outra"
    commit(rhpack__terceiros_dot_lock=json.dumps(lock, indent=2))
    confere(chaves()["forwarders"] == kf3, "outro terceiro mudou (Hekate): não refaz")
    for x in lock["itens"]:
        if x["nome"] == "OpenNOW":
            x["tag"] = "outra"
    commit(rhpack__terceiros_dot_lock=json.dumps(lock, indent=2))
    confere(chaves()["forwarders"] != kf3, "o .nro do ícone mudou (OpenNOW): refaz")
    commit(rhpack__apps__rhlauncher__forwarder__LEIA_dot_md="x", rhemu__src__x_dot_cpp="9")
    k4 = chaves()["forwarders"]
    commit(rhpack__apps__rhlauncher__forwarder__icon_dot_jpg="y")
    confere(chaves()["forwarders"] != k4, "o ícone do RH Launcher mudou: refaz")

    # Um build por commit (D3-6).
    d = commit(rhemu__src__x_dot_cpp="3", rhpack__apps__rhboot__m_dot_c="3")
    RUNS.insert(0, {"id": 4, "event": "push", "head_sha": d, "status": "in_progress"})
    rc, s, txt = decidir("push")
    confere(s[2:] == ("0", "0") and "run 4 do RH-Emu" in txt, "push com o RH-Emu deste código rodando: espera por ele", txt)
    confere(decidir("workflow_run")[1][2] == "0", "RH-Emu de outro commit terminou, e o deste ainda roda: espera")
    confere(decidir("workflow_dispatch")[1][2:] == ("1", "0"), "Run workflow sem versão: monta mesmo assim")
    RUNS[0].update(status="completed", conclusion="failure")
    confere(decidir("push")[1][2:] == ("1", "0"), "RH-Emu deste código falhou e nenhum roda: monta e confere, sem publicar")
    RUNS[0].update(conclusion="success")
    LOGS["51"] = "2026-12-23T20:00:00.1Z versao=v0.1\n2026-12-23T20:00:00.1Z final=0\n2026-12-23T20:00:00.1Z montar=1\n" \
                 "2026-12-23T20:00:00.2Z rhemu_ok=0\n"
    LOGS["52"] = LOGS["51"].replace("rhemu_ok=0", "rhemu_ok=1")
    LOGS["53"] = LOGS["51"].replace("montar=1", "montar=0")
    JOBS.update({"901": [{"id": 51, "name": "O que fazer", "status": "completed", "conclusion": "success"}],
                 "902": [{"id": 52, "name": "O que fazer", "status": "completed", "conclusion": "success"}],
                 "903": [{"id": 53, "name": "O que fazer", "status": "completed", "conclusion": "success"}]})
    BUILDS[:] = [{"id": 901, "event": "push", "head_sha": d, "status": "completed", "conclusion": "success"}]
    confere(decidir("workflow_run")[1][2:] == ("1", "1"),
            "build mais velho do commit montou sem o RH-Emu testado: este monta e publica")
    BUILDS[:] = [{"id": 902, "event": "workflow_run", "head_sha": d, "status": "in_progress"}]
    rc, s, txt = decidir("workflow_run")
    confere(s[2] == "0" and "build 902" in txt, "build mais velho do commit já monta com o RH-Emu testado: não monta", txt)
    confere(decidir("push")[1][2] == "0", "o mesmo para o push")
    confere(decidir("workflow_dispatch")[1][2] == "1", "Run workflow monta mesmo assim")
    confere(decidir("workflow_run", GITHUB_RUN_ID="900")[1][2] == "1", "o build repetido é mais novo que este: monta")
    BUILDS[0].update(status="completed", conclusion="failure")
    confere(decidir("workflow_run")[1][2] == "1", "o build mais velho falhou: monta")
    BUILDS[:] = [{"id": 903, "event": "workflow_run", "head_sha": d, "status": "completed", "conclusion": "success"}]
    confere(decidir("workflow_run")[1][2] == "1", "o build mais velho não montou: monta")
    BUILDS[:] = [{"id": 904, "event": "workflow_run", "head_sha": d, "status": "completed", "conclusion": "success"}]
    confere(decidir("workflow_run")[1][2] == "1", "a decisão do build mais velho não dá para ler: monta")
    BUILDS[:] = []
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
