#!/usr/bin/env python3
"""Build do RH Pack (só biblioteca padrão do Python).

    python3 build.py

1. Apaga tudo em rhpack/build (menos o LEIA-ME.txt).
2. Busca as releases pela API do GitHub e baixa só os itens ativos do
   packages.json; grava o SHA-256 de cada arquivo em packages.lock.json.
3. Monta build/pack/ com as releases, compila o RH Boot (apps/rhboot/build_rhboot.py)
   e põe o payload dele como payload.bin, bootloader/update.bin e
   atmosphere/reboot_payload.bin (o hekate oficial fica em
   bootloader/payloads/hekate_oficial.bin), grava o hoc.kip
   (tools/patch_hoc_kip.py), copia sd-overlay/ por cima e põe rhpack/version.json
   no microSD (o RH Boot mostra a versão no rodapé).
   Se o RH Boot não compilar, payload.bin = hekate oficial e o build avisa.
   Compila os apps .nro do RH (apps/*/compilar.sh, precisa do devkitPro): o RH Launcher vira o
   hbmenu.nro da raiz (no lugar do hbmenu oficial que vem no zip do Atmosphère), o RH Transfer vai
   para switch/rh-transfer/ e o RH Setup para switch/rhsetup/. Se um deles não compilar, o build avisa em letras grandes e segue
   (sem o RH Launcher, fica o hbmenu oficial).
4. Gera build/RH-Pack-v<versão>.zip só com o pack e confere o zip contra a
   lista "nunca no zip". Se achar algo, apaga o zip e para.
   Também põe no pack rhpack/licencas/ (textos das licenças + CREDITOS.txt gerado do
   packages.json e das tags do lock) e rhpack/fonte/RH-Boot-src-v<versão>.zip (código-fonte
   do RH Boot, GPLv2), que também fica solto em build/.
   RH Updater: antes de baixar, confere o sd-overlay/switch/rh-launcher/updater.ini contra o
   packages.json e o RH_FW_PKG1_MAX do RH Boot contra as tabelas de package1; grava
   switch/rh-launcher/versoes.ini no pack e, depois do zip, build/release/ (RH-Boot.zip,
   RH-Launcher.nro, rh-transfer.nro, rhsetup.nro, hoc.kip, rh-aprovados.ini) para publicar na release
   v<versão> do Rholow/rhos.
5. Se existir rhpack/meus-arquivos (no PC), gera build/microsd com o pack e,
   por cima, tudo de meus-arquivos como está. meus-arquivos nunca vai para o zip.

Sem acesso à API (por exemplo, numa sessão na nuvem que só libera downloads
diretos), a tag é descoberta pelo redirecionamento de releases/latest e os
nomes dos arquivos vêm de "nomes_conhecidos" no packages.json.
"""
import fnmatch
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import urllib.error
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
AVISO_RHBOOT = BUILD / "AVISO-RH-BOOT-NAO-COMPILOU.txt"
# Apps .nro do RH: (nome, script, arquivo que o script deixa em build/, destino no microSD).
# Os scripts apagam o .nro antigo e gravam o novo no mesmo caminho do microSD, dentro de build/.
APPS_NRO = [
    ("RH Launcher", RAIZ / "apps" / "rhlauncher" / "compilar.sh", "hbmenu.nro", "hbmenu.nro"),
    ("RH Transfer", RAIZ / "apps" / "rhtransfer" / "compilar.sh",
     "switch/rh-transfer/rh-transfer.nro", "switch/rh-transfer/rh-transfer.nro"),
    ("RH Setup", RAIZ / "apps" / "rhsetup" / "compilar.sh",
     "switch/rhsetup/rhsetup.nro", "switch/rhsetup/rhsetup.nro"),
]
AVISO_APPS = BUILD / "AVISO-APPS-NRO-NAO-COMPILARAM.txt"
# RH Updater (aba do RH Launcher): lista de componentes, versões instaladas e a release do RH.
UPDATER_INI = RAIZ / "sd-overlay" / "switch" / "rh-launcher" / "updater.ini"
VERSOES_NO_SD = "switch/rh-launcher/versoes.ini"
RELEASE = BUILD / "release"               # arquivos para publicar na release do Rholow/rhos
APROVADOS = "rh-aprovados.ini"
RH_COMPONENTES = {"RH Boot", "RH Launcher", "RH Transfer", "RH Setup"}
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
    ("BIOS", ["*.bios", "*bios*.bin", "*bios*.rom", "*scph*.bin", "*gba_bios*", "*syscard*.pce"]),
    ("jogos/ROMs", ["*.nsp", "*.xci", "*.nsz", "*.xcz", "*.iso", "*.cia", "*.3ds", "*.nds",
                    "*.gba", "*.gbc", "*.gb", "*.nes", "*.sfc", "*.smc", "*.n64", "*.z64",
                    "*.v64", "*.gcm", "*.rvz", "*.wbfs", "*.cso", "*.chd", "*.cue", "*.md",
                    "*.gen", "*.sms", "*.gg", "*.pce", "*.ws", "*.wsc", "*.ngp"]),
    ("Lockpick_RCM", ["*lockpick*"]),
    ("temas .szs", ["*.szs"]),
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
           else f"https://api.github.com/repos/{repo}/releases/tags/{versao}")
    try:
        with http(url, "application/vnd.github+json") as r:
            dados = json.load(r)
    except urllib.error.HTTPError as e:
        corpo = e.read().decode("utf-8", "replace")
        if e.code == 404 and "not enabled for this session" not in corpo:
            raise ErroBuild(f"{repo}: release '{versao}' não encontrada")
        return None  # API indisponível (limite, proxy etc.)
    except (urllib.error.URLError, TimeoutError):
        return None
    if "tag_name" not in dados:
        return None
    return {
        "tag": dados["tag_name"],
        "assets": [{"nome": a["name"], "url": a["browser_download_url"],
                    "digest": a.get("digest")} for a in dados.get("assets", [])],
        "fonte": "api",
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
            "nomes_conhecidos do packages.json. Rode no PC (com API) ou adicione os nomes.")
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


