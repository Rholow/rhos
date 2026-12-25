#!/usr/bin/env python3
"""Primeiro passo do workflow build: decide a versão, se vale montar o pack e se ele pode ser publicado.

Grava no GITHUB_OUTPUT:
  versao   v0.3
  final    1 = publica a versão; 0 = só atualiza a pré-release rhpack-teste
  montar   1 = monta e confere o pack; 0 = nada do que entra no pack mudou
  rhemu_ok 1 = o RH-Emu deste commit já passou no workflow RH-Emu (os testes levam ~26 min e não se repetem aqui)

O build é chamado também quando o RH-Emu termina verde no main (workflow_run). Nesse caso ele só monta se o que
entra no pack mudou desde a pré-release (ou a versão) publicada: mexer só nos testes ou textos do RH-Emu não
gasta nada (C9-11).

Um build por commit (D3-6), para o push e o workflow_run (Run workflow e tag sempre montam):
  - se o RH-Emu deste código ainda não passou e há um RH-Emu do main em andamento, não monta: quando ele terminar
    verde, chama o build de novo (o workflow_run roda sempre no último commit do main);
  - se outro build mais velho deste mesmo commit já montou (ou está montando) com o mesmo RH-Emu testado, não monta.
"""
import json
import os
import re
import subprocess
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path

REPO = Path(os.environ.get("RHPACK_REPO") or Path(__file__).resolve().parent.parent.parent)
API = os.environ.get("GITHUB_API_URL", "https://api.github.com").rstrip("/")
# O que muda o zip. Os .md e os testes ficam de fora.
ENTRA_NO_PACK = ["rhpack", "rhemu", "tools/compilar.sh", ".github/workflows/forwarders.yml", ":!*.md", ":!rhpack/**/testes/**", ":!rhemu/docs/**", ":!rhemu/tests/**"]
TESTADO = ["rhemu", ":!*.md"]


def git(*args, ok=(0,)):
    r = subprocess.run(["git", "-C", str(REPO), *args], capture_output=True, text=True)
    if r.returncode not in ok:
        raise SystemExit(f"git {' '.join(args)}: {r.stderr.strip()}")
    return r.returncode, r.stdout.strip()


def igual(a, b, caminhos):
    return git("diff", "--quiet", a, b, "--", *caminhos, ok=(0, 1))[0] == 0


def existe(ref):
    return git("rev-parse", "-q", "--verify", ref + "^{commit}", ok=(0, 1, 128))[0] == 0


class SemRedirecionar(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *a, **k):
        return None


def api(caminho, texto=False):
    """GET na API do repositório. Com texto=True, segue o 302 dos logs sem mandar o token para o outro endereço."""
    req = urllib.request.Request(f"{API}/repos/{os.environ['GITHUB_REPOSITORY']}/{caminho}",
                                 headers={"Accept": "application/vnd.github+json", "User-Agent": "rhpack-build"})
    if os.environ.get("GITHUB_TOKEN"):
        req.add_header("Authorization", f"Bearer {os.environ['GITHUB_TOKEN']}")
    try:
        with urllib.request.build_opener(SemRedirecionar).open(req, timeout=60) as r:
            corpo = r.read()
    except urllib.error.HTTPError as e:
        if e.code not in (301, 302, 303, 307) or not e.headers.get("Location"):
            raise
        with urllib.request.urlopen(e.headers["Location"], timeout=60) as r:
            corpo = r.read()
    return corpo.decode("utf-8", "replace") if texto else json.loads(corpo)


def rhemu_testado():
    """Há um run verde do workflow RH-Emu no main com exatamente este código?"""
    try:
        runs = api("actions/workflows/rhemu.yml/runs?branch=main&status=success&per_page=50")["workflow_runs"]
    except (urllib.error.URLError, OSError, ValueError, KeyError) as e:
        print(f"::warning::Não consegui ver os runs do RH-Emu ({e}): trato como não testado.")
        return False
    for run in runs:
        # Um pull request de fora também pode vir de um branch chamado main.
        if run["event"] != "pull_request" and existe(run["head_sha"]) and igual(run["head_sha"], "HEAD", TESTADO):
            print(f"RH-Emu testado no run {run['id']} (commit {run['head_sha'][:7]}).")
            return True
    return False


def rhemu_em_andamento():
    """Um run do RH-Emu no main (fora de pull request) que ainda não terminou: o id dele, ou ""."""
    try:
        runs = api("actions/workflows/rhemu.yml/runs?branch=main&per_page=30")["workflow_runs"]
    except (urllib.error.URLError, OSError, ValueError, KeyError) as e:
        print(f"::warning::Não consegui ver os runs do RH-Emu em andamento ({e}): monto.")
        return ""
    for run in runs:
        if run["event"] != "pull_request" and run.get("status") != "completed":
            return str(run["id"])
    return ""


