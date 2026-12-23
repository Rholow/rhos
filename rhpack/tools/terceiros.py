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
    python3 -I rhpack/tools/terceiros.py fixar-temas
        Baixa os temas da lista "temas" do packages.json pela API do Themezer e grava o SHA-256 e o tamanho de
        cada um na lista "temas" do terceiros.lock (D2-1).

Temas (D2-1): não vêm do GitHub, vêm do Themezer (themezer.net), a fonte original. O endereço é sempre
https://api.themezer.net/switch/themes/<código>/download, o mesmo do botão "Download" do site; o build baixa a
cada vez (sem cache) e para se o SHA-256 ou o tamanho mudarem.
"""
import argparse
import fnmatch
import hashlib
import json
import os
import re
import shutil
import sys
import tempfile
import urllib.error
import urllib.parse
import urllib.request
import zipfile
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


THEMEZER = "https://api.themezer.net/switch/themes/{}/download"


def url_tema(codigo: str) -> str:
    return THEMEZER.format(codigo)


def conferir_temas(cfg: dict, fixos: dict):
    """packages.json x terceiros.lock nos temas: mesmos códigos, endereço do Themezer e SHA-256. Devolve [(tema, fixo)]."""
    temas, por_codigo = cfg.get("temas", []), {t["codigo"]: t for t in fixos.get("temas", [])}
    erros, pares = [], []
    como = "rode: python3 -I rhpack/tools/terceiros.py fixar-temas"
    nomes = [t["arquivo"] for t in temas]
    if len(set(nomes)) != len(nomes):
        erros.append("dois temas com o mesmo arquivo")
    for t in temas:
        fixo = por_codigo.get(t["codigo"])
        if not re.fullmatch(r"[0-9A-F]+", t["codigo"]):
            erros.append(f"{t['nome']}: código inválido {t['codigo']!r}")
        elif not re.fullmatch(r"themes/[a-z0-9-]+\.nxtheme", t["arquivo"]):
            erros.append(f"{t['nome']}: nome {t['arquivo']!r} fora de themes/ ou com caractere especial")
        elif not fixo:
            erros.append(f"{t['nome']} ({t['codigo']}): não está no terceiros.lock; {como}")
        elif fixo["url"] != url_tema(t["codigo"]) or len(fixo["sha256"]) != 64:
            erros.append(f"{t['nome']}: sem SHA-256 ou fora do Themezer ({fixo['url']})")
        else:
            pares.append((t, fixo))
    sobra = set(por_codigo) - {t["codigo"] for t in temas}
    if sobra:
        erros.append("tema no terceiros.lock, mas não no packages.json: " + ", ".join(sorted(sobra)))
    if erros:
        raise ErroTerceiros("temas do terceiros.lock não batem com o packages.json:\n  - " + "\n  - ".join(erros))
    return pares


def conferir_nxtheme(caminho: Path, tema: dict):
    """O .nxtheme do Themezer é um zip com info.json; o Id tem o código e o Target é a tela do tema."""
    try:
        with zipfile.ZipFile(caminho) as z:
            info = json.loads(z.read("info.json").decode("utf-8-sig"))
    except (zipfile.BadZipFile, KeyError, ValueError) as e:
        raise ErroTerceiros(f"{tema['nome']}: o arquivo baixado não é um .nxtheme ({e})")
    if f":{tema['codigo']}:" not in str(info.get("Id", "")) or info.get("Target") != tema["alvo"]:
        raise ErroTerceiros(f"{tema['nome']}: o info.json diz Id={info.get('Id')!r} e Target={info.get('Target')!r}; "
                            f"esperado o código {tema['codigo']} e a tela {tema['alvo']!r}")
    return info


def obter_tema(tema: dict, fixo: dict, destino: Path):
    """Baixa um tema do Themezer e confere SHA-256, tamanho e o info.json. Sem cache (D2-1)."""
    pagina = f"https://themezer.net/switch/themes/{tema['codigo']}"
    try:
        baixar(fixo["url"], destino)
    except urllib.error.HTTPError as e:
        raise ErroTerceiros(f"{tema['nome']}: o Themezer recusou o download (HTTP {e.code}): {fixo['url']}")
    except (urllib.error.URLError, OSError) as e:
        raise ErroTerceiros(f"{tema['nome']}: não consegui baixar do Themezer ({e}): {fixo['url']}")
    soma, tam = sha256(destino), destino.stat().st_size
    if soma != fixo["sha256"] or tam != fixo["bytes"]:
        raise ErroTerceiros(f"{tema['nome']} ({tema['codigo']}) MUDOU NO THEMEZER\n"
                            f"      esperado (terceiros.lock): {fixo['sha256']}  {fixo['bytes']} bytes\n"
                            f"      no Themezer agora:         {soma}  {tam} bytes\n"
                            f"      Veja em {pagina} se a troca é do autor. Se for, aceite com:\n"
                            f"      python3 -I rhpack/tools/terceiros.py fixar-temas  (e commit do terceiros.lock)")
    conferir_nxtheme(destino, tema)
    return destino


def fixar_temas():
    cfg, fixos = json.loads(PACOTES.read_text(encoding="utf-8")), carregar()
    antes = {t["codigo"]: t["sha256"] for t in fixos.get("temas", [])}
    novos = []
    for t in cfg.get("temas", []):
        with tempfile.TemporaryDirectory() as d:
            arq = Path(d) / "tema.nxtheme"
            baixar(url_tema(t["codigo"]), arq)
            conferir_nxtheme(arq, t)
            novo = {"codigo": t["codigo"], "url": url_tema(t["codigo"]), "sha256": sha256(arq), "bytes": arq.stat().st_size}
        print(f"{t['nome']} ({t['codigo']}): {antes.get(t['codigo'], '(novo)')} -> {novo['sha256']}  {novo['bytes']} bytes"
              + ("  (igual)" if antes.get(t["codigo"]) == novo["sha256"] else ""))
        novos.append(novo)
    fixos["temas"] = novos
    LISTA.write_text(json.dumps(fixos, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"gravado em {LISTA.name}")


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
    sub.add_parser("fixar-temas")
    a = ap.parse_args()
    if a.acao == "fixar":
        fixar(a.itens)
        return 0
    if a.acao == "fixar-temas":
        fixar_temas()
        return 0
    cfg, erros = json.loads(PACOTES.read_text(encoding="utf-8")), []
    for fixo in conferir_lista(cfg, carregar()).values():
        with tempfile.TemporaryDirectory() as t:
            try:
                for arq, _, _ in obter(fixo, Path(t)):
                    print(f"ok    {fixo['nome']} {fixo['tag']}: {arq['nome']}")
            except ErroTerceiros as e:
                erros.append(str(e))
    for tema, fixo in conferir_temas(cfg, carregar()):
        with tempfile.TemporaryDirectory() as t:
            try:
                obter_tema(tema, fixo, Path(t) / "tema.nxtheme")
                print(f"ok    tema {tema['nome']} ({tema['codigo']}): {tema['arquivo']}")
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