def letras_grandes(linhas):
    largura = max(len(l) for l in linhas) + 4
    barra = "#" * (largura + 4)
    log("\n" + barra + "\n" + barra)
    for l in linhas:
        log("##  " + l.ljust(largura - 2) + "##")
    log(barra + "\n" + barra + "\n")


def instalar_rhboot():
    """Compila o RH Boot e põe no pack. Devolve (ok, entrada_do_lock)."""
    oficial = PACK / HEKATE_OFICIAL
    if not oficial.exists():
        raise ErroBuild(f"{HEKATE_OFICIAL} não veio da release do hekate")
    log("\n== RH Boot (apps/rhboot/build_rhboot.py)")
    r = subprocess.run([sys.executable, "-I", str(BUILD_RHBOOT), str(RHBOOT_SAIDA)])
    faltando = [n for n in RHBOOT_DESTINOS if not (RHBOOT_SAIDA / n).is_file()]
    if r.returncode == 0 and not faltando:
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
        return True, entrada
    # Plano B: hekate oficial como payload.bin. update.bin, nyx.bin e os .bso
    # continuam os do zip oficial, todos da mesma versão.
    shutil.copy2(oficial, PACK / "payload.bin")
    AVISO_RHBOOT.write_text(
        "O RH Boot NÃO compilou neste build.\n"
        "O payload.bin do zip é o hekate OFICIAL (cópia de " + HEKATE_OFICIAL + ").\n"
        "Veja a saída do build_rhboot.py no console e rode o build de novo.\n",
        encoding="utf-8")
    return False, None


def instalar_apps_nro():
    """Compila os apps .nro do RH e põe no pack. Devolve (nomes_incluidos, entradas_do_lock)."""
    incluidos, entradas, falhas = [], [], []
    for nome, script, saida, destino in APPS_NRO:
        log(f"\n== {nome} ({script.relative_to(RAIZ).as_posix()})")
        arq = BUILD / saida
        try:
            r = subprocess.run(["bash", str(script)])
            ok = r.returncode == 0 and arq.is_file()
        except OSError as e:
            log(f"  {e}")
            ok = False
        if not ok:
            falhas.append(nome)
            continue
        final = PACK / destino
        aviso = " (substitui o hbmenu oficial do Atmosphère)" if final.exists() else ""
        final.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(arq, final)
        log(f"  {destino}  <- {nome}{aviso}")
        incluidos.append(nome)
        entradas.append({"nome": nome, "fonte": f"compilado de rhpack/{script.parent.relative_to(RAIZ).as_posix()}",
                         "arquivos": [{"nome": destino, "sha256": sha256(arq), "bytes": arq.stat().st_size}]})
    if falhas:
        AVISO_APPS.write_text(
            "Não compilaram neste build: " + ", ".join(falhas) + ".\n"
            "Sem o RH Launcher, o hbmenu.nro do zip é o hbmenu OFICIAL do Atmosphère.\n"
            "Sem o RH Transfer ou o RH Setup, eles não estão no zip.\n"
            "Precisa do devkitPro (switch-dev + portlibs SDL2): no PC, instale pelo dkp-pacman;\n"
            "na nuvem, rode tools/preparar-nuvem.sh. Depois rode o build de novo.\n", encoding="utf-8")
    return incluidos, entradas, falhas