def decisao_do_run(run_id, terminado, espera=90):
    """O que o job "O que fazer" de outro build decidiu ({"montar": 1, "rhemu_ok": 1, "final": 0}), lido do log dele.
    Espera até `espera` segundos se o run ainda roda e o job não terminou. None se não der para saber."""
    fim = time.monotonic() + espera
    while True:
        try:
            jobs = api(f"actions/runs/{run_id}/jobs?per_page=100")["jobs"]
            j = next((x for x in jobs if x["name"] == "O que fazer"), None)
            if j and j.get("status") == "completed":
                if j.get("conclusion") != "success":
                    return None
                log = api(f"actions/jobs/{j['id']}/logs", texto=True)
                d = {k: re.findall(rf"(?m)^(?:\S+Z )?{k}=([01])\s*$", log) for k in ("montar", "rhemu_ok", "final")}
                return {k: int(v[-1]) for k, v in d.items()} if all(d.values()) else None
        except (urllib.error.URLError, OSError, ValueError, KeyError) as e:
            print(f"::warning::Não consegui ler a decisão do build {run_id} ({e}).")
            return None
        if terminado or time.monotonic() >= fim:
            return None
        time.sleep(10)


def build_repetido(rhemu_ok):
    """Um build mais velho deste mesmo commit que já montou (ou monta) o mesmo pack: o id dele, ou ""."""
    sha = os.environ.get("GITHUB_SHA") or git("rev-parse", "HEAD")[1]
    meu = int(os.environ.get("GITHUB_RUN_ID") or 0)
    try:
        runs = api(f"actions/workflows/build.yml/runs?head_sha={sha}&per_page=50")["workflow_runs"]
    except (urllib.error.URLError, OSError, ValueError, KeyError) as e:
        print(f"::warning::Não consegui ver os outros builds deste commit ({e}): monto.")
        return ""
    for run in sorted(runs, key=lambda r: r["id"]):
        # Só os mais velhos: dois builds que começam juntos não se pulam um ao outro.
        if run["id"] >= meu or run["event"] == "pull_request" or run.get("head_sha") != sha:
            continue
        if run.get("status") == "completed" and run.get("conclusion") != "success":
            continue
        d = decisao_do_run(run["id"], run.get("status") == "completed")
        if d and d["montar"] == 1 and (d["final"] == 1 or d["rhemu_ok"] >= rhemu_ok):
            return str(run["id"])
    return ""


def alvo():
    """Commit em que o Publicar põe a tag. O GitHub recusa (403) uma tag nova num commit com workflows diferentes dos do
    main atual. Se o main andou só nisso, a tag vai no main; se o pack também mudou, o build dele já vem: vazio."""
    if igual("HEAD", "origin/main", [".github/workflows"]):
        return git("rev-parse", "HEAD")[1]
    return git("rev-parse", "origin/main")[1] if igual("HEAD", "origin/main", ENTRA_NO_PACK) else ""


def main():
    evento, entrada = os.environ.get("GITHUB_EVENT_NAME", ""), os.environ.get("ENTRADA", "").strip()
    if entrada:
        versao, final = entrada, 1
    elif evento == "push" and os.environ.get("GITHUB_REF_TYPE") == "tag":
        versao, final = os.environ["GITHUB_REF_NAME"], 1
    else:
        pack = json.loads((REPO / "rhpack/packages.json").read_text(encoding="utf-8"))["pack"]
        versao, final = f"v{pack['versao']}", 0
    if not re.fullmatch(r"v[0-9]+(\.[0-9]+)+", versao):
        print("::error::Versão inválida (exemplo: v0.3)")
        return 1
    montar = 1
    if evento == "workflow_run":
        for tag in ["rhpack-teste"] + git("tag", "-l", "v*")[1].split():
            if existe("refs/tags/" + tag) and igual("refs/tags/" + tag, "HEAD", ENTRA_NO_PACK):
                print(f"::notice::Nada do que entra no pack mudou desde a {tag}: não monto de novo.")
                montar = 0
                break
    rhemu_ok = int(rhemu_testado()) if montar else 0
    if montar and not final and evento in ("push", "workflow_run"):
        andando = "" if rhemu_ok else rhemu_em_andamento()
        repetido = "" if andando else build_repetido(rhemu_ok)
        if andando:
            print(f"::notice::O RH-Emu deste código ainda não passou e o run {andando} do RH-Emu está em andamento: não "
                  "monto agora. Quando ele terminar verde, chama o build de novo (D3-6).")
            montar = 0
        elif repetido:
            print(f"::notice::O build {repetido} deste mesmo commit já montou (ou está montando) este pack: não monto de "
                  "novo (D3-6).")
            montar = 0
    if montar and not rhemu_ok and not final:
        print("::notice::O RH-Emu deste commit ainda não passou nos testes: monto e confiro o pack, mas a pré-release só "
              "sai quando o workflow RH-Emu terminar verde (este build é chamado de novo sozinho).")
    saida = f"versao={versao}\nfinal={final}\nmontar={montar}\nrhemu_ok={rhemu_ok}\n"
    print(saida)
    if os.environ.get("GITHUB_OUTPUT"):
        with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as f:
            f.write(saida)
    return 0


if __name__ == "__main__":
    if sys.argv[1:] == ["alvo"]:   # usado pelo job Publicar
        print(alvo())
        sys.exit(0)
    sys.exit(main())
