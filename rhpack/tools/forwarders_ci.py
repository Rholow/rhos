#!/usr/bin/env python3
"""Gera os forwarders .nsp do RH Pack no GitHub Actions (workflow .github/workflows/forwarders.yml).

Um forwarder é um ícone no menu do Switch que abre um .nro pelo caminho, como aplicativo (memória
cheia). Base: switchbrew/nx-hbloader com o DEFAULT_NRO trocado; .nsp com exefs + control, sem romfs
e sem logo, montado por nsp_pack.py (código do RH Pack: a página original do hacBrewPack não existe
mais, D-79) e conferido pelo hactool (SciresM/hactool). Terceiros só das páginas originais no GitHub,
baixados e compilados na hora.

    python3 rhpack/tools/forwarders_ci.py --apps todos --keyset ARQ --tmp PASTA --saida PASTA

Da chave, só header_key e key_area_key_application_00 são lidas (por nsp_pack.py, na memória, nunca
impressas); o hactool recebe só o caminho do arquivo. A saída do hactool nunca é impressa inteira: só linhas escolhidas, e qualquer sequência hexadecimal
longa (32 ou mais dígitos, o tamanho de uma chave) vira "[oculto]" antes de aparecer no log.
Decisões: rhemu/docs/decisoes.md (D-59, D-60, D-79) e rhpack/docs/decisoes-v0.1.md (E4-7, E5b, E7-4).
"""

import argparse
import fnmatch
import hashlib
import io
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import urllib.request
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import nsp_pack  # noqa: E402

RAIZ_PACK = Path(__file__).resolve().parent.parent
RAIZ_REPO = RAIZ_PACK.parent

AUTOR = "Rholow"
VERSAO = "1.0.0"

HBLOADER = "https://github.com/switchbrew/nx-hbloader.git"
HACTOOL = "https://github.com/SciresM/hactool.git"

# nome no menu, nome do .nsp (único, sem espaço; D-79), Title ID, .nro que abre, nome curto do npdm (até 16 bytes), de onde vem o ícone
APPS = {
    "rhemu": {
        "nome": "RH-Emu", "arquivo": "RH-Emu.nsp", "tid": "0552484C45000000", "nro": "sdmc:/switch/rhemu/rhemu.nro",
        "npdm": "RHEmu",
        # O rhemu.nro é feito sem ICON no CMake: o ícone dele é o padrão da libnx (D-79).
        "icone": ("libnx", "default_icon.jpg"),
    },
    "rhlauncher": {
        "nome": "RH Launcher", "arquivo": "RH-Launcher.nsp", "tid": "0552484C41000000", "nro": "sdmc:/hbmenu.nro",
        "npdm": "RHLauncher",
        "icone": ("repo", "rhpack/apps/rhlauncher/forwarder/icon.jpg"),
    },
    "geforcenow": {
        "nome": "GeForce NOW", "arquivo": "GeForce-NOW.nsp", "tid": "0552484C47000000", "nro": "sdmc:/switch/opennow/opennow.nro",
        "npdm": "RHGeForceNOW",
        "icone": ("release", "OpenCloudGaming/OpenNOW-Switch", "SwitchNOW-*.nro"),
    },
    "xboxcloud": {
        "nome": "Xbox Cloud Gaming", "arquivo": "Xbox-Cloud-Gaming.nsp", "tid": "0552484C58000000", "nro": "sdmc:/switch/green-nx/green-nx.nro",
        "npdm": "RHXboxCloud",
        "icone": ("release", "rmrf404/green-nx", "green-nx.nro"),
    },
    "moonlight": {
        "nome": "Moonlight", "arquivo": "Moonlight.nsp", "tid": "0552484C4D000000", "nro": "sdmc:/switch/moonlight/moonlight.nro",
        "npdm": "RHMoonlight",
        "icone": ("release", "XITRIX/Moonlight-Switch", "Moonlight-Switch*.nro"),
    },
}

HEX_LONGO = re.compile(r"[0-9a-fA-F]{32,}")


