#!/usr/bin/env python3
"""Build do RH Pack (só biblioteca padrão do Python). Roda no GitHub Actions (.github/workflows/build.yml).

    python3 build.py [--versao v0.1] [--prontos PASTA]

--versao   versão do pack (padrão: a do packages.json). Vale para os nomes dos zips, o version.json do
           microSD e as versões do RH Updater.
--prontos  usa os apps já compilados pelos outros jobs do workflow (mesmos caminhos de build/: rhboot/,
           hbmenu.nro, switch/...). Sem ele, compila cada um aqui (precisa do devkitPro).

1. Apaga tudo em rhpack/build (menos o LEIA-ME.txt).
2. Baixa das releases originais no GitHub só os itens ativos do packages.json, nas versões fixas dele.
   Se o arquivo já está no packages.lock.json, o SHA-256 tem de ser o mesmo. Grava o lock de novo.
3. Monta build/pack/: releases, RH Boot (payload.bin, bootloader/update.bin e
   atmosphere/reboot_payload.bin; o hekate oficial fica em bootloader/payloads/hekate_oficial.bin),
   os apps .nro do RH (RH Launcher = hbmenu.nro da raiz, RH Transfer, RH Setup e RH-Emu), o hoc.kip
   (tools/patch_hoc_kip.py), sd-overlay/ por cima, version.json, licenças e o código-fonte do RH Boot.
   Se um app do RH não compilar, o build para: nunca sai um zip incompleto.
4. Gera build/RH-Pack-v<versão>.zip (só o pack) e build/RH-Pack-v<versão>-microSD.zip (o pack com
   rhpack/meus-arquivos por cima). Os dois são conferidos contra a lista "nunca no zip" (chaves,
   firmware, BIOS, jogos, .nsp, sigpatches, sys-patch). Se achar algo, apaga o zip e para.
5. build/release/: os arquivos que o RH Updater lê na release do Rholow/rhos.
6. build/versoes.md: versão usada e a mais nova de cada item.
Depois do build, tools/conferir.py confere o conteúdo dos zips item por item.
"""
import argparse
import fnmatch
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import urllib.error
import urllib.parse
import urllib.request
import zipfile
from datetime import datetime, timezone
from pathlib import Path, PurePosixPath

RAIZ = Path(__file__).resolve().parent
BUILD = RAIZ / "build"
DOWNLOADS = BUILD / "downloads"
PACK = BUILD / "pack"
OVERLAY = RAIZ / "sd-overlay"
MEUS_ARQUIVOS = RAIZ / "meus-arquivos"
LOCK = RAIZ / "packages.lock.json"
PATCH_KIP = RAIZ / "tools" / "patch_hoc_kip.py"
BUILD_RHBOOT = RAIZ / "apps" / "rhboot" / "build_rhboot.py"
RHBOOT_SAIDA = BUILD / "rhboot"
HEKATE_OFICIAL = "bootloader/payloads/hekate_oficial.bin"
# produto do build_rhboot.py -> destinos no microSD
RHBOOT_DESTINOS = {
    # reboot_payload.bin: o do Atmosphère (fusee) seria trocado no 1º boot pelo updater2p=1;
    # já vai o RH Boot para o zip bater com o microSD depois do boot (2.7).
    "payload.bin": ["payload.bin", "bootloader/update.bin", "atmosphere/reboot_payload.bin"],
    "nyx.bin": ["bootloader/sys/nyx.bin"],
    "libsys_lp0.bso": ["bootloader/sys/libsys_lp0.bso"],
    "libsys_minerva.bso": ["bootloader/sys/libsys_minerva.bso"],
}
# Apps .nro do RH: (nome, pasta do código, comando, arquivo que o comando gera, destino no microSD).
# Os scripts apagam o .nro antigo antes de gravar o novo.
REPO = RAIZ.parent
APPS_NRO = [
    ("RH Launcher", "rhpack/apps/rhlauncher", ["rhpack/apps/rhlauncher/compilar.sh"],
     BUILD / "hbmenu.nro", "hbmenu.nro"),
    ("RH Transfer", "rhpack/apps/rhtransfer", ["rhpack/apps/rhtransfer/compilar.sh"],
     BUILD / "switch/rh-transfer/rh-transfer.nro", "switch/rh-transfer/rh-transfer.nro"),
    ("RH Setup", "rhpack/apps/rhsetup", ["rhpack/apps/rhsetup/compilar.sh"],
     BUILD / "switch/rhsetup/rhsetup.nro", "switch/rhsetup/rhsetup.nro"),
    ("RH-Emu", "rhemu", ["rhemu/tools/compilar.sh", "switch"],
     REPO / "rhemu/build-switch/rhemu.nro", "switch/rhemu/rhemu.nro"),
]
# RH Updater (aba do RH Launcher): lista de componentes, versões instaladas e a release do RH.
UPDATER_INI = RAIZ / "sd-overlay" / "switch" / "rh-launcher" / "updater.ini"
FONTE_RH_INI = UPDATER_INI.with_name("fonte-rh.ini")   # de onde o console baixa as partes do RH (C9-1)
VERSOES_NO_SD = "switch/rh-launcher/versoes.ini"
RELEASE = BUILD / "release"               # arquivos para publicar na release do Rholow/rhos
APROVADOS = "rh-aprovados.ini"
RH_COMPONENTES = {"RH Boot", "RH Launcher", "RH Transfer", "RH Setup", "RH-Emu"}
RH_FW_H = RAIZ / "apps" / "rhboot" / "nyx" / "nyx_gui" / "frontend" / "rhboot_fw.h"
PKG1_C = [RAIZ / "apps" / "rhboot" / "bootloader" / "hos" / "pkg1.c",
          RAIZ / "apps" / "rhboot" / "nyx" / "nyx_gui" / "hos" / "pkg1.c"]