def copiar_overlay():
    log("\n== Copiando sd-overlay/ por cima")
    for origem in sorted(OVERLAY.rglob("*")):
        if origem.is_dir() or origem.name == ".gitkeep":
            continue
        rel = origem.relative_to(OVERLAY)
        destino = PACK / rel
        aviso = " (substitui o da release)" if destino.exists() else ""
        destino.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(origem, destino)
        log(f"  {rel.as_posix()}{aviso}")


def copiar_versao(pack):
    dados = json.loads(VERSAO.read_text(encoding="utf-8"))
    if str(dados.get("versao")) != str(pack["versao"]):
        raise ErroBuild(f"version.json diz versão {dados.get('versao')!r} e o packages.json diz "
                        f"{pack['versao']!r}: deixe as duas iguais")
    destino = PACK / VERSAO_NO_SD
    destino.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(VERSAO, destino)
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
                   "  do ams:su do Daybreak (Atmosphère, GPLv2, GPL-2.0.txt): o RH Launcher segue a GPLv2.", ""]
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
        if not c.get("repositorio") or not c.get("arquivo"):
            erros.append(f"[{nome}] sem repositorio= ou arquivo=")
            continue
        nomes = [nome, c["repositorio"]] + c["arquivo"].split(";") + [
            r.split(">")[-1] for r in c.get("renomear", "").split(";") if ">" in r]
        if c.get("extra_rh"):
            nomes.append(c["extra_rh"].split(">")[-1])
        for categoria, achado in proibidos([n.strip().lstrip("/") for n in nomes if n.strip()]):
            erros.append(f"[{nome}] aponta para {categoria}: {achado}")
        pacote = c.get("pacote", nome)
        if pacote in RH_COMPONENTES:
            if c["repositorio"] != "Rholow/rhos" or c.get("rh") != "1":
                erros.append(f"[{nome}] componente do RH deve ser repositorio=Rholow/rhos e rh=1")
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
    if not geral.get("aprovados", "").startswith("Rholow/rhos:"):
        erros.append("[geral] aprovados= deve apontar para Rholow/rhos")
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