def limpar(texto):
    """Tira do texto qualquer coisa com cara de chave antes de imprimir."""
    return HEX_LONGO.sub("[oculto]", texto)


def log(msg):
    print(f"[forwarders] {limpar(msg)}", flush=True)


def rodar(cmd, cwd=None, env=None, mostrar_erro=True):
    r = subprocess.run([str(c) for c in cmd], cwd=cwd, env=env,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
    if r.returncode != 0:
        if mostrar_erro:
            # Só o fim da saída, sempre limpo; nunca a linha de comando inteira.
            print(limpar(r.stdout[-3000:]), flush=True)
        raise SystemExit(f"[forwarders] falhou: {Path(str(cmd[0])).name} (código {r.returncode})")
    return r.stdout


def clonar(url, destino):
    rodar(["git", "clone", "-q", "--depth", "1", url, destino])
    rev = rodar(["git", "rev-parse", "--short", "HEAD"], cwd=destino).strip()
    log(f"{url} commit {rev}")
    return rev


def compilar_ferramenta(src, exe_nome):
    if not (src / "config.mk").exists() and (src / "config.mk.template").exists():
        shutil.copy(src / "config.mk.template", src / "config.mk")
    rodar(["make", f"-j{os.cpu_count() or 2}"], cwd=src)
    exe = src / exe_nome
    if not exe.is_file():
        raise SystemExit(f"[forwarders] {exe_nome} não saiu do build")
    return exe


# ---------- ícone ----------

def baixar(url, token=None, aceitar=None):
    req = urllib.request.Request(url, headers={"User-Agent": "rhpack-forwarders"})
    if token and url.startswith("https://api.github.com/"):
        req.add_header("Authorization", f"Bearer {token}")
    if aceitar:
        req.add_header("Accept", aceitar)
    with urllib.request.urlopen(req, timeout=120) as r:
        return r.read()


def icone_do_nro(dados):
    """Lê o ícone JPEG da seção ASET de um .nro (logo depois do fim do NRO)."""
    if dados[0x10:0x14] != b"NRO0":
        raise SystemExit("[forwarders] o arquivo baixado não é um .nro")
    tam = struct.unpack_from("<I", dados, 0x18)[0]
    if dados[tam:tam + 4] != b"ASET":
        raise SystemExit("[forwarders] o .nro não tem seção ASET (sem ícone)")
    off, size = struct.unpack_from("<QQ", dados, tam + 8)
    if size == 0:
        raise SystemExit("[forwarders] o .nro não tem ícone na ASET")
    return dados[tam + off: tam + off + size]


def obter_icone(app, devkitpro, token):
    fonte = app["icone"]
    if fonte[0] == "repo":
        return (RAIZ_REPO / fonte[1]).read_bytes(), fonte[1]
    if fonte[0] == "libnx":
        p = Path(devkitpro) / "libnx" / fonte[1]
        return p.read_bytes(), f"libnx/{fonte[1]}"
    _, repo, padrao = fonte
    # Última release estável primeiro; se ela não tiver o .nro, as estáveis anteriores. Aceita o .nro
    # solto ou dentro de um .zip; nunca o do Switch 2.
    rels = json.loads(baixar(f"https://api.github.com/repos/{repo}/releases?per_page=10", token))
    vistos = []
    for rel in [r for r in rels if not r.get("prerelease") and not r.get("draft")]:
        assets = [x for x in rel.get("assets", []) if "switch2" not in x["name"].lower()]
        vistos.append(f"{rel.get('tag_name')}: " + ", ".join(x["name"] for x in rel.get("assets", [])))
        ordem = [x for x in assets if fnmatch.fnmatch(x["name"], padrao)] + \
                [x for x in assets if x["name"].lower().endswith(".nro")] + \
                [x for x in assets if x["name"].lower().endswith(".zip")]
        for x in ordem:
            dados = baixar(x["url"], token, aceitar="application/octet-stream")
            if x["name"].lower().endswith(".zip"):
                with zipfile.ZipFile(io.BytesIO(dados)) as z:
                    nros = [n for n in z.namelist() if n.lower().endswith(".nro") and "switch2" not in n.lower()]
                    if not nros:
                        continue
                    dados = z.read(nros[0])
                    origem = f"{repo} {rel.get('tag_name')} {x['name']}:{nros[0]}"
            else:
                origem = f"{repo} {rel.get('tag_name')} {x['name']}"
            return icone_do_nro(dados), origem
    raise SystemExit(f"[forwarders] {repo}: nenhum .nro ({padrao}) nas releases estáveis recentes. "
                     f"Arquivos vistos: {' | '.join(vistos[:3])}")


def jpeg_256(dados, destino):
    from PIL import Image
    img = Image.open(io.BytesIO(dados)).convert("RGB")
    if img.size != (256, 256):
        img = img.resize((256, 256), Image.LANCZOS)
    img.save(destino, "JPEG", quality=95, progressive=False, optimize=False)


# ---------- montagem ----------

def compilar_hbloader(base, destino, app, env):
    shutil.copytree(base, destino, ignore=shutil.ignore_patterns(".git"))
    main_c = destino / "source" / "main.c"
    txt = main_c.read_text()
    antigo = '#define DEFAULT_NRO "sdmc:/hbmenu.nro"'
    if antigo not in txt:
        raise SystemExit("[forwarders] o nx-hbloader mudou: DEFAULT_NRO não é mais sdmc:/hbmenu.nro")
    main_c.write_text(txt.replace(antigo, f'#define DEFAULT_NRO "{app["nro"]}"'))
    js = destino / "hbl.json"
    npdm = json.loads(js.read_text())
    npdm["name"] = app["npdm"]
    for k in ("title_id", "title_id_range_min", "title_id_range_max", "program_id"):
        if k in npdm:
            npdm[k] = "0x" + app["tid"].lower()
    js.write_text(json.dumps(npdm, indent=4))
    rodar(["make", f"-j{os.cpu_count() or 2}"], cwd=destino, env=env)
    for f in ("hbl.nso", "hbl.npdm", "hbl.elf"):
        if not (destino / f).is_file():
            raise SystemExit(f"[forwarders] {f} não saiu do build do nx-hbloader")
    if app["nro"].encode() + b"\0" not in (destino / "hbl.elf").read_bytes():
        raise SystemExit("[forwarders] o caminho do .nro não está no hbl.elf")


def ler_npdm_tid(npdm):
    if npdm[:4] != b"META":
        raise SystemExit("[forwarders] main.npdm sem META")
    aci_off = struct.unpack_from("<I", npdm, 0x70)[0]
    if npdm[aci_off:aci_off + 4] != b"ACI0":
        raise SystemExit("[forwarders] main.npdm sem ACI0")
    return "%016X" % struct.unpack_from("<Q", npdm, aci_off + 0x10)[0]


def ler_nacp_nome(nacp):
    nome = nacp[0:0x200].split(b"\0")[0].decode("utf-8", "replace")
    autor = nacp[0x200:0x300].split(b"\0")[0].decode("utf-8", "replace")
    return nome, autor


def conferir_nsp(hactool, keyset, nsp, app, tmp):
    """Abre o .nsp com o hactool e confere Title ID, nome, autor, ícone e o npdm."""
    tmp.mkdir(parents=True, exist_ok=True)
    pasta = tmp / "nsp"
    rodar([hactool, "-k", keyset, "-t", "pfs0", nsp, f"--outdir={pasta}"], mostrar_erro=False)
    ncas = sorted(pasta.glob("*.nca"))
    tipos = {}
    for nca in ncas:
        info = rodar([hactool, "-y", "-k", keyset, nca], mostrar_erro=False)
        falhas = [l for l in info.splitlines() if "(FAIL)" in l and "Signature" not in l]
        if falhas or "Superblock Hash (GOOD)" not in info:
            raise SystemExit(f"[forwarders] hash inválido em {nca.name[:8]}…: "
                             + "; ".join(l.split(":")[0].strip() for l in falhas))
        tid = re.search(r"Title ID:\s+([0-9a-fA-F]{16})", info)
        tipo = re.search(r"Content Type:\s+(\w+)", info)
        if not tid or not tipo:
            raise SystemExit(f"[forwarders] hactool não leu o cabeçalho de {nca.name[:8]}…")
        if tid.group(1).upper() != app["tid"]:
            raise SystemExit(f"[forwarders] NCA {tipo.group(1)} com Title ID {tid.group(1)}, esperado {app['tid']}")
        tipos[tipo.group(1)] = nca
    if set(tipos) != {"Program", "Control", "Meta"}:
        raise SystemExit(f"[forwarders] NCAs inesperadas: {sorted(tipos)}")
    ctl = tmp / "control"
    rodar([hactool, "-k", keyset, f"--romfsdir={ctl}", tipos["Control"]], mostrar_erro=False)
    nome, autor = ler_nacp_nome((ctl / "control.nacp").read_bytes())
    if (nome, autor) != (app["nome"], AUTOR):
        raise SystemExit(f"[forwarders] NACP com nome '{nome}' e autor '{autor}'")
    icone = ctl / "icon_AmericanEnglish.dat"
    if not icone.is_file() or icone.read_bytes()[:2] != b"\xff\xd8":
        raise SystemExit("[forwarders] ícone ausente no control")
    exefs = tmp / "exefs"
    rodar([hactool, "-k", keyset, f"--exefsdir={exefs}", tipos["Program"]], mostrar_erro=False)
    tid_npdm = ler_npdm_tid((exefs / "main.npdm").read_bytes())
    if tid_npdm != app["tid"] or not (exefs / "main").is_file():
        raise SystemExit(f"[forwarders] main.npdm com Title ID {tid_npdm}")
    # CNMT: aplicativo com o Title ID certo, listando o Program e o Control com os hashes das NCAs.
    meta = tmp / "meta"
    rodar([hactool, "-k", keyset, f"--section0dir={meta}", tipos["Meta"]], mostrar_erro=False)
    cnmts = list(meta.glob("Application_*.cnmt"))
    if len(cnmts) != 1:
        raise SystemExit("[forwarders] CNMT ausente na NCA Meta")
    c = cnmts[0].read_bytes()
    tid_c, tipo_c, n = struct.unpack_from("<Q", c, 0)[0], c[0xC], struct.unpack_from("<H", c, 0x10)[0]
    if "%016X" % tid_c != app["tid"] or tipo_c != 0x80 or n != 2:
        raise SystemExit("[forwarders] CNMT com Title ID, tipo ou número de conteúdos errado")
    esperados = {1: tipos["Program"], 3: tipos["Control"]}
    for i in range(n):
        r = c[0x30 + i * 0x38: 0x30 + (i + 1) * 0x38]
        arq = esperados.pop(r[0x36], None)
        if arq is None or hashlib.sha256(arq.read_bytes()).digest() != r[:0x20] \
                or r[0x20:0x30].hex() + ".nca" != arq.name:
            raise SystemExit("[forwarders] CNMT não bate com as NCAs do .nsp")
    log(f"  conferido: 3 NCAs (Program, Control, Meta) com Title ID {app['tid']}; "
        f"NACP nome '{nome}', autor '{autor}'; ícone JPEG {icone.stat().st_size} bytes; "
        f"main.npdm {tid_npdm}; exefs/main presente; CNMT lista Program e Control com os hashes certos")


def gerar(chave_app, app, ferr, keyset, tmp, saida, env, token):
    log(f"== {app['nome']} [{app['tid']}] -> {app['nro']}")
    t = tmp / chave_app
    t.mkdir(parents=True)
    compilar_hbloader(ferr["hbloader_src"], t / "hbl", app, env)
    exefs, control = t / "pastas" / "exefs", t / "pastas" / "control"
    exefs.mkdir(parents=True)
    control.mkdir(parents=True)
    shutil.copy(t / "hbl" / "hbl.nso", exefs / "main")
    shutil.copy(t / "hbl" / "hbl.npdm", exefs / "main.npdm")
    if ler_npdm_tid((exefs / "main.npdm").read_bytes()) != app["tid"]:
        raise SystemExit("[forwarders] Title ID errado no hbl.npdm")
    rodar([Path(env["DEVKITPRO"]) / "tools" / "bin" / "nacptool", "--create", app["nome"], AUTOR, VERSAO,
           control / "control.nacp", f"--titleid={app['tid']}"])
    dados, origem = obter_icone(app, env["DEVKITPRO"], token)
    jpeg_256(dados, control / "icon_AmericanEnglish.dat")
    log(f"  ícone: {origem}")
    nsp = t / "forwarder.nsp"
    nsp_pack.montar_nsp(app["tid"],
                        {f: (exefs / f).read_bytes() for f in ("main", "main.npdm")},
                        {f.name: f.read_bytes() for f in sorted(control.iterdir())},
                        keyset, nsp)
    conferir_nsp(ferr["hactool"], keyset, nsp, app, t / "conferir")
    final = saida / app["arquivo"]
    if final.exists():
        raise SystemExit(f"[forwarders] {final.name} já existe na saída: nome repetido")
    shutil.move(str(nsp), final)
    shutil.rmtree(t, ignore_errors=True)
    log(f"  pronto: {final.name} ({final.stat().st_size} bytes)")


def dentro_do_repo(p):
    try:
        p.resolve().relative_to(RAIZ_REPO)
        return True
    except ValueError:
        return False


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--apps", default="todos", help="todos ou lista separada por vírgula: " + ",".join(APPS))
    ap.add_argument("--keyset", type=Path, required=True, help="caminho da prod.keys (fora do repositório)")
    ap.add_argument("--tmp", type=Path, required=True)
    ap.add_argument("--saida", type=Path, required=True)
    a = ap.parse_args()

    escolha = list(APPS) if a.apps == "todos" else [x.strip() for x in a.apps.split(",") if x.strip()]
    for x in escolha:
        if x not in APPS:
            ap.error(f"app desconhecido: {x}")
    for p in (a.keyset, a.tmp, a.saida):
        if dentro_do_repo(p):
            ap.error("chave, --tmp e --saida precisam ficar fora do repositório")
    if not a.keyset.is_file():
        ap.error("o arquivo de --keyset não existe")
    env = dict(os.environ)
    env.setdefault("DEVKITPRO", "/opt/devkitpro")
    token = os.environ.get("GITHUB_TOKEN")

    nomes = [APPS[x]["arquivo"] for x in APPS]
    if len(set(nomes)) != len(nomes):
        raise SystemExit("[forwarders] dois apps com o mesmo nome de .nsp")
    if a.tmp.exists():
        shutil.rmtree(a.tmp)
    # A saída é limpa uma vez, antes do primeiro app; cada app só acrescenta o seu .nsp.
    if a.saida.exists():
        shutil.rmtree(a.saida)
    a.saida.mkdir(parents=True)
    try:
        src = a.tmp / "src"
        src.mkdir(parents=True)
        clonar(HBLOADER, src / "nx-hbloader")
        clonar(HACTOOL, src / "hactool")
        ferr = {
            "hbloader_src": src / "nx-hbloader",
            "hactool": compilar_ferramenta(src / "hactool", "hactool"),
        }
        log("ferramentas prontas: nx-hbloader (fonte) e hactool compilado")
        for x in escolha:
            gerar(x, APPS[x], ferr, a.keyset, a.tmp / "apps", a.saida, env, token)
        feitos = sorted(p.name for p in a.saida.glob("*.nsp"))
        if feitos != sorted(APPS[x]["arquivo"] for x in escolha):
            raise SystemExit(f"[forwarders] saída diferente do esperado: {feitos}")
        log(f"{len(escolha)} forwarder(s) gerado(s) e conferido(s): {', '.join(feitos)}")
    finally:
        shutil.rmtree(a.tmp, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
