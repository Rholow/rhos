"""Consoles do RH-Emu no pack, lidos de um arquivo só: rhemu/consoles.json, gerado pelo build do rhemu.

Daqui saem as pastas de jogos do microSD, a lista do LEIA-ME.txt e o que o conferir.py exige. O pack só lê o
rhemu/ (C9-14). Sem o arquivo, o build para (a reserva rhpack/consoles-reserva.json saiu na C10-1).
"""
import json
import re
from pathlib import Path

RAIZ = Path(__file__).resolve().parent.parent
DO_RHEMU = RAIZ.parent / "rhemu" / "consoles.json"
TABELA = RAIZ.parent / "rhemu" / "src" / "core" / "sistemas.cpp"
LARGURA = 88
PACOTES = (".zip", ".7z")   # valem para todos os consoles: uma linha só no LEIA-ME


class ErroConsoles(Exception):
    pass


def carregar(do_rhemu: Path = DO_RHEMU):
    """(consoles, caminho do arquivo usado). Arquivo faltando ou com erro para o build."""
    arq = do_rhemu
    if not arq.is_file():
        raise ErroConsoles(f"{arq}: não existe (é gerado pelo build do rhemu: rhemu/build/rhemu-consoles rhemu/consoles.json)")
    try:
        dados = json.loads(arq.read_text(encoding="utf-8"))
        if dados["formato"] != 1:
            raise ErroConsoles(f"{arq.name}: formato {dados['formato']} desconhecido (este pack lê o 1)")
        cs = dados["consoles"]
        for c in cs:
            if not (re.fullmatch(r"[a-z0-9]+", c["id"]) and re.fullmatch(r"[a-z0-9]+", c["pasta"]) and c["nome"].strip()
                    and type(c["pronto"]) is bool and c["extensoes"]
                    and all(re.fullmatch(r"\.[a-z0-9]+", e) for e in c["extensoes"])):
                raise ErroConsoles(f"{arq.name}: console com campo errado: {c}")
    except (ValueError, KeyError, TypeError, AttributeError) as e:
        raise ErroConsoles(f"{arq}: não consegui ler ({type(e).__name__}: {e})") from e
    for campo in ("id", "pasta"):
        if len({c[campo] for c in cs}) != len(cs):
            raise ErroConsoles(f"{arq.name}: {campo} repetido")
    if not any(c["pronto"] for c in cs):
        raise ErroConsoles(f"{arq.name}: nenhum console pronto")
    return cs, arq


def pastas(cs):
    return [f"switch/rhemu/jogos/{c['pasta']}" for c in cs if c["pronto"]]


def _junta(itens, ultimo):
    return itens[0] if len(itens) == 1 else ", ".join(itens[:-1]) + f" {ultimo} " + itens[-1]


def texto_prontos(cs):
    """Uma linha por console pronto: a pasta, o nome e os arquivos que ele abre."""
    prontos = [c for c in cs if c["pronto"]]
    coluna = max(len(c["pasta"]) for c in prontos) + len("switch/rhemu/jogos/") + 3   # a barra e 2 espaços
    linhas = []
    for c in prontos:
        soltas = [e for e in c["extensoes"] if e not in PACOTES] or c["extensoes"]
        linha = f"    {'switch/rhemu/jogos/' + c['pasta'] + '/':<{coluna}}{c['nome']} ({_junta(soltas, 'ou')})"
        aviso = c.get("aviso", "")
        if aviso and len(linha) + len(aviso) + 2 > LARGURA:
            linhas += [linha + ":", " " * (4 + coluna) + aviso]
        else:
            linhas.append(linha + (f": {aviso}" if aviso else ""))
    if all(e in c["extensoes"] for c in prontos for e in PACOTES):
        linhas.append("    Em todos, o jogo também abre dentro de um .zip ou .7z.")
    return "\n".join(linhas)


def proxima(versao):
    """A versão seguinte do pack ("0.3" -> "v0.4"); "" se não der para saber."""
    m = re.fullmatch(r"v?(\d+)\.(\d+)(?:\.\d+)*", str(versao or ""))
    return f"v{m[1]}.{int(m[2]) + 1}" if m else ""


MINIMA_EM_BREVE = (0, 5)  # D4-77: o que está "(em breve)" (o 3DS) não chega antes da v0.5


def quando_em_breve(versao):
    p = proxima(versao)
    return max(p, "v{}.{}".format(*MINIMA_EM_BREVE), key=lambda v: tuple(map(int, v[1:].split(".")))) if p else ""


def texto_em_breve(cs, versao=""):
    """versao = a do pack deste build: os "(em breve)" chegam na seguinte (D3-22)."""
    nomes = [c["nome"] for c in cs if not c["pronto"]]
    if not nomes:
        return "- Todos os consoles da biblioteca já rodam."
    quando = f"na {quando_em_breve(versao)} do RH Pack" if quando_em_breve(versao) else "numa versão nova do RH-Emu"
    palavras = ("- Aparecem na biblioteca como \"(em breve)\" e ainda não abrem: " + _junta(nomes, "e")
                + f". Chegam {quando}.").split(" ")
    linhas = [palavras[0]]
    for p in palavras[1:]:
        if len(linhas[-1]) + 1 + len(p) > LARGURA:
            linhas.append(" ")
        linhas[-1] += " " + p
    return "\n".join(linhas)


def diferencas(cs, tabela: Path = TABELA):
    """Compara com a tabela do código do RH-Emu. Só aviso: é o arquivo que vale."""
    if not tabela.is_file():
        return []
    linha = r'\{"([^"]+)", "([^"]+)", "[^"]+", "([^"]+)", "[^"]*", "[^"]+",\s*\w+,\s*\w+,\s*(true|false),'
    codigo = {m[0]: (m[1], m[2], m[3] == "true") for m in re.findall(linha, tabela.read_text(encoding="utf-8"))}
    if not codigo:
        return []
    lista = {c["id"]: (c["nome"], c["pasta"], c["pronto"]) for c in cs}
    como = {True: "pronto", False: "em breve"}
    difs = [f"{i}: falta na lista" for i in codigo if i not in lista] + [f"{i}: não existe no código" for i in lista if i not in codigo]
    for i in codigo.keys() & lista.keys():
        if codigo[i] != lista[i]:
            a, b = codigo[i], lista[i]
            difs.append(f"{i}: no código {a[0]}, {a[1]}/, {como[a[2]]}; na lista {b[0]}, {b[1]}/, {como[b[2]]}")
    return sorted(difs)