def gerar_release(itens, lock, pack, rhboot_ok, apps_nro, pkg1_max):
    """build/release/: os arquivos que a release do Rholow/rhos precisa ter para o RH Updater."""
    RELEASE.mkdir(parents=True, exist_ok=True)
    log(f"\n== {RELEASE.relative_to(RAIZ.parent)} (publicar na release {tag_rh(pack)} do Rholow/rhos)")
    feitos = []
    if rhboot_ok:
        with zipfile.ZipFile(RELEASE / "RH-Boot.zip", "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
            for origem, destinos in RHBOOT_DESTINOS.items():
                for d in destinos:
                    z.write(RHBOOT_SAIDA / origem, d)
        feitos.append("RH-Boot.zip")
    if "RH Launcher" in apps_nro:
        shutil.copy2(BUILD / "hbmenu.nro", RELEASE / "RH-Launcher.nro")
        feitos.append("RH-Launcher.nro")
    if "RH Transfer" in apps_nro:
        shutil.copy2(BUILD / "switch" / "rh-transfer" / "rh-transfer.nro", RELEASE / "rh-transfer.nro")
        feitos.append("rh-transfer.nro")
    if "RH Setup" in apps_nro:
        shutil.copy2(BUILD / "switch" / "rhsetup" / "rhsetup.nro", RELEASE / "rhsetup.nro")
        feitos.append("rhsetup.nro")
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


def gerar_zip(nome_zip: str, pastas_vazias) -> Path:
    destino = BUILD / nome_zip
    log(f"\n== Gerando {destino.relative_to(RAIZ.parent)}")
    arquivos = sorted(p for p in PACK.rglob("*") if p.is_file())
    pastas = sorted({p.relative_to(PACK).as_posix() + "/" for p in PACK.rglob("*")
                     if p.is_dir() and not any(p.iterdir())})
    with zipfile.ZipFile(destino, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for pasta in pastas:
            z.writestr(zipfile.ZipInfo(pasta, (2026, 1, 1, 0, 0, 0)), "")
        for p in arquivos:
            z.write(p, p.relative_to(PACK).as_posix())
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
            "(menos este arquivo). Use o RH-Pack-v*.zip; a pasta microsd só aparece\n"
            "quando existe rhpack/meus-arquivos.\n", encoding="utf-8")


def main() -> int:
    cfg = json.loads((RAIZ / "packages.json").read_text(encoding="utf-8"))
    pack = cfg["pack"]
    limpar_build()
    PACK.mkdir(parents=True)
    log(f"RH Pack v{pack['versao']} - build em {BUILD}")
    componentes = conferir_updater_ini(cfg)
    pkg1_max = conferir_pkg1()

    lock = {"gerado_em": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
            "pack": pack["versao"], "itens": []}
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
        for asset in escolher_assets(item, rel):
            arq = DOWNLOADS / item["nome"].replace(" ", "_") / asset["nome"]
            soma = baixar(asset, arq)
            log(f"  {asset['nome']}  sha256={soma}")
            entrada["arquivos"].append({"nome": asset["nome"], "url": asset["url"],
                                        "sha256": soma, "bytes": arq.stat().st_size})
            instalar(item, arq)
        lock["itens"].append(entrada)

    for pasta in pack.get("pastas_vazias", []):
        (PACK / pasta).mkdir(parents=True, exist_ok=True)
    rhboot_ok, entrada_rhboot = instalar_rhboot()
    if rhboot_ok:
        lock["itens"].append(entrada_rhboot)
    else:
        letras_grandes(["ATENCAO: O RH BOOT NAO COMPILOU!",
                        "O payload.bin deste zip e o HEKATE OFICIAL.",
                        "Veja os erros do build_rhboot.py acima."])
    apps_nro, entradas_nro, apps_falharam = instalar_apps_nro()
    lock["itens"].extend(entradas_nro)
    if apps_falharam:
        letras_grandes(["ATENCAO: NAO COMPILOU: " + ", ".join(apps_falharam).upper(),
                        "Sem o RH Launcher, fica o hbmenu oficial.",
                        "Precisa do devkitPro (veja acima)."])
    gravar_hoc_kip()
    copiar_overlay()
    gravar_versoes(componentes, lock, pack, set(apps_nro) | ({"RH Boot"} if rhboot_ok else set()))
    copiar_versao(pack)
    copiar_licencas(cfg, lock, apps_nro)
    gerar_fonte_rhboot(pack["versao"])
    LOCK.write_text(json.dumps(lock, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    log(f"\nSHA-256 gravados em {LOCK.name}")

    gerar_zip(pack["zip"], pack.get("pastas_vazias", []))
    gerar_release(componentes, lock, pack, rhboot_ok, apps_nro, pkg1_max)

    if MEUS_ARQUIVOS.is_dir():
        microsd = BUILD / "microsd"
        log(f"\n== Gerando {microsd} (pack + meus-arquivos, sem examinar)")
        shutil.copytree(PACK, microsd)
        shutil.copytree(MEUS_ARQUIVOS, microsd, dirs_exist_ok=True)
    else:
        log("\n(sem rhpack/meus-arquivos: etapa do microsd pulada)")
    if apps_falharam:
        letras_grandes(["ATENCAO: NAO COMPILOU: " + ", ".join(apps_falharam).upper(),
                        f"Detalhes em build/{AVISO_APPS.name}"])
    if not rhboot_ok:
        letras_grandes(["ATENCAO: O RH BOOT NAO COMPILOU!",
                        "O zip saiu com o HEKATE OFICIAL como payload.bin.",
                        f"Detalhes em build/{AVISO_RHBOOT.name}"])
        log("Build concluído SEM o RH Boot.")
        return 0
    log("\nBuild concluído (payload.bin = RH Boot).")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except ErroBuild as e:
        print(f"\nERRO: {e}", file=sys.stderr)
        sys.exit(1)