VERSAO = RAIZ / "version.json"            # lido pelo RH Boot em sdmc:/rhpack/version.json
VERSAO_NO_SD = "rhpack/version.json"
LEIA_ME_BUILD = "LEIA-ME.txt"
LICENCAS = RAIZ / "licencas"             # textos das licenças (copiados das páginas originais)
LICENCAS_NO_SD = "rhpack/licencas"
FONTE_NO_SD = "rhpack/fonte"
DECISOES = RAIZ / "docs" / "decisoes-v0.1.md"
FORA_DA_FONTE = {"CLAUDE.md"}            # arquivos de instrução do repositório, não são código

UA = "rhpack-build"

# Lista "nunca no zip". Caminhos em minúsculas, relativos à raiz do microSD.
PERMITIDOS = {"atmosphere/hbl.nsp"}  # o hbl do Atmosphère é .nsp mas não é jogo
# Sysmodules (sys-ftpd, MissionControl...) vêm como exefs.nsp; só nesse caminho o .nsp passa.
# Um forwarder (.nsp do RH Launcher, prompt 5b) nunca entra no zip.
PERMITIDOS_PADRAO = ["atmosphere/contents/*/exefs.nsp"]
NUNCA = [
    ("chaves", ["*.keys", "*prod.keys*", "*title.keys*", "*dev.keys*"]),
    ("firmware", ["*firmware*", "*.nca", "*boot0*", "*boot1*", "*prodinfo*.bin", "*.ncz"]),
    ("BIOS", ["*.bios", "*bios*.bin", "*bios*.rom", "*scph*.bin", "*gba_bios*", "*syscard*.pce",
              "switch/rhemu/bios/?*"]),
    ("jogos/ROMs", ["*.nsp", "*.xci", "*.nsz", "*.xcz", "*.iso", "*.cia", "*.3ds", "*.nds",
                    "*.gba", "*.gbc", "*.gb", "*.nes", "*.sfc", "*.smc", "*.n64", "*.z64",
                    "*.v64", "*.gcm", "*.rvz", "*.wbfs", "*.cso", "*.chd", "*.cue", "*.md",
                    "*.gen", "*.sms", "*.gg", "*.pce", "*.ws", "*.wsc", "*.ngp",
                    "switch/rhemu/jogos/*/?*"]),
    ("sigpatches/sys-patch", ["*sigpatch*", "*sys-patch*", "*sys_patch*",
                              "atmosphere/exefs_patches/es_patches/*",
                              "atmosphere/exefs_patches/nifm_ctest/*",
                              "atmosphere/kip_patches/fs_patches/*",
                              "atmosphere/kip_patches/loader_patches/*",
                              "bootloader/patches.ini",
                              "atmosphere/contents/420000000000000b/*"]),
]


class ErroBuild(Exception):
    pass


# ---------------------------------------------------------------- utilidades

def log(msg=""):
    print(msg, flush=True)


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
    if token and url.startswith("https://api.github.com/"):
        req.add_header("Authorization", f"Bearer {token}")
    return urllib.request.urlopen(req, timeout=60)


class SemRedirecionar(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *a, **k):
        return None


def lista(valor):
    return valor if isinstance(valor, list) else [valor]


# ---------------------------------------------------------------- releases

def release_pela_api(repo: str, versao: str):
    url = (f"https://api.github.com/repos/{repo}/releases/latest" if versao == "latest"
           else f"https://api.github.com/repos/{repo}/releases/tags/{urllib.parse.quote(versao, safe='')}")
    try:
        with http(url, "application/vnd.github+json") as r:
            dados = json.load(r)
    except urllib.error.HTTPError as e:
        corpo = e.read().decode("utf-8", "replace")
        if e.code == 404 and "/" not in versao and "not enabled for this session" not in corpo:
            raise ErroBuild(f"{repo}: release '{versao}' não encontrada")
        return None  # API indisponível (limite, proxy etc.)
    except (urllib.error.URLError, TimeoutError):
        return None
    if "tag_name" not in dados:
        return None
    return {
        "tag": dados["tag_name"],
        "assets": [{"nome": a["name"], "url": a["browser_download_url"],
                    "digest": a.get("digest"),
                    "historico": f"enviado por {(a.get('uploader') or {}).get('login', '?')}, criado em "
                                 f"{a.get('created_at')}, atualizado em {a.get('updated_at')}"}
                   for a in dados.get("assets", [])],
        "fonte": "api",
        "sobre": f"publicada por {(dados.get('author') or {}).get('login', '?')} em {dados.get('published_at')}",
        "texto": (dados.get("body") or "").strip(),
    }


def release_sem_api(repo: str, versao: str, item: dict):
    tag = versao
    if versao == "latest":
        abridor = urllib.request.build_opener(SemRedirecionar())
        req = urllib.request.Request(
            f"https://github.com/{repo}/releases/latest/download/rhpack-sonda",
            headers={"User-Agent": UA})
        try:
            abridor.open(req, timeout=60)
            raise ErroBuild(f"{repo}: sem redirecionamento para descobrir a tag")
        except urllib.error.HTTPError as e:
            destino = e.headers.get("Location", "")
            # a tag pode ter "/" (JKSV: "12/02/2025"): tudo entre /download/ e o nome da sonda
            m = re.search(r"/releases/download/(.+)/rhpack-sonda$", destino)
            if e.code not in (301, 302) or not m:
                raise ErroBuild(f"{repo}: não deu para descobrir a última tag ({e.code})")
            tag = m.group(1)
            real = re.match(r"https://github.com/([^/]+/[^/]+)/", destino)
            if real and real.group(1).lower() != repo.lower():
                log(f"  AVISO: {repo} redireciona para {real.group(1)}")
    nomes = item.get("nomes_conhecidos", {}).get(tag)
    if not nomes:
        raise ErroBuild(
            f"{repo}: sem acesso à API do GitHub e a tag {tag} não está em "
            "nomes_conhecidos do packages.json. Rode pelo workflow build (com API) ou adicione os nomes.")
    return {
        "tag": tag,
        "assets": [{"nome": n, "url": f"https://github.com/{repo}/releases/download/{tag}/{n}",
                    "digest": None} for n in nomes],
        "fonte": "download direto (sem API)",
    }


