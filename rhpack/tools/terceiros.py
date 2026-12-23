#!/usr/bin/env python3
"""Arquivos de terceiros do RH Pack, fixados num lugar só: rhpack/terceiros.lock.

O terceiros.lock diz, para cada item do packages.json, a release (tag), o endereço, o SHA-256 e o tamanho de
cada arquivo; e o commit das ferramentas e o digest das imagens do devkitPro que os workflows usam. O build
só lê esse arquivo: baixa pelo endereço fixo e para se qualquer byte for diferente.

    python3 -I rhpack/tools/terceiros.py conferir
        Baixa tudo e confere (o build faz o mesmo).
    python3 -I rhpack/tools/terceiros.py fixar "DBI (PT-BR)" ["Outro item" ...]
        Depois de mudar a versão no packages.json, ou para aceitar um arquivo que o autor trocou: baixa a
        release da versão do packages.json, mostra o antes e o depois e grava no terceiros.lock. Precisa da
        API do GitHub (GITHUB_TOKEN); sem ela, os nomes de arquivo têm de ser os mesmos que já estão lá.
"""
import argparse
import fnmatch
import hashlib
import json
import os
import shutil
import sys
import tempfile
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

RAIZ = Path(__file__).resolve().parent.parent
LISTA = RAIZ / "terceiros.lock"
PACOTES = RAIZ / "packages.json"
API = os.environ.get("GITHUB_API_URL", "https://api.github.com").rstrip("/")
UA = "rhpack-build"


class ErroTerceiros(Exception):
    pass


def lista(valor):
    return valor if isinstance(valor, list) else [valor]


def sha256(caminho: Path) -> str:
    h = hashlib.sha256()
    with open(caminho, "rb") as f:
        for bloco in iter(lambda: f.read(1 << 20), b""):
            h.update(bloco)
    return h.hexdigest()


def http(url: str, accept: str = None):
    req = urllib.request.Request(url, headers={"User-Agent": UA})
    if accept:
        req.add_header("Accept", accept)
    token = os.environ.get("GITHUB_TOKEN")
    if token and url.startswith(API + "/"):
        req.add_header("Authorization", f"Bearer {token}")
    return urllib.request.urlopen(req, timeout=60)


# ---------------------------------------------------------------- API do GitHub

def release(repo: str, tag: str):
    """A release pela API. None = a API não respondeu (limite, proxy, sem rede). 'latest' = a mais nova."""
    url = f"{API}/repos/{repo}/releases/" + ("latest" if tag == "latest" else "tags/" + urllib.parse.quote(tag, safe=""))
    try:
        with http(url, "application/vnd.github+json") as r:
            dados = json.load(r)
    except (urllib.error.URLError, TimeoutError, ValueError):
        # Um 404 aqui também sai daqui: tag com "/" (JKSV) e proxy respondem 404 à toa. Quem diz se o arquivo
        # ainda existe é o download.
        return None
    if "tag_name" not in dados:
        return None
    return {
        "tag": dados["tag_name"],
        "publicada": f"release publicada por {(dados.get('author') or {}).get('login', '?')} em {dados.get('published_at')}",
        "assets": {a["name"]: {
            "url": a["browser_download_url"],
            "sha256": (a.get("digest") or "").removeprefix("sha256:"),
            "historico": f"enviado por {(a.get('uploader') or {}).get('login', '?')}, criado em {a.get('created_at')}, "
                         f"atualizado em {a.get('updated_at')}"} for a in dados.get("assets", [])},
    }


# ---------------------------------------------------------------- lista

def carregar(caminho: Path = LISTA) -> dict:
    return json.loads(caminho.read_text(encoding="utf-8"))


def ativos(cfg: dict):
    return [i for i in cfg["itens"] if str(i.get("ativo", "sim")).lower() in ("sim", "true", "1")]


