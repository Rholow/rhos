#!/usr/bin/env python3
"""Artifacts do GitHub Actions: apaga os velhos e explica quando o envio falha (workflow forwarders.yml).

A cota de armazenamento de artifacts é da conta toda (C8-6). Cheia, o upload-artifact falha com uma mensagem
em inglês no meio do log; aqui ela vira um aviso que diz o que aconteceu e o que fazer.

    python3 -I rhpack/tools/artefatos.py limpar
        Apaga os artifacts do repositório, menos os desta execução, os de execuções ainda em andamento e os de
        qualquer execução criada há menos de 2 horas (ou enviados há menos de 2 horas): um build que acabou de
        enviar os forwarders ainda pode estar baixando (D3-4). Se a API recusar, avisa e segue: a limpeza nunca
        derruba o workflow.
    python3 -I rhpack/tools/artefatos.py explicar --job "Gerar forwarders" --envio failure
        Termina com 0 se o envio deu certo. Se falhou, lê as anotações do job pela API e termina com erro
        dizendo se foi a cota ou outra coisa.

Usa GITHUB_TOKEN, GITHUB_REPOSITORY, GITHUB_RUN_ID e GITHUB_API_URL (o Actions define todas).
"""

import argparse
import datetime
import json
import os
import re
import sys
import urllib.error
import urllib.request

API = os.environ.get("GITHUB_API_URL", "https://api.github.com").rstrip("/")
REPO = os.environ.get("GITHUB_REPOSITORY", "")
RUN = os.environ.get("GITHUB_RUN_ID", "")
COTA = re.compile(r"quota|storage limit", re.I)
# Artifact (ou execução) mais novo que isto fica, mesmo de execução terminada (D3-4).
NOVO = datetime.timedelta(hours=2)


def recente(quando, agora):
    """Data da API ("2026-12-23T20:04:11Z") há menos de 2 horas. Sem data, conta como recente (não apaga)."""
    try:
        t = datetime.datetime.fromisoformat(str(quando).replace("Z", "+00:00"))
    except ValueError:
        return True
    return agora - t < NOVO


def pedir(caminho, metodo="GET"):
    req = urllib.request.Request(f"{API}/repos/{REPO}/{caminho}", method=metodo,
                                 headers={"Accept": "application/vnd.github+json", "User-Agent": "rhpack-artefatos"})
    if os.environ.get("GITHUB_TOKEN"):
        req.add_header("Authorization", f"Bearer {os.environ['GITHUB_TOKEN']}")
    with urllib.request.urlopen(req, timeout=60) as r:
        corpo = r.read()
    return json.loads(corpo) if corpo else None


def paginas(caminho, chave=None):
    """Todas as páginas de uma lista da API."""
    todos, n = [], 1
    while True:
        r = pedir(f"{caminho}{'&' if '?' in caminho else '?'}per_page=100&page={n}")
        parte = r[chave] if chave else r
        todos += parte
        if len(parte) < 100:
            return todos
        n += 1


def comando(tipo, texto):
    """Anotação do Actions (aparece no resumo da execução)."""
    print(f"::{tipo}::" + texto.replace("%", "%25").replace("\r", "").replace("\n", "%0A"), flush=True)