def escolher_assets(item: dict, rel: dict):
    escolhidos = []
    for padrao in lista(item["arquivo"]):
        achados = [a for a in rel["assets"] if fnmatch.fnmatch(a["nome"], padrao)]
        if len(achados) != 1:
            nomes = ", ".join(a["nome"] for a in rel["assets"]) or "(nenhum)"
            raise ErroBuild(f"{item['nome']}: o padrão '{padrao}' achou {len(achados)} arquivos "
                            f"na release {rel['tag']} (há: {nomes})")
        escolhidos.append(achados[0])
    return escolhidos


def baixar(asset: dict, destino: Path):
    destino.parent.mkdir(parents=True, exist_ok=True)
    tmp = destino.with_suffix(destino.suffix + ".parcial")
    with http(asset["url"]) as r, open(tmp, "wb") as f:
        shutil.copyfileobj(r, f)
    tmp.rename(destino)
    soma = sha256(destino)
    if asset.get("digest", "") and asset["digest"].startswith("sha256:"):
        if asset["digest"].split(":", 1)[1] != soma:
            raise ErroBuild(f"{asset['nome']}: SHA-256 não bate com o informado pelo GitHub")
    return soma


# ---------------------------------------------------------------- montagem

def caminho_seguro(nome: str) -> PurePosixPath:
    p = PurePosixPath(nome.replace("\\", "/"))
    if p.is_absolute() or ".." in p.parts or (p.parts and ":" in p.parts[0]):
        raise ErroBuild(f"caminho inseguro dentro do zip: {nome}")
    return p


def pasta_destino(item: dict) -> Path:
    rel = item.get("destino", "/").strip("/")
    return PACK / rel if rel else PACK


def renomear(nome_rel: str, regras: dict) -> str:
    base = PurePosixPath(nome_rel)
    for padrao, novo in regras.items():
        if fnmatch.fnmatch(nome_rel, padrao) or fnmatch.fnmatch(base.name, padrao):
            return str(base.parent / novo) if str(base.parent) != "." else novo
    return nome_rel


def excluido(nome_rel: str, padroes) -> bool:
    return any(fnmatch.fnmatch(nome_rel, p) for p in padroes)


def instalar(item: dict, arquivo: Path):
    destino = pasta_destino(item)
    regras = item.get("renomear", {})
    excluir = item.get("excluir", [])
    instalados = []
    if arquivo.suffix.lower() == ".zip":
        with zipfile.ZipFile(arquivo) as z:
            for info in z.infolist():
                rel = str(caminho_seguro(info.filename))
                if info.is_dir() or rel == ".":
                    continue
                if excluido(rel, excluir):
                    log(f"    (fora do pack) {rel}")
                    continue
                final = destino / renomear(rel, regras)
                final.parent.mkdir(parents=True, exist_ok=True)
                with z.open(info) as src, open(final, "wb") as dst:
                    shutil.copyfileobj(src, dst)
                instalados.append(final)
    else:
        final = destino / renomear(arquivo.name, regras)
        final.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(arquivo, final)
        instalados.append(final)
    return instalados


def gravar_hoc_kip():
    kip = PACK / "atmosphere" / "kips" / "hoc.kip"
    if not kip.exists():
        raise ErroBuild("atmosphere/kips/hoc.kip não veio na release do Horizon OC")
    log("\n== Gravando o hoc.kip (tools/patch_hoc_kip.py)")
    r = subprocess.run([sys.executable, "-I", str(PATCH_KIP), str(kip)])
    if r.returncode != 0:
        raise ErroBuild("tools/patch_hoc_kip.py falhou; o hoc.kip não foi gravado")
    copia = PACK / "rhpack" / "recuperar-oc" / "hoc.kip"
    copia.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(kip, copia)


def instalar_rhboot(prontos=None):
    """Compila o RH Boot (ou usa o já compilado) e põe no pack. Devolve a entrada do lock."""
    if not (PACK / HEKATE_OFICIAL).exists():
        raise ErroBuild(f"{HEKATE_OFICIAL} não veio da release do hekate")
    if prontos:
        log(f"\n== RH Boot (já compilado, {prontos / 'rhboot'})")
        if (prontos / "rhboot").is_dir():
            shutil.copytree(prontos / "rhboot", RHBOOT_SAIDA)
    else:
        log("\n== RH Boot (apps/rhboot/build_rhboot.py)")
        if subprocess.run([sys.executable, "-I", str(BUILD_RHBOOT), str(RHBOOT_SAIDA)]).returncode:
            raise ErroBuild("o RH Boot não compilou; nenhum zip foi gerado")
    faltando = [n for n in RHBOOT_DESTINOS if not (RHBOOT_SAIDA / n).is_file()]
    if faltando:
        raise ErroBuild("faltam arquivos do RH Boot: " + ", ".join(faltando))
    entrada = {"nome": "RH Boot", "fonte": "compilado de rhpack/apps/rhboot",
               "base": (BUILD_RHBOOT.parent / "UPSTREAM.txt").read_text(
                   encoding="utf-8").splitlines()[0], "arquivos": []}
    for origem, destinos in RHBOOT_DESTINOS.items():
        arq = RHBOOT_SAIDA / origem
        for d in destinos:
            final = PACK / d
            final.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(arq, final)
            log(f"  {d}  <- RH Boot")
        entrada["arquivos"].append({"nome": origem, "sha256": sha256(arq),
                                    "bytes": arq.stat().st_size})
    log(f"  reserva: {HEKATE_OFICIAL} (hekate oficial)")
    return entrada