def conferir_lista(cfg: dict, fixos: dict):
    """packages.json x terceiros.lock: mesmos itens, repositórios, versões e arquivos. Devolve {nome: fixo}."""
    por_nome = {i["nome"]: i for i in fixos["itens"]}
    erros = []
    for item in ativos(cfg):
        nome, fixo = item["nome"], por_nome.get(item["nome"])
        como = f'rode: python3 -I rhpack/tools/terceiros.py fixar "{nome}"'
        if not fixo:
            erros.append(f"{nome}: não está no terceiros.lock; {como}")
            continue
        if item.get("versao") != fixo["tag"] or item["repositorio"] != fixo["repositorio"]:
            erros.append(f"{nome}: o packages.json pede {item['repositorio']} {item.get('versao')}, mas o terceiros.lock "
                         f"tem {fixo['repositorio']} {fixo['tag']}; {como}")
            continue
        nomes = [a["nome"] for a in fixo["arquivos"]]
        for padrao in lista(item["arquivo"]):
            if len(fnmatch.filter(nomes, padrao)) != 1:
                erros.append(f"{nome}: o terceiros.lock não tem um (e só um) arquivo '{padrao}'; {como}")
        inicio = f"https://github.com/{fixo['repositorio']}/releases/download/"
        for a in fixo["arquivos"]:
            if not a["url"].startswith(inicio) or len(a["sha256"]) != 64:
                erros.append(f"{nome}: {a['nome']} sem SHA-256 ou fora da página original ({a['url']})")
    sobra = set(por_nome) - {i["nome"] for i in cfg["itens"]}
    if sobra:
        erros.append("no terceiros.lock, mas não no packages.json: " + ", ".join(sorted(sobra)))
    if erros:
        raise ErroTerceiros("terceiros.lock não bate com o packages.json:\n  - " + "\n  - ".join(erros))
    return por_nome


# ---------------------------------------------------------------- download

def baixar(url: str, destino: Path):
    destino.parent.mkdir(parents=True, exist_ok=True)
    tmp = destino.with_name(destino.name + ".parcial")
    with http(url) as r, open(tmp, "wb") as f:
        shutil.copyfileobj(r, f)
    tmp.replace(destino)


def _mudou(fixo, arq, agora, rel):
    a = (rel or {}).get("assets", {}).get(arq["nome"], {})
    pagina = f"https://github.com/{fixo['repositorio']}/releases/tag/{fixo['tag']}"
    return (f"{fixo['nome']}: o arquivo {arq['nome']} da release {fixo['tag']} MUDOU NA ORIGEM\n"
            f"      esperado (terceiros.lock): {arq['sha256']}  {arq['bytes']} bytes\n"
            f"      na origem agora:           {agora}\n"
            + (f"      {a['historico']}; {rel['publicada']}\n" if a else "")
            + f"      Veja em {pagina} se a troca é do autor. Se for, aceite com:\n"
            f'      python3 -I rhpack/tools/terceiros.py fixar "{fixo["nome"]}"  (e commit do terceiros.lock)')


def obter(fixo: dict, pasta: Path, cache: Path = None):
    """Baixa (ou pega do cache) os arquivos de um item, conferindo cada um. Devolve [(arq, caminho)].

    O cache só vale se a API confirmar que o arquivo na origem ainda é o mesmo: assim uma troca feita pelo
    autor aparece mesmo com o arquivo certo guardado."""
    rel = release(fixo["repositorio"], fixo["tag"])
    prontos, erros = [], []
    for arq in fixo["arquivos"]:
        destino = pasta / arq["nome"]
        na_origem = rel["assets"].get(arq["nome"]) if rel else None
        if rel and not na_origem:
            erros.append(f"{fixo['nome']}: o arquivo {arq['nome']} SUMIU da release {fixo['tag']} de {fixo['repositorio']} "
                         f"(há: {', '.join(rel['assets']) or 'nenhum'})")
            continue
        if na_origem and na_origem["sha256"] and na_origem["sha256"] != arq["sha256"]:
            erros.append(_mudou(fixo, arq, na_origem["sha256"], rel))
            continue
        guardado = cache / arq["sha256"] if cache else None
        if guardado and guardado.is_file() and na_origem and na_origem["sha256"] and sha256(guardado) == arq["sha256"]:
            destino.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(guardado, destino)
            prontos.append((arq, destino, "cache"))
            continue
        try:
            baixar(arq["url"], destino)
        except urllib.error.HTTPError as e:
            erros.append(f"{fixo['nome']}: não consegui baixar {arq['nome']} (HTTP {e.code}): "
                         + ("o arquivo ou a release SUMIU da origem. " if e.code == 404 else "") + arq["url"])
            continue
        except (urllib.error.URLError, OSError) as e:
            erros.append(f"{fixo['nome']}: não consegui baixar {arq['nome']} ({e}): {arq['url']}")
            continue
        soma, tam = sha256(destino), destino.stat().st_size
        if soma != arq["sha256"] or tam != arq["bytes"]:
            erros.append(_mudou(fixo, arq, f"{soma}  {tam} bytes", rel))
            continue
        if guardado:
            guardado.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(destino, guardado)
        prontos.append((arq, destino, "baixado"))
    if erros:
        raise ErroTerceiros("\n  - ".join(erros))
    return prontos