def limpar():
    try:
        lista = paginas("actions/artifacts", "artifacts")
    except (urllib.error.URLError, OSError, ValueError, KeyError) as e:
        comando("warning", f"Não consegui listar os artifacts antigos ({e}); seguindo sem limpar.")
        return 0
    situacao, apagados, bytes_ = {}, 0, 0
    agora = datetime.datetime.now(datetime.timezone.utc)
    if os.environ.get("RHPACK_AGORA"):   # só nos testes
        agora = datetime.datetime.fromisoformat(os.environ["RHPACK_AGORA"])
    for a in lista:
        run = str((a.get("workflow_run") or {}).get("id") or "")
        if a.get("expired"):
            continue   # o GitHub já apagou o conteúdo; não ocupa a cota
        if run == RUN:
            continue
        try:
            if recente(a.get("created_at"), agora):
                print(f"fica (enviado há menos de 2 horas): {a['name']}")
                continue
            if run and run not in situacao:
                try:
                    r = pedir(f"actions/runs/{run}")
                    situacao[run] = (r["status"], r.get("created_at"))
                except urllib.error.HTTPError as e:
                    if e.code != 404:
                        raise
                    situacao[run] = ("completed", "2000-01-01T00:00:00Z")   # a execução já foi apagada
            estado, criada = situacao.get(run, ("completed", "2000-01-01T00:00:00Z"))
            if estado != "completed":
                print(f"fica (execução {run} em andamento): {a['name']}")
                continue
            if recente(criada, agora):
                print(f"fica (execução {run} criada há menos de 2 horas): {a['name']}")
                continue
            pedir(f"actions/artifacts/{a['id']}", "DELETE")
        except (urllib.error.URLError, OSError) as e:
            comando("warning", f"Não consegui apagar o artifact {a['name']} ({e}).")
            continue
        apagados += 1
        bytes_ += a.get("size_in_bytes", 0)
        print(f"apagado: {a['name']} ({a.get('size_in_bytes', 0) / 1e6:.1f} MB, execução {run or '?'})")
    print(f"{apagados} artifact(s) antigo(s) apagado(s), {bytes_ / 1e6:.1f} MB.")
    return 0


def explicar(job, envio):
    if envio == "success":
        print("Artefato publicado e conferido.")
        return 0
    if envio not in ("failure", "cancelled"):
        comando("error", "O artefato não foi enviado porque um passo anterior falhou: veja o erro dele acima.")
        return 1
    mensagens, erro_api = [], None
    try:
        for j in paginas(f"actions/runs/{RUN}/jobs", "jobs"):
            if j["name"].startswith(job):
                mensagens += [n.get("message") or "" for n in paginas(f"check-runs/{j['id']}/annotations")]
    except (urllib.error.URLError, OSError, ValueError, KeyError) as e:
        erro_api = e
    cota = next((m for m in mensagens if COTA.search(m)), None)
    if cota:
        comando("error", "COTA DE ARTIFACTS CHEIA: os forwarders foram gerados e conferidos, mas o GitHub não deixou "
                "guardar o artefato porque o espaço de artifacts da conta acabou. Os artifacts antigos deste "
                "repositório já foram apagados no começo desta execução; o GitHub só recalcula o espaço a cada 6 a "
                "12 horas.\nO que fazer: espere umas 12 horas e rode de novo. Se continuar, apague artifacts dos "
                "outros repositórios da conta (Actions > execução > Artifacts) ou veja Settings > Billing and "
                f"plans.\nMensagem do GitHub: {cota.strip()}")
        return 1
    upload = [m.strip() for m in mensagens if re.search(r"artifact|upload", m, re.I)]
    comando("error", "O envio do artefato falhou, e não foi por cota. "
            + (f"Mensagem do GitHub: {upload[0]}" if upload else
               f"Não consegui ler a mensagem do GitHub ({erro_api})." if erro_api else
               "O GitHub não deixou nenhuma mensagem: veja o passo do envio no job."))
    return 1


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = ap.add_subparsers(dest="acao", required=True)
    sub.add_parser("limpar")
    e = sub.add_parser("explicar")
    e.add_argument("--job", required=True, help="começo do nome do job que enviou")
    e.add_argument("--envio", default="", help="outcome do passo de envio (success, failure, vazio)")
    a = ap.parse_args()
    if not REPO or not RUN:
        ap.error("faltam GITHUB_REPOSITORY e GITHUB_RUN_ID")
    return limpar() if a.acao == "limpar" else explicar(a.job, a.envio)


if __name__ == "__main__":
    sys.exit(main())