def instalar_apps_nro(prontos=None):
    """Compila os apps .nro do RH (ou usa os já compilados) e põe no pack. Devolve as entradas do lock."""
    entradas = []
    for nome, pasta, comando, arq, destino in APPS_NRO:
        if prontos:
            arq = prontos / destino
            log(f"\n== {nome} (já compilado, {arq})")
        else:
            log(f"\n== {nome} ({' '.join(comando)})")
            if subprocess.run(["bash", str(REPO / comando[0]), *comando[1:]]).returncode:
                raise ErroBuild(f"o {nome} não compilou (precisa do devkitPro); nenhum zip foi gerado")
        if not arq.is_file():
            raise ErroBuild(f"{nome}: {arq} não existe")
        if arq.read_bytes()[0x10:0x14] != b"NRO0":
            raise ErroBuild(f"{nome}: {arq} não é um .nro")
        final = PACK / destino
        aviso = " (substitui o hbmenu oficial do Atmosphère)" if final.exists() else ""
        final.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(arq, final)
        log(f"  {destino}  <- {nome}{aviso}")
        entradas.append({"nome": nome, "fonte": f"compilado de {pasta}",
                         "arquivos": [{"nome": destino, "sha256": sha256(arq), "bytes": arq.stat().st_size}]})
    return entradas


def copiar_overlay(versao):
    log("\n== Copiando sd-overlay/ por cima")
    for origem in sorted(OVERLAY.rglob("*")):
        if origem.is_dir() or origem.name == ".gitkeep":
            continue
        rel = origem.relative_to(OVERLAY)
        destino = PACK / rel
        aviso = " (substitui o da release)" if destino.exists() else ""
        destino.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(origem, destino)
        if rel.as_posix() == "LEIA-ME.txt":  # @VERSAO@ = versão deste build
            texto = origem.read_text(encoding="utf-8").replace("@VERSAO@", f"v{versao}")
            # BOM e CRLF: abre certo em qualquer editor de texto do Windows e do celular.
            destino.write_bytes(b"\xef\xbb\xbf" + texto.replace("\r\n", "\n").replace("\n", "\r\n").encode("utf-8"))
        log(f"  {rel.as_posix()}{aviso}")