# ---------------------------------------------------------------- fixar

def fixar(nomes):
    cfg, fixos = json.loads(PACOTES.read_text(encoding="utf-8")), carregar()
    itens = {i["nome"]: i for i in cfg["itens"]}
    for nome in nomes:
        item = itens.get(nome)
        if not item:
            raise ErroTerceiros(f"{nome}: não existe no packages.json (há: {', '.join(itens)})")
        repo, tag = item["repositorio"], item["versao"]
        velho = next((i for i in fixos["itens"] if i["nome"] == nome), None)
        rel = release(repo, tag)
        if rel:
            assets = {n: a["url"] for n, a in rel["assets"].items()}
        elif velho:
            print(f"{nome}: sem a API do GitHub; usando os mesmos nomes de arquivo do terceiros.lock")
            assets = {a["nome"]: f"https://github.com/{repo}/releases/download/{tag}/{urllib.parse.quote(a['nome'])}"
                      for a in velho["arquivos"]}
        else:
            raise ErroTerceiros(f"{nome}: sem a API do GitHub não sei os arquivos da release {tag}")
        novo = {"nome": nome, "repositorio": repo, "tag": tag, "arquivos": []}
        for padrao in lista(item["arquivo"]):
            achados = fnmatch.filter(assets, padrao)
            if len(achados) != 1:
                raise ErroTerceiros(f"{nome}: '{padrao}' achou {len(achados)} arquivos na release {tag} (há: {', '.join(assets)})")
            with tempfile.TemporaryDirectory() as t:
                arq = Path(t) / "arquivo"
                baixar(assets[achados[0]], arq)
                novo["arquivos"].append({"nome": achados[0], "url": assets[achados[0]], "sha256": sha256(arq),
                                         "bytes": arq.stat().st_size})
        antes = {a["nome"]: a["sha256"] for a in (velho or {}).get("arquivos", [])}
        print(f"{nome}: {(velho or {}).get('tag', '(novo)')} -> {tag}")
        for a in novo["arquivos"]:
            print(f"  {a['nome']}: {antes.get(a['nome'], '(novo)')} -> {a['sha256']}"
                  + ("  (igual)" if antes.get(a["nome"]) == a["sha256"] else ""))
        if velho:
            fixos["itens"][fixos["itens"].index(velho)] = novo
        else:
            fixos["itens"].append(novo)
    LISTA.write_text(json.dumps(fixos, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"gravado em {LISTA.name}")


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = ap.add_subparsers(dest="acao", required=True)
    sub.add_parser("conferir")
    sub.add_parser("fixar").add_argument("itens", nargs="+")
    a = ap.parse_args()
    if a.acao == "fixar":
        fixar(a.itens)
        return 0
    cfg, erros = json.loads(PACOTES.read_text(encoding="utf-8")), []
    for fixo in conferir_lista(cfg, carregar()).values():
        with tempfile.TemporaryDirectory() as t:
            try:
                for arq, _, _ in obter(fixo, Path(t)):
                    print(f"ok    {fixo['nome']} {fixo['tag']}: {arq['nome']}")
            except ErroTerceiros as e:
                erros.append(str(e))
    if erros:
        raise ErroTerceiros("arquivos de terceiros com problema:\n  - " + "\n  - ".join(erros))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except ErroTerceiros as e:
        print(f"\nERRO: {e}", file=sys.stderr)
        sys.exit(1)