def copiar_versao(pack):
    dados = json.loads(VERSAO.read_text(encoding="utf-8"))
    dados["versao"] = str(pack["versao"])
    destino = PACK / VERSAO_NO_SD
    destino.parent.mkdir(parents=True, exist_ok=True)
    destino.write_text(json.dumps(dados, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    log(f"\n== {VERSAO_NO_SD} (versão {dados['versao']})")


# ---------------------------------------------------------------- licenças e código-fonte

def arquivos_da_fonte(pasta: Path):
    """Arquivos do fork como estão no git (rastreados + novos, sem os ignorados pelo
    .gitignore do hekate). Sem git, percorre a pasta pulando build/ e output/."""
    try:
        r = subprocess.run(["git", "ls-files", "-co", "--exclude-standard", "-z", "."],
                           cwd=pasta, capture_output=True, check=True)
        nomes = [n for n in r.stdout.decode("utf-8").split("\0") if n]
    except (OSError, subprocess.CalledProcessError):
        ignorar = {"build", "output", ".vs", ".vscode", "__pycache__"}
        gerados = {"loader/payload_00.h", "loader/payload_01.h", "tools/bin2c/bin2c",
                   "tools/bin2c/bin2c.exe", "tools/lz/lz77", "tools/lz/lz77.exe"}
        nomes = []
        for p in pasta.rglob("*"):
            rel = p.relative_to(pasta)
            if p.is_file() and not (set(rel.parts) & ignorar) and rel.as_posix() not in gerados:
                nomes.append(rel.as_posix())
    return sorted(n for n in nomes if PurePosixPath(n).name not in FORA_DA_FONTE
                  and (pasta / n).is_file())


def gerar_fonte_rhboot(versao: str) -> Path:
    """Zip do código-fonte do RH Boot (GPLv2): o fork inteiro + as decisões (lista de
    mudanças sobre o hekate). Vai para build/ e para rhpack/fonte/ no pack."""
    nome = f"RH-Boot-src-v{versao}"
    pasta = BUILD_RHBOOT.parent
    destino = BUILD / f"{nome}.zip"
    log(f"\n== Código-fonte do RH Boot: build/{destino.name}")
    nomes = arquivos_da_fonte(pasta)
    leia = (
        "RH Boot - código-fonte\n"
        "======================\n\n"
        "Fork do hekate (CTCaer), licença GPLv2 (arquivo LICENSE). Base e commit: UPSTREAM.txt.\n"
        "As mudanças sobre o hekate estão em RH-BOOT-MUDANCAS.txt (uma entrada por mudança)\n"
        "e todos os ganchos nos arquivos do hekate têm o comentário \"RH Boot\".\n\n"
        "Compilar: devkitARM do devkitPro (variável DEVKITARM), make e gcc; depois\n"
        "    python3 build_rhboot.py <pasta_de_saida>\n"
        "Gera payload.bin, nyx.bin, libsys_lp0.bso e libsys_minerva.bso.\n")
    with zipfile.ZipFile(destino, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for n in nomes:
            z.write(pasta / n, f"{nome}/{n}")
        z.write(DECISOES, f"{nome}/RH-BOOT-MUDANCAS.txt")
        z.writestr(f"{nome}/LEIA-ME-FONTE.txt", leia)
    with zipfile.ZipFile(destino) as z:
        dentro = z.namelist()
    # Mesma lista "nunca no zip"; só os .md (README do hekate/LVGL) são aceitos aqui.
    ruins = [(c, n) for c, n in proibidos(dentro) if not n.lower().endswith(".md")]
    if ruins:
        destino.unlink()
        for categoria, n in ruins:
            log(f"  PROIBIDO ({categoria}): {n}")
        raise ErroBuild("o zip do código-fonte tinha arquivo da lista 'nunca no zip'")
    no_sd = PACK / FONTE_NO_SD / destino.name
    no_sd.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(destino, no_sd)
    log(f"  {len(dentro)} arquivos, {destino.stat().st_size / 1e6:.1f} MB -> {FONTE_NO_SD}/{destino.name}")
    return destino


def copiar_licencas(cfg: dict, lock: dict, apps_nro=()):
    """rhpack/licencas/ no microSD: textos das licenças + CREDITOS.txt."""
    destino = PACK / LICENCAS_NO_SD
    destino.mkdir(parents=True, exist_ok=True)
    log(f"\n== {LICENCAS_NO_SD}/ (licenças e créditos)")
    for p in sorted(LICENCAS.glob("*.txt")):
        shutil.copy2(p, destino / p.name)
    tags = {i["nome"]: i.get("tag", "") for i in lock["itens"]}
    linhas = [f"RH Pack v{cfg['pack']['versao']} - créditos e licenças", "=" * 40, "",
              "O RH Pack junta programas de outros autores, baixados das releases originais",
              "no GitHub (endereços abaixo). O código não é mudado, menos o do RH Boot; no",
              "Horizon OC, só os valores da tabela do atmosphere/kips/hoc.kip são gravados",
              "(rhpack/tools/patch_hoc_kip.py). O código-fonte de cada um está na página do",
              "projeto, na tag indicada.", "",
              "RH Boot (bootloader do RH Pack)",
              "  Fork do hekate de CTCaer (https://github.com/CTCaer/hekate), licença GPLv2",
              "  (GPL-2.0.txt). Créditos do hekate/Nyx: aba \"About\" do Nyx (Avançado > Nyx original).",
              f"  Código-fonte com as mudanças: {FONTE_NO_SD}/RH-Boot-src-v{cfg['pack']['versao']}.zip",
              "  Letras acentuadas: acentos desenhados da fonte Inter UI 2.5",
              "  (https://github.com/rsms/inter), SIL OFL 1.1 (OFL-1.1-InterUI.txt).", ""]
    if apps_nro:
        linhas += ["Apps .nro do RH Pack: " + ", ".join(apps_nro),
                   "  Código em rhpack/apps/ do repositório do RH Pack. Feitos com a libnx e as",
                   "  bibliotecas do devkitPro (SDL2, SDL2_ttf, SDL2_image, FreeType, HarfBuzz, libpng,",
                   "  zlib, bzip2, libjpeg-turbo, libwebp, Mesa, libdrm_nouveau; no RH Launcher também",
                   "  libcurl, jansson e minizip): textos em Bibliotecas-apps-nro.txt.",
                   "  O RH Launcher substitui o hbmenu.nro do Atmosphère. A aba RH Updater usa o cliente",
                   "  do ams:su do Daybreak (Atmosphère, GPLv2, GPL-2.0.txt): o RH Launcher segue a GPLv2.",
                   "  RH-Emu: código em rhemu/ do mesmo repositório; bibliotecas em RH-Emu-avisos.txt.", ""]
    faltando = []
    for item in cfg["itens"]:
        if str(item.get("ativo", "sim")).lower() not in ("sim", "true", "1"):
            continue
        lic, arq = item.get("licenca"), item.get("licenca_arquivo", "")
        if not lic:
            faltando.append(item["nome"])
        if arq and not (LICENCAS / arq).is_file():
            raise ErroBuild(f"{item['nome']}: licencas/{arq} não existe")
        linhas.append(item["nome"])
        linhas.append(f"  https://github.com/{item['repositorio']}  (tag {tags.get(item['nome'], '?')})")
        linhas.append(f"  Licença: {lic or '?'}" + (f" ({arq})" if arq else ""))
        linhas.append("")
    if faltando:
        raise ErroBuild("sem \"licenca\" no packages.json: " + ", ".join(faltando))
    (destino / "CREDITOS.txt").write_text("\n".join(linhas), encoding="utf-8")
    log(f"  {len(list(destino.iterdir()))} arquivos")


# ---------------------------------------------------------------- RH Updater

def ler_updater_ini():
    """updater.ini -> (geral, [(nome, chaves)]). Mesmo formato que o RH Launcher lê."""
    geral, itens, atual = {}, [], None
    for linha in UPDATER_INI.read_text(encoding="utf-8-sig").splitlines():
        linha = linha.strip()
        if not linha or linha[0] in "#;":
            continue
        if linha.startswith("[") and linha.endswith("]"):
            nome = linha[1:-1].strip()
            atual = geral if nome == "geral" else {}
            if nome != "geral":
                itens.append((nome, atual))
            continue
        if "=" in linha and atual is not None:
            k, v = linha.split("=", 1)
            atual[k.strip()] = v.strip()
    return geral, itens


def conferir_updater_ini(cfg):
    """Confere o updater.ini contra o packages.json (mesmos repositórios e arquivos) e a lista
    'nunca no zip'. Devolve os itens."""
    log(f"\n== Conferindo {UPDATER_INI.relative_to(RAIZ).as_posix()} (RH Updater)")
    geral, itens = ler_updater_ini()
    por_nome = {i["nome"]: i for i in cfg["itens"]}
    erros = []
    for nome, c in itens:
        do_rh = c.get("pacote", nome) in RH_COMPONENTES
        if (not c.get("repositorio") and not do_rh) or not c.get("arquivo"):
            erros.append(f"[{nome}] sem repositorio= ou arquivo=")
            continue
        nomes = [nome, c.get("repositorio", "")] + c["arquivo"].split(";") + [
            r.split(">")[-1] for r in c.get("renomear", "").split(";") if ">" in r]
        if c.get("extra_rh"):
            nomes += c["extra_rh"].split(">")[-1].split(";")
        for categoria, achado in proibidos([n.strip().lstrip("/") for n in nomes if n.strip()]):
            erros.append(f"[{nome}] aponta para {categoria}: {achado}")
        pacote = c.get("pacote", nome)
        if do_rh:
            if "repositorio" in c or c.get("rh") != "1":
                erros.append(f"[{nome}] componente do RH leva rh=1 e não leva repositorio= (vem do fonte-rh.ini)")
            continue
        if c.get("rh") == "1":
            erros.append(f"[{nome}] rh=1 só nos componentes do RH")
        item = por_nome.get(pacote)
        if not item:
            erros.append(f"[{nome}] pacote={pacote} não existe no packages.json")
            continue
        if item["repositorio"] != c["repositorio"]:
            erros.append(f"[{nome}] repositório {c['repositorio']} != {item['repositorio']} do packages.json")
        if sorted(lista(item["arquivo"])) != sorted(a.strip() for a in c["arquivo"].split(";")):
            erros.append(f"[{nome}] arquivo={c['arquivo']} != {item['arquivo']} do packages.json")
        if c.get("versao") == "aprovada" and item.get("versao", "latest") == "latest":
            erros.append(f"[{nome}] versao=aprovada precisa de versão fixa no packages.json")
    if geral.get("aprovados") != APROVADOS:
        erros.append(f"[geral] aprovados= deve ser {APROVADOS} (o repositório vem do fonte-rh.ini)")
    m = re.findall(r"^repositorio=(.*)$", FONTE_RH_INI.read_text(encoding="utf-8"), re.M)
    if len(m) != 1 or not re.fullmatch(r"[A-Za-z0-9-]+/[A-Za-z0-9_-][A-Za-z0-9._-]*", m[0].strip()):
        erros.append(f"{FONTE_RH_INI.name}: precisa de um repositorio=dono/nome")
    else:
        log(f"  partes do RH Pack em {m[0].strip()} ({FONTE_RH_INI.name})")
    if erros:
        for e in erros:
            log(f"  ERRO {e}")
        raise ErroBuild("updater.ini não bate com o packages.json")
    log(f"  {len(itens)} componentes conferidos")
    return itens


def conferir_pkg1():
    """O RH_FW_PKG1_MAX do RH Boot (último firmware que ele conhece) tem que ser a última
    entrada das duas tabelas de package1 (bootloader e Nyx). Devolve o valor."""
    m = re.search(r'#define\s+RH_FW_PKG1_MAX\s+"(\d{8})"', RH_FW_H.read_text(encoding="utf-8"))
    if not m:
        raise ErroBuild(f"RH_FW_PKG1_MAX não achado em {RH_FW_H.name}")
    for arq in PKG1_C:
        datas = re.findall(r'\{\s*"(\d{8})"', arq.read_text(encoding="utf-8"))
        if not datas or datas[-1] != m.group(1):
            raise ErroBuild(f"RH_FW_PKG1_MAX={m.group(1)} mas a última entrada de "
                            f"{arq.relative_to(RAIZ).as_posix()} é {datas[-1] if datas else '?'}")
    log(f"\n== RH Boot conhece o package1 até {m.group(1)} (RH_FW_PKG1_MAX confere)")
    return m.group(1)


def tag_rh(pack):
    return f"v{pack['versao']}"


def gravar_versoes(itens, lock, pack, rh_incluidos):
    """switch/rh-launcher/versoes.ini: o que este zip instala (o RH Updater compara com o GitHub)."""
    tags = {e["nome"]: e.get("tag") for e in lock["itens"] if e.get("tag")}
    linhas = ["; Versões instaladas pelo RH Pack (o RH Updater atualiza este arquivo).", "[versoes]"]
    for nome, c in itens:
        pacote = c.get("pacote", nome)
        tag = tag_rh(pack) if pacote in rh_incluidos else tags.get(pacote)
        if tag:
            linhas.append(f"{nome}={tag}")
    linhas += ["", "[estado]", "preparado=0", ""]
    destino = PACK / VERSOES_NO_SD
    destino.parent.mkdir(parents=True, exist_ok=True)
    destino.write_text("\n".join(linhas), encoding="utf-8")
    log(f"\n== {VERSOES_NO_SD} ({sum('=' in l for l in linhas) - 1} componentes)")


def gerar_release(itens, lock, pack, pkg1_max):
    """build/release/: os arquivos que a release do Rholow/rhos precisa ter para o RH Updater."""
    RELEASE.mkdir(parents=True, exist_ok=True)
    log(f"\n== {RELEASE.relative_to(RAIZ.parent)} (publicar na release {tag_rh(pack)} do Rholow/rhos)")
    feitos = []
    with zipfile.ZipFile(RELEASE / "RH-Boot.zip", "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for origem, destinos in RHBOOT_DESTINOS.items():
            for d in destinos:
                z.write(RHBOOT_SAIDA / origem, d)
    feitos.append("RH-Boot.zip")
    for destino, nome in (("hbmenu.nro", "RH-Launcher.nro"),
                          ("switch/rh-transfer/rh-transfer.nro", "rh-transfer.nro"),
                          ("switch/rhsetup/rhsetup.nro", "rhsetup.nro"),
                          ("switch/rhemu/rhemu.nro", "rhemu.nro")):
        shutil.copy2(PACK / destino, RELEASE / nome)
        feitos.append(nome)
    shutil.copy2(PACK / "atmosphere" / "kips" / "hoc.kip", RELEASE / "hoc.kip")
    feitos.append("hoc.kip")
    tags = {e["nome"]: e.get("tag") for e in lock["itens"] if e.get("tag")}
    linhas = ["; Versões aprovadas pelo RH Pack (lidas pelo RH Updater da última release do Rholow/rhos).",
              "; O Horizon OC é recompilado para cada Atmosphère: os dois só sobem juntos.", "[aprovados]"]
    for nome, c in itens:
        if c.get("versao") == "aprovada":
            linhas.append(f"{nome}={tags[c.get('pacote', nome)]}")
    linhas += ["", "[rh_boot]", f"pkg1_max={pkg1_max}", ""]
    (RELEASE / APROVADOS).write_text("\n".join(linhas), encoding="utf-8")
    feitos.append(APROVADOS)
    ruins = proibidos(feitos)
    if ruins:
        raise ErroBuild(f"arquivo proibido na release: {ruins}")
    for f in feitos:
        log(f"  {f}  {(RELEASE / f).stat().st_size} bytes")


# ---------------------------------------------------------------- versões

def conferir_lock(antigo: dict, nome: str, tag: str, asset: str, soma: str):
    """O mesmo arquivo da mesma release tem de ter sempre o mesmo SHA-256."""
    for e in antigo.get("itens", []):
        if e["nome"] == nome and e.get("tag") == tag:
            for a in e["arquivos"]:
                if a["nome"] == asset and a["sha256"] != soma:
                    raise ErroBuild(f"{nome}: {asset} da release {tag} mudou (SHA-256 {soma}, "
                                    f"no packages.lock.json {a['sha256']})")


def gravar_versoes_md(cfg: dict, lock: dict):
    """build/versoes.md: versão usada e a release estável mais nova de cada item (só informa)."""
    usadas = {e["nome"]: e.get("tag", "?") for e in lock["itens"]}
    linhas = ["| Item | Repositório | Usada | Mais nova | Situação |", "|---|---|---|---|---|"]
    for item in cfg["itens"]:
        if item["nome"] not in usadas:
            continue
        try:
            rel = release_pela_api(item["repositorio"], "latest")
        except ErroBuild:
            rel = None
        nova, usada = rel["tag"] if rel else "?", usadas[item["nome"]]
        situacao = "?" if not rel else ("em dia" if nova == usada else "há mais nova")
        linhas.append(f"| {item['nome']} | {item['repositorio']} | {usada} | {nova} | {situacao} |")
    (BUILD / "versoes.md").write_text("\n".join(linhas) + "\n", encoding="utf-8")
    log("\n== Versões (usada x mais nova)\n" + "\n".join(linhas))


# ---------------------------------------------------------------- zip

def proibidos(nomes):
    achados = []
    for nome in nomes:
        baixo = nome.lower()
        if baixo in PERMITIDOS or any(fnmatch.fnmatch(baixo, p) for p in PERMITIDOS_PADRAO):
            continue
        for categoria, padroes in NUNCA:
            if any(fnmatch.fnmatch(baixo, p) or fnmatch.fnmatch(PurePosixPath(baixo).name, p)
                   for p in padroes):
                achados.append((categoria, nome))
                break
    return achados


def gerar_zip(nome_zip: str, base: Path, pastas_vazias) -> Path:
    destino = BUILD / nome_zip
    log(f"\n== Gerando {destino.relative_to(REPO)}")
    arquivos = sorted(p for p in base.rglob("*") if p.is_file())
    pastas = sorted({p.relative_to(base).as_posix() + "/" for p in base.rglob("*")
                     if p.is_dir() and not any(p.iterdir())})
    with zipfile.ZipFile(destino, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for pasta in pastas:
            z.writestr(zipfile.ZipInfo(pasta, (2026, 1, 1, 0, 0, 0)), "")
        for p in arquivos:
            z.write(p, p.relative_to(base).as_posix())
    with zipfile.ZipFile(destino) as z:
        nomes = z.namelist()
    ruins = proibidos(nomes)
    if ruins:
        destino.unlink()
        for categoria, nome in ruins:
            log(f"  PROIBIDO ({categoria}): {nome}")
        raise ErroBuild("o zip tinha arquivo da lista 'nunca no zip'; o zip foi apagado")
    for p in pastas_vazias:
        if p.strip("/") + "/" not in nomes:
            raise ErroBuild(f"a pasta vazia {p}/ não entrou no zip")
    log(f"  {len(nomes)} entradas, {destino.stat().st_size / 1e6:.1f} MB; "
        "conferido contra a lista 'nunca no zip': nada encontrado.")
    return destino


def montar_microsd() -> Path:
    """build/microsd: o pack com rhpack/meus-arquivos por cima (sem os .gitkeep)."""
    microsd = BUILD / "microsd"
    log("\n== microSD: pack + rhpack/meus-arquivos")
    shutil.copytree(PACK, microsd)
    n = 0
    for p in sorted(MEUS_ARQUIVOS.rglob("*")) if MEUS_ARQUIVOS.is_dir() else []:
        if p.is_file() and p.name != ".gitkeep":
            rel = p.relative_to(MEUS_ARQUIVOS)
            final = microsd / rel
            log(f"  {rel.as_posix()}" + (" (substitui o do pack)" if final.exists() else ""))
            final.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(p, final)
            n += 1
    log(f"  {n} arquivo(s) de meus-arquivos")
    return microsd


# ---------------------------------------------------------------- etapas

def limpar_build():
    BUILD.mkdir(exist_ok=True)
    for p in BUILD.iterdir():
        if p.name == LEIA_ME_BUILD:
            continue
        shutil.rmtree(p) if p.is_dir() and not p.is_symlink() else p.unlink()
    leia = BUILD / LEIA_ME_BUILD
    if not leia.exists():
        leia.write_text(
            "Pasta gerada pelo rhpack/build.py. Fica fora do git e é apagada a cada build\n"
            "(menos este arquivo). RH-Pack-v*.zip: só o pack. RH-Pack-v*-microSD.zip: o pack\n"
            "com rhpack/meus-arquivos por cima.\n", encoding="utf-8")


def main() -> int:
    ap = argparse.ArgumentParser(description="Build do RH Pack.")
    ap.add_argument("--versao", default="", help="versão do pack (v0.1 ou 0.1); padrão: a do packages.json")
    ap.add_argument("--prontos", type=Path, help="pasta com o RH Boot e os .nro já compilados")
    args = ap.parse_args()
    cfg = json.loads((RAIZ / "packages.json").read_text(encoding="utf-8"))
    pack = cfg["pack"]
    if args.versao:
        pack["versao"] = args.versao.lstrip("v")
    if not re.fullmatch(r"\d+(\.\d+)+", str(pack["versao"])):
        raise ErroBuild(f"versão inválida: {pack['versao']!r} (exemplo: v0.1)")
    prontos = args.prontos.resolve() if args.prontos else None
    if prontos and not prontos.is_dir():
        raise ErroBuild(f"{prontos} não existe")
    limpar_build()
    PACK.mkdir(parents=True)
    log(f"RH Pack v{pack['versao']} - build em {BUILD}")
    componentes = conferir_updater_ini(cfg)
    pkg1_max = conferir_pkg1()

    lock_antigo = json.loads(LOCK.read_text(encoding="utf-8")) if LOCK.is_file() else {}
    lock = {"gerado_em": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
            "pack": pack["versao"], "itens": []}
    erros = []
    for item in cfg["itens"]:
        if str(item.get("ativo", "sim")).lower() not in ("sim", "true", "1"):
            log(f"\n-- {item['nome']}: desativado, pulando")
            continue
        repo, versao = item["repositorio"], item.get("versao", "latest")
        log(f"\n== {item['nome']} ({repo}, {versao})")
        rel = release_pela_api(repo, versao) or release_sem_api(repo, versao, item)
        log(f"  release {rel['tag']} via {rel['fonte']}")
        entrada = {"nome": item["nome"], "repositorio": repo, "tag": rel["tag"],
                   "fonte": rel["fonte"], "arquivos": []}
        baixados, mudou = [], []
        try:
            for asset in escolher_assets(item, rel):
                arq = DOWNLOADS / item["nome"].replace(" ", "_") / asset["nome"]
                soma = baixar(asset, arq)
                log(f"  {asset['nome']}  sha256={soma}  {arq.stat().st_size} bytes")
                try:
                    conferir_lock(lock_antigo, item["nome"], rel["tag"], asset["nome"], soma)
                except ErroBuild as e:  # mostra o que dá para saber da troca e confere o resto do item
                    log(f"  MUDOU: {asset['nome']}: {asset.get('historico', 'sem API')}")
                    log(f"  release {rel['tag']} {rel.get('sobre', '')}\n{rel.get('texto', '')[:800]}")
                    mudou.append(str(e))
                    continue
                entrada["arquivos"].append({"nome": asset["nome"], "url": asset["url"],
                                            "sha256": soma, "bytes": arq.stat().st_size})
                baixados.append(arq)
        except ErroBuild as e:  # confere os outros componentes antes de parar
            log(f"  FALHOU: {e}")
            erros.append(str(e))
            continue
        if mudou:
            erros.extend(mudou)
            continue
        for arq in baixados:
            instalar(item, arq)
        lock["itens"].append(entrada)
    if erros:
        raise ErroBuild("componentes com problema:\n  - " + "\n  - ".join(erros))

    vazias = pack.get("pastas_vazias", [])
    for pasta in vazias:
        (PACK / pasta).mkdir(parents=True, exist_ok=True)
    lock["itens"].append(instalar_rhboot(prontos))
    lock["itens"].extend(instalar_apps_nro(prontos))
    apps_nro = [a[0] for a in APPS_NRO]
    gravar_hoc_kip()
    copiar_overlay(pack["versao"])
    gravar_versoes(componentes, lock, pack, set(apps_nro) | {"RH Boot"})
    copiar_versao(pack)
    copiar_licencas(cfg, lock, apps_nro)
    gerar_fonte_rhboot(pack["versao"])
    LOCK.write_text(json.dumps(lock, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    log(f"\nSHA-256 gravados em {LOCK.name}")

    gerar_zip(f"RH-Pack-v{pack['versao']}.zip", PACK, vazias)
    gerar_zip(f"RH-Pack-v{pack['versao']}-microSD.zip", montar_microsd(), [])
    gerar_release(componentes, lock, pack, pkg1_max)
    gravar_versoes_md(cfg, lock)
    log("\nBuild concluído (payload.bin = RH Boot).")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except ErroBuild as e:
        print(f"\nERRO: {e}", file=sys.stderr)
        sys.exit(1)
