#!/usr/bin/env python3
"""Build do RH Pack (só biblioteca padrão do Python). Roda no GitHub Actions (.github/workflows/build.yml).

    python3 build.py [--versao v0.3] [--prontos PASTA] [--cache PASTA]

--versao   versão do pack (padrão: a do packages.json). Vale para os nomes dos zips, o version.json do
           microSD e as versões do RH Updater.
--prontos  usa os apps já compilados pelos outros jobs do workflow (mesmos caminhos de build/: rhboot/,
           hbmenu.nro, switch/...). Sem ele, compila cada um aqui (precisa do devkitPro).
--cache    guarda os downloads de terceiros nesta pasta e usa os que já estão lá (tools/terceiros.py).

1. Apaga tudo em rhpack/build (menos o LEIA-ME.txt).
2. Baixa das releases originais no GitHub só os itens ativos do packages.json, pelo endereço e com o
   SHA-256 do terceiros.lock. Se um arquivo mudou, sumiu ou não está na lista, para e diz qual (C9-7).
   Os consoles do RH-Emu (pastas de jogos e texto do LEIA-ME) saem do rhemu/consoles.json (tools/consoles.py).
   Os 5 temas (lista "temas" do packages.json) vêm do Themezer, a fonte original, com o SHA-256 do terceiros.lock,
   e vão para themes/ (D2-1). Nenhum é aplicado: o dono aplica no NXThemes Installer.
3. Monta build/pack/: releases, RH Boot (payload.bin, bootloader/update.bin e
   atmosphere/reboot_payload.bin; o hekate oficial fica em bootloader/payloads/hekate_oficial.bin),
   os apps .nro do RH (RH Launcher = hbmenu.nro da raiz, RH Transfer, RH Setup e RH-Emu), o sysmodule rh-uv-ok
   (atmosphere/contents/4200000000525548, sinal do undervolt do RH Boot, D3-62), o hoc.kip
   (tools/patch_hoc_kip.py), sd-overlay/ por cima, version.json, licenças e o código-fonte do RH Boot. Nenhum .nsp
   para instalar (os forwarders saíram no Prompt U2, D3-64). Por último, switch/MeusApps/: uma cópia de cada .nro com o nome do app
   (lista no meusapps.h do RH Launcher; D3-32).
   Se um app do RH não compilar, o build para: nunca sai um zip incompleto.
4. Gera build/RH-Pack-v<versão>.zip (só o pack) e build/RH-Pack-v<versão>-microSD.zip (o pack com
   rhpack/meus-arquivos por cima). Os dois são conferidos contra a lista "nunca no zip" (chaves,
   firmware, BIOS, jogos, qualquer .nsp fora do atmosphere/hbl.nsp e dos exefs.nsp dos sysmodules, sigpatches,
   sys-patch). Se achar algo, apaga o zip
   e para.
5. build/release/: os arquivos que o RH Updater lê na release do Rholow/rhos.
6. build/versoes.md: versão usada e a mais nova de cada item; build/montado.json: SHA-256 de tudo que entrou.
Depois do build, tools/conferir.py confere o conteúdo dos zips item por item.
"""
import argparse
import fnmatch
import json
import re
import shutil
import subprocess
import sys
import zipfile
from datetime import datetime, timezone
from pathlib import Path, PurePosixPath

RAIZ = Path(__file__).resolve().parent
sys.path.insert(0, str(RAIZ / "tools"))
import consoles  # noqa: E402
import terceiros  # noqa: E402
from terceiros import lista, sha256  # noqa: E402

BUILD = RAIZ / "build"
DOWNLOADS = BUILD / "downloads"
PACK = BUILD / "pack"
OVERLAY = RAIZ / "sd-overlay"
MEUS_ARQUIVOS = RAIZ / "meus-arquivos"
MONTADO = BUILD / "montado.json"          # o que entrou neste build, com SHA-256 (fora do git)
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
# Sysmodule rh-uv-ok (D3-62): o sinal "chegou ao menu" do undervolt do RH Boot. Só na emuNAND (atmosphere/contents).
UV_OK_TID = "4200000000525548"
UV_OK_NO_SD = f"atmosphere/contents/{UV_OK_TID}"
UV_OK_COMPILADO = BUILD / UV_OK_NO_SD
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
# Licença dos decodificadores ATRAC do FFmpeg dentro do rhemu.nro (LGPL 2.1, D-121 do RH-Emu e D3-20): o texto vem do
# rhemu/third_party (uma fonte só) e vai nos dois zips com a linha de onde está o código inteiro e o build.
FFMPEG_LGPL = RAIZ.parent / "rhemu" / "third_party" / "ffmpeg-atrac" / "COPYING.LGPLv2.1"
FFMPEG_LGPL_NO_SD = "FFmpeg-LGPL-2.1.txt"
FFMPEG_CODIGO = "github.com/Rholow/rhos, pasta rhemu/"
FFMPEG_CABECALHO = (
    "FFmpeg (decodificadores ATRAC3 e ATRAC3+) dentro do RH-Emu (switch/rhemu/rhemu.nro)\n"
    "==============================================================================\n"
    "Licença: GNU LGPL 2.1 ou mais nova (texto abaixo, sem mudança).\n"
    "Origem: https://github.com/FFmpeg/FFmpeg (n4.4.5), arquivos sem mudança.\n"
    f"Código inteiro do RH-Emu e o build, para trocar esta parte: {FFMPEG_CODIGO}\n"
    "(rhemu/third_party/ffmpeg-atrac; compila com rhemu/tools/compilar.sh ou pelo workflow RH-Emu).\n"
    "==============================================================================\n\n")
# O RH-Emu inteiro segue a GPL 3.0 (D-374 do RH-Emu e D4-75): o texto é o rhemu/LICENSE.
RHEMU_GPL = RAIZ.parent / "rhemu" / "LICENSE"
RHEMU_INI = RAIZ.parent / "rhemu" / "config" / "rhemu.ini"
RHEMU_INI_NO_OVERLAY = OVERLAY / "switch" / "rhemu" / "rhemu.ini"
RHEMU_GPL_NO_SD = "RH-Emu-GPL-3.0.txt"
# Prompt V (D42-2): a letra do RH-Emu é a Inter 4.1 (SIL OFL 1.1). O texto vem do rhemu/third_party/inter (uma fonte só).
INTER_OFL = RAIZ.parent / "rhemu" / "third_party" / "inter" / "OFL.txt"
INTER_OFL_NO_SD = "Inter-OFL-1.1.txt"
INTER_CABECALHO = (
    "Fonte Inter 4.1 (Regular e SemiBold) dentro do RH-Emu (switch/rhemu/rhemu.nro)\n"
    "==============================================================================\n"
    "Licença: SIL Open Font License 1.1 (texto abaixo, sem mudança).\n"
    "Origem: https://github.com/rsms/inter (release v4.1), arquivos .ttf sem mudança.\n"
    "==============================================================================\n\n")
RHEMU_GPL_CABECALHO = (
    "RH-Emu (switch/rhemu/rhemu.nro)\n"
    "==============================================================================\n"
    "Licença: GNU GPL 3.0 (texto abaixo, sem mudança).\n"
    f"Código inteiro e o build: {FFMPEG_CODIGO}. Sem acesso ao repositório, peça\n"
    "o código a quem passou este pack para você: ele vai junto, de graça.\n"
    "Partes de terceiros e a licença de cada uma: RH-Emu-avisos.txt.\n"
    "==============================================================================\n\n")
FONTE_NO_SD = "rhpack/fonte"
# switch/MeusApps/: uma cópia de cada .nro do pack, com o nome do app (D3-32). Lista única no RH Launcher
# (meusapps.h), que também troca as cópias no console; o build lê a lista de lá.
MEUSAPPS_H = RAIZ / "apps" / "rhlauncher" / "source" / "meusapps.h"
MEUSAPPS_NO_SD = "switch/MeusApps"
DECISOES = RAIZ / "docs" / "decisoes-v0.1.md"
DECISOES_V02 = RAIZ / "docs" / "decisoes-v0.2.md"   # o Desligar (D2-3) é da v0.2
DECISOES_V03 = RAIZ / "docs" / "decisoes-v0.3.md"   # a Correção emuNAND (CE-1 a CE-7) é da v0.3
# Do decisoes-v0.3.md só entra no zip do código-fonte o que mexeu no RH Boot: a seção inteira
# "Correção emuNAND" e estas decisões (D3-10: hekate v6.5.6; D3-23: versão 0.3 no rodapé e nos testes; Correção
# sysNAND: D3-35 auditoria, D3-36 [NAND original], D3-37 trava de escrita na eMMC, D3-38 e D3-39 pasta Nintendo da
# emuNAND, D3-40 cópia dos jogos, D3-42 textos do RH Boot e D3-43 testes).
DECISOES_V03_RHBOOT = ("D3-10", "D3-23", "D3-35", "D3-36", "D3-37", "D3-38", "D3-39", "D3-40", "D3-42", "D3-43",
                       "D3-60", "D3-61", "D3-62", "D3-63")
MUDANCAS_RHBOOT = ("RH-BOOT-MUDANCAS.txt", "RH-BOOT-MUDANCAS-v0.2.txt", "RH-BOOT-MUDANCAS-v0.3.txt")
FORA_DA_FONTE = {"CLAUDE.md"}            # arquivos de instrução do repositório, não são código

# Lista "nunca no zip". Caminhos em minúsculas, relativos à raiz do microSD.
PERMITIDOS = {"atmosphere/hbl.nsp"}  # o hbl do Atmosphère é .nsp mas não é jogo
# Sysmodules (sys-ftpd, MissionControl...) vêm como exefs.nsp; só nesse caminho o .nsp passa.
PERMITIDOS_PADRAO = ["atmosphere/contents/*/exefs.nsp"]
# Nenhum .nsp para instalar (Prompt U2, D3-64): os forwarders saíram. Esses dois caminhos são peças do Atmosphère no
# formato PFS0, que o sistema carrega sozinho e que não se instalam.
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
    # O cliente do Google e as contas do RH-Emu são do dono: nenhum zip traz um, nem vazio; o RH-Emu cria o modelo
    # quando não existe (D3-16).
    # As conquistas sem internet (Prompt 5B): a fila tem o nome da conta; o cache, o que a conta ganhou (D3-21).
    ("nuvem do RH-Emu", ["nuvem.ini", "nuvem.ini.*", "switch/rhemu/nuvem/?*", "switch/rhemu/conquistas/?*",
                         "*/conquistas/?*", "fila.json", "fila-estragada-*.json"]),
    # Prompt V (D42-1): as capas só são baixadas no console do dono; no zip, capas/ vai só com o LEIA-ME.txt.
    ("capas de jogos", ["switch/rhemu/capas/*/*", "*/capas/*.png", "*/capas/*.jpg", "*/capas/*.jpeg"]),
    # Prompt 4 (D42-10): as trapaças e os patches de fã são do dono; no zip, cheats/ e patches/ vão só com o LEIA-ME.txt.
    ("trapaças e patches de fã", ["switch/rhemu/cheats/*/*", "switch/rhemu/patches/*/*", "*/cheats/*.cht"]),
]
# Textos do cliente do Google (D3-16). Em meus-arquivos e nos arquivos de texto dos zips, qualquer um dos dois já
# recusa. Num binário (.nro, .bin) basta o texto: quem confere o formato (o RH-Emu, o relatório do RH Launcher) tem os dois sozinho;
# o que recusa é uma credencial de verdade (números e letras antes do fim do ID, ou a chave inteira depois do começo).
GOOGLE_TEXTOS = (b"apps.googleusercontent.com", b"GOCSPX-")
GOOGLE_CREDENCIAL = re.compile(rb"[0-9]{4,}-[0-9a-z]{12,}\.apps\.googleusercontent\.com|GOCSPX-[0-9A-Za-z_-]{12,}")


def credencial_google(dados: bytes, estrito: bool) -> str:
    """O que achou ("" = nada). estrito: os dois textos; senão, só uma credencial inteira."""
    if estrito or b"\0" not in dados:
        for t in GOOGLE_TEXTOS:
            if t.lower() in dados.lower():
                return t.decode()
        return ""
    m = GOOGLE_CREDENCIAL.search(dados)
    return "credencial do Google" if m else ""


class ErroBuild(Exception):
    pass


# ---------------------------------------------------------------- utilidades

def log(msg=""):
    print(msg, flush=True)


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


def pfs0_nomes(d: bytes) -> list:
    """Nomes dos arquivos de um PFS0 (o formato do exefs.nsp e do .nsp)."""
    if d[:4] != b"PFS0":
        return []
    n, tam_nomes = int.from_bytes(d[4:8], "little"), int.from_bytes(d[8:12], "little")
    tabela = d[16 + 24 * n:16 + 24 * n + tam_nomes]
    nomes = []
    for i in range(n):
        ofs = int.from_bytes(d[16 + 24 * i + 16:16 + 24 * i + 20], "little")
        nomes.append(tabela[ofs:].split(b"\0")[0].decode("ascii", "replace"))
    return nomes


def instalar_uv_ok(prontos=None):
    """Sysmodule rh-uv-ok (D3-62): exefs.nsp (só main e main.npdm) e flags/boot2.flag em atmosphere/contents/."""
    origem = (prontos / UV_OK_NO_SD) if prontos else UV_OK_COMPILADO
    log(f"\n== rh-uv-ok (sysmodule do sinal do undervolt, {UV_OK_NO_SD})")
    if not prontos and subprocess.run(["bash", str(REPO / "rhpack/apps/rhuvok/compilar.sh")]).returncode:
        raise ErroBuild("o rh-uv-ok não compilou (precisa do devkitPro); nenhum zip foi gerado")
    nsp = origem / "exefs.nsp"
    if not nsp.is_file() or not (origem / "flags/boot2.flag").is_file():
        raise ErroBuild(f"rh-uv-ok: faltam {nsp} ou flags/boot2.flag")
    d = nsp.read_bytes()
    if sorted(pfs0_nomes(d)) != ["main", "main.npdm"]:
        raise ErroBuild(f"rh-uv-ok: {nsp} não é um ExeFS só com main e main.npdm")
    i = d.find(b"ACI0")
    if i < 0 or d[i + 0x10:i + 0x18] != bytes.fromhex(UV_OK_TID)[::-1]:
        raise ErroBuild(f"rh-uv-ok: o main.npdm não tem o Program ID {UV_OK_TID}")
    destino = PACK / UV_OK_NO_SD
    (destino / "flags").mkdir(parents=True, exist_ok=True)
    shutil.copy2(nsp, destino / "exefs.nsp")
    (destino / "flags/boot2.flag").write_bytes(b"")
    log(f"  {UV_OK_NO_SD}/exefs.nsp  sha256={sha256(nsp)}  {len(d)} bytes; flags/boot2.flag")
    return {"nome": "rh-uv-ok", "fonte": "compilado de rhpack/apps/rhuvok",
            "arquivos": [{"nome": f"{UV_OK_NO_SD}/exefs.nsp", "sha256": sha256(nsp), "bytes": len(d)}]}


def copiar_overlay(versao, lista_consoles):
    log("\n== Copiando sd-overlay/ por cima")
    # O rhemu.ini tem uma fonte só, a do RH-Emu (D4-76): a cópia do sd-overlay é refeita a cada build e fica fora do git.
    RHEMU_INI_NO_OVERLAY.parent.mkdir(parents=True, exist_ok=True)
    RHEMU_INI_NO_OVERLAY.write_bytes(RHEMU_INI.read_bytes())
    for origem in sorted(OVERLAY.rglob("*")):
        if origem.is_dir() or origem.name == ".gitkeep":
            continue
        rel = origem.relative_to(OVERLAY)
        destino = PACK / rel
        aviso = " (substitui o da release)" if destino.exists() else ""
        destino.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(origem, destino)
        if rel.as_posix() == "LEIA-ME.txt":  # @VERSAO@ = versão deste build; @CONSOLES_...@ = tools/consoles.py
            texto = origem.read_text(encoding="utf-8")
            for marca, valor in (("@VERSAO@", f"v{versao}"), ("@CONSOLES_PRONTOS@", consoles.texto_prontos(lista_consoles)),
                                 ("@CONSOLES_EM_BREVE@", consoles.texto_em_breve(lista_consoles, versao))):
                if marca not in texto:
                    raise ErroBuild(f"o sd-overlay/LEIA-ME.txt não tem {marca}")
                texto = texto.replace(marca, valor)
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


# ---------------------------------------------------------------- switch/MeusApps (D3-32)

def meus_apps_lista():
    """(lista [(original, cópia)], linhas do LEIA-ME) lidas do meusapps.h do RH Launcher."""
    h = MEUSAPPS_H.read_text(encoding="utf-8")
    blocos = {}
    for nome in ("RHL_MEUSAPPS_LISTA", "RHL_MEUSAPPS_TEXTO"):
        m = re.search(rf"#define {nome} \{{(.*?)\n\}}", h, re.S)
        if not m:
            raise ErroBuild(f"{MEUSAPPS_H.name}: sem {nome}")
        blocos[nome] = m.group(1)
    pares = re.findall(r'\{\s*"([^"]+)",\s*"([^"]+)"\s*\}', blocos["RHL_MEUSAPPS_LISTA"])
    texto = re.findall(r'"([^"\\]*)"', blocos["RHL_MEUSAPPS_TEXTO"])
    pares = [(o.lstrip("/"), c) for o, c in pares]
    copias = [c.lower() for _, c in pares]
    if not pares or len(set(copias)) != len(copias) or len({o.lower() for o, _ in pares}) != len(pares):
        raise ErroBuild(f"{MEUSAPPS_H.name}: lista vazia ou com nome repetido")
    return pares, texto


def meus_apps_leia(pares, texto) -> bytes:
    """Mesmo texto que o RH Launcher grava quando falta (CRLF, sem BOM)."""
    linhas = list(texto) + [f"{c}  <-  {o}" for o, c in pares]
    return "".join(l + "\r\n" for l in linhas).encode("utf-8")


def nros_do_pack(base: Path):
    """Todos os .nro em base, menos os de switch/MeusApps/ (caminhos relativos, com /)."""
    pasta = MEUSAPPS_NO_SD.lower() + "/"
    return sorted(p.relative_to(base).as_posix() for p in base.rglob("*")
                  if p.is_file() and p.suffix.lower() == ".nro"
                  and not p.relative_to(base).as_posix().lower().startswith(pasta))


def copiar_meus_apps(base: Path):
    """switch/MeusApps/ com uma cópia (byte a byte) de cada .nro de base e o LEIA-ME.txt. Para se um .nro não estiver
    na lista do meusapps.h ou se um original da lista não estiver no pack."""
    pares, texto = meus_apps_lista()
    log(f"\n== {MEUSAPPS_NO_SD}/ (cópias de todos os .nro, {base.name}/)")
    achados = nros_do_pack(base)
    por_original = {o.lower(): c for o, c in pares}
    sem_copia = [n for n in achados if n.lower() not in por_original]
    if sem_copia:
        raise ErroBuild(f".nro sem nome de cópia no {MEUSAPPS_H.name} (RHL_MEUSAPPS_LISTA): " + ", ".join(sem_copia))
    faltam = [o for o, _ in pares if o.lower() not in {n.lower() for n in achados}]
    if faltam:
        raise ErroBuild(f"o {MEUSAPPS_H.name} lista .nro que o pack não tem: " + ", ".join(faltam))
    destino = base / MEUSAPPS_NO_SD
    destino.mkdir(parents=True, exist_ok=True)
    for o, c in pares:
        shutil.copy2(base / o, destino / c)
        log(f"  {MEUSAPPS_NO_SD}/{c}  <- {o}")
    (destino / "LEIA-ME.txt").write_bytes(meus_apps_leia(pares, texto))
    log(f"  {len(pares)} cópias e o LEIA-ME.txt")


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


def mudancas_rhboot_v03() -> str:
    """RH-BOOT-MUDANCAS-v0.3.txt: a seção "Correção emuNAND" e as decisões de DECISOES_V03_RHBOOT,
    copiadas sem mudança do decisoes-v0.3.md (fonte única)."""
    linhas = DECISOES_V03.read_text(encoding="utf-8").splitlines()
    secoes, atual = {}, None
    for l in linhas:
        if l.startswith("## "):
            atual = l[3:].strip()
        secoes.setdefault(atual, []).append(l)
    emunand = next((v for k, v in secoes.items() if k and k.startswith("Correção emuNAND")), None)
    if not emunand or not any(l.startswith("- **CE-1 ") for l in emunand):
        raise ErroBuild("decisoes-v0.3.md sem a seção 'Correção emuNAND' com a CE-1")
    decisoes = []
    for d in DECISOES_V03_RHBOOT:
        i = next((n for n, l in enumerate(linhas) if l.startswith(f"- **{d} ")), None)
        if i is None:
            raise ErroBuild(f"decisoes-v0.3.md sem a {d}")
        fim = i + 1
        while fim < len(linhas) and linhas[fim].startswith("  "):
            fim += 1
        decisoes += linhas[i:fim]
    cabeca = [
        "# RH Boot — mudanças da v0.3 sobre o hekate",
        "",
        "Trecho do rhpack/docs/decisoes-v0.3.md com o que mexeu no RH Boot na v0.3 (sem mudança no texto).",
        "Código mudado: na Correção emuNAND só nyx/nyx_gui/frontend/gui_rhboot.c (arquivo do RH Boot). Na Correção",
        "sysNAND (D3-35 em diante) também arquivos do hekate: bdk/storage/sdmmc.c, sdmmc.h e emmc.c (trava de",
        "escrita na eMMC), bootloader/main.c, bootloader/hos/secmon_exo.c e hos.c (pasta Nintendo da emuNAND) e",
        "nyx/nyx_gui/nyx.c; e arquivos nossos novos: bootloader/hos/rh_nintendo.h, nyx/nyx_gui/frontend/rhboot_nand.h",
        "e testes/pasta.c, além do gui_rhboot.c e dos testes (testes/menu-pc.sh e testes/simulador.c). Todos os",
        "ganchos têm o comentário \"RH Boot\" e a lista completa está no UPSTREAM.txt. No Prompt U2 (D3-60 a",
        "D3-63, undervolt direto e a proteção dos boots) só o gui_rhboot.c, o rhboot_uv.c e o rhboot_uv.h, arquivos",
        "do RH Boot, e os testes; o sinal vem do sysmodule rh-uv-ok (rhpack/apps/rhuvok, fora do fork do hekate).",
        "As mudanças da v0.1 estão em RH-BOOT-MUDANCAS.txt e as da v0.2 em RH-BOOT-MUDANCAS-v0.2.txt.",
        "",
    ]
    return "\n".join(cabeca + emunand + ["", "## Outras decisões da v0.3 sobre o RH Boot", ""] + decisoes) + "\n"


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
        "As mudanças sobre o hekate estão em três arquivos, um por versão (uma entrada por mudança):\n"
        "    RH-BOOT-MUDANCAS.txt       (v0.1)\n"
        "    RH-BOOT-MUDANCAS-v0.2.txt  (v0.2: o Desligar)\n"
        "    RH-BOOT-MUDANCAS-v0.3.txt  (v0.3: a Correção emuNAND e a Correção sysNAND)\n"
        "e todos os ganchos nos arquivos do hekate têm o comentário \"RH Boot\".\n"
        "Na v0.4, na v0.4.1, na v0.4.2, na v0.4.3 e na v0.4.4 o RH Boot não mudou: o código é o mesmo da v0.3.\n\n"
        "Compilar: devkitARM do devkitPro (variável DEVKITARM), make e gcc; depois\n"
        "    python3 build_rhboot.py <pasta_de_saida>\n"
        "Gera payload.bin, nyx.bin, libsys_lp0.bso e libsys_minerva.bso.\n")
    with zipfile.ZipFile(destino, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for n in nomes:
            z.write(pasta / n, f"{nome}/{n}")
        z.write(DECISOES, f"{nome}/{MUDANCAS_RHBOOT[0]}")
        z.write(DECISOES_V02, f"{nome}/{MUDANCAS_RHBOOT[1]}")
        z.writestr(f"{nome}/{MUDANCAS_RHBOOT[2]}", mudancas_rhboot_v03())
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


def instalar_temas(cfg: dict):
    """Os temas do Themezer em themes/ (D2-1). Devolve as entradas do montado.json."""
    pares = terceiros.conferir_temas(cfg, terceiros.carregar())
    log(f"\n== Temas (themes/, {len(pares)} do Themezer)")
    itens, erros = [], []
    for tema, fixo in pares:
        destino = PACK / tema["arquivo"]
        destino.parent.mkdir(parents=True, exist_ok=True)
        try:
            terceiros.obter_tema(tema, fixo, destino)
        except terceiros.ErroTerceiros as e:   # confere os outros antes de parar
            log(f"  PROBLEMA: {e}")
            erros.append(str(e))
            continue
        log(f"  {tema['arquivo']}  sha256={fixo['sha256']}  {fixo['bytes']} bytes  ({tema['nome']}, {tema['codigo']})")
        itens.append({"nome": f"Tema {tema['nome']}", "fonte": fixo["url"],
                      "arquivos": [{"nome": tema["arquivo"], "sha256": fixo["sha256"], "bytes": fixo["bytes"]}]})
    if erros:
        raise ErroBuild("temas com problema:\n  - " + "\n  - ".join(erros))
    return itens


def copiar_licencas(cfg: dict, lock: dict, apps_nro=()):
    """rhpack/licencas/ no microSD: textos das licenças + CREDITOS.txt."""
    destino = PACK / LICENCAS_NO_SD
    destino.mkdir(parents=True, exist_ok=True)
    log(f"\n== {LICENCAS_NO_SD}/ (licenças e créditos)")
    for p in sorted(LICENCAS.glob("*.txt")):
        shutil.copy2(p, destino / p.name)
    if not FFMPEG_LGPL.is_file():
        raise ErroBuild(f"{FFMPEG_LGPL}: não existe (licença do FFmpeg do RH-Emu)")
    (destino / FFMPEG_LGPL_NO_SD).write_text(FFMPEG_CABECALHO + FFMPEG_LGPL.read_text(encoding="utf-8"), encoding="utf-8")
    if not RHEMU_GPL.is_file():
        raise ErroBuild(f"{RHEMU_GPL}: não existe (licença do RH-Emu)")
    (destino / RHEMU_GPL_NO_SD).write_text(RHEMU_GPL_CABECALHO + RHEMU_GPL.read_text(encoding="utf-8"), encoding="utf-8")
    if not INTER_OFL.is_file():
        raise ErroBuild(f"{INTER_OFL}: não existe (licença da fonte do RH-Emu)")
    (destino / INTER_OFL_NO_SD).write_text(INTER_CABECALHO + INTER_OFL.read_text(encoding="utf-8"), encoding="utf-8")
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
                   f"  RH-Emu: licença GPL 3.0 ({RHEMU_GPL_NO_SD}); código em rhemu/ do mesmo",
                   "  repositório; bibliotecas em RH-Emu-avisos.txt.",
                   "  A letra do RH-Emu é a Inter 4.1 (https://github.com/rsms/inter), SIL OFL 1.1",
                   f"  ({INTER_OFL_NO_SD}), desenhada pelo stb_truetype (https://github.com/nothings/stb,",
                   "  domínio público ou MIT), que com o stb_image também lê as capas.",
                   "  Os decodificadores ATRAC3 e ATRAC3+ do PSP no RH-Emu são do FFmpeg, licença LGPL 2.1",
                   f"  ({FFMPEG_LGPL_NO_SD}); código inteiro e build em {FFMPEG_CODIGO}", ""]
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
    if cfg.get("temas"):
        linhas += ["Temas em themes/ (pacote \"TOTK Pattern by Nui\", do Themezer)",
                   "  Feitos por Nui e baixados sem mudança do Themezer (https://themezer.net), onde o",
                   "  autor publicou para download. Sem arquivo de licença publicado. O pack não aplica",
                   "  nenhum sozinho: o RH Setup oferece instalar os 5 de uma vez pelo NXThemes Installer."]
        for t in cfg["temas"]:
            linhas.append(f"  {t['arquivo']}: {t['nome']} (https://themezer.net/switch/themes/{t['codigo']})")
        linhas.append("")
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
        if c.get("versao") == "aprovada" and not item.get("versao"):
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

def gravar_versoes_md(cfg: dict, lock: dict):
    """build/versoes.md: versão usada e a release estável mais nova de cada item (só informa)."""
    usadas = {e["nome"]: e.get("tag", "?") for e in lock["itens"]}
    linhas = ["| Item | Repositório | Usada | Mais nova | Situação |", "|---|---|---|---|---|"]
    for item in cfg["itens"]:
        if item["nome"] not in usadas:
            continue
        rel = terceiros.release(item["repositorio"], "latest")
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
    with zipfile.ZipFile(destino) as z:
        for n in nomes:
            if not n.endswith("/"):
                achou = credencial_google(z.read(n), False)
                if achou:
                    ruins.append(("cliente do Google", f"{n} ({achou})"))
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


def meus_arquivos_recusa(rel: str, dados: bytes) -> str:
    """Por que um arquivo de meus-arquivos não entra ("" = entra). O nuvem.ini e o cliente do Google nunca (D3-16):
    a nuvem entra pelo QR do RH-Emu (D43-6)."""
    baixo = rel.lower()
    nome = PurePosixPath(baixo).name
    if nome == "nuvem.ini" or nome.startswith("nuvem.ini.") or baixo.startswith(("switch/rhemu/nuvem/",
                                                                                   "switch/rhemu/conquistas/")):
        return "o nuvem.ini e as contas do RH-Emu nunca entram no zip (a nuvem entra pelo QR do RH-Emu)"
    if baixo.startswith("switch/rhemu/capas/") and nome != "leia-me.txt":   # Prompt V (D42-1)
        return "capas de jogos nunca entram no zip (o RH-Emu baixa no console, ou ponha a imagem direto no cartão)"
    if baixo.startswith(("switch/rhemu/cheats/", "switch/rhemu/patches/")) and nome != "leia-me.txt":   # Prompt 4 (D42-10)
        return "trapaças e patches de fã nunca entram no zip (ponha direto no cartão, ou pelo RH Transfer)"
    achou = credencial_google(dados, True)
    if achou:
        return f"tem \"{achou}\": o cliente do Google nunca entra no zip (o RH-Emu já traz o seu embutido; a conta entra pelo QR)"
    return ""


def montar_microsd() -> Path:
    """build/microsd: o pack com rhpack/meus-arquivos por cima (sem os .gitkeep)."""
    microsd = BUILD / "microsd"
    log("\n== microSD: pack + rhpack/meus-arquivos")
    shutil.copytree(PACK, microsd)
    n = 0
    for p in sorted(MEUS_ARQUIVOS.rglob("*")) if MEUS_ARQUIVOS.is_dir() else []:
        if p.is_file() and p.name != ".gitkeep":
            rel = p.relative_to(MEUS_ARQUIVOS)
            # Um .nsp em meus-arquivos é sempre recusado (D3-64), mesmo no caminho de um sysmodule.
            if p.suffix.lower() in {".nsp", ".nsz", ".xci", ".xcz", ".nca", ".ncz"}:
                raise ErroBuild(f"meus-arquivos/{rel.as_posix()}: .nsp e jogos nunca entram no zip")
            recusa = meus_arquivos_recusa(rel.as_posix(), p.read_bytes())
            if recusa:
                raise ErroBuild(f"meus-arquivos/{rel.as_posix()}: {recusa}")
            final = microsd / rel
            log(f"  {rel.as_posix()}" + (" (substitui o do pack)" if final.exists() else ""))
            final.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(p, final)
            n += 1
    log(f"  {n} arquivo(s) de meus-arquivos")
    copiar_meus_apps(microsd)   # um .nro mudado por meus-arquivos troca a cópia também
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
    ap.add_argument("--versao", default="", help="versão do pack (v0.3 ou 0.3); padrão: a do packages.json")
    ap.add_argument("--prontos", type=Path, help="pasta com o RH Boot e os .nro já compilados")
    ap.add_argument("--cache", type=Path, help="pasta com os downloads de terceiros de outros builds")
    args = ap.parse_args()
    cfg = json.loads((RAIZ / "packages.json").read_text(encoding="utf-8"))
    pack = cfg["pack"]
    if args.versao:
        pack["versao"] = args.versao.lstrip("v")
    if not re.fullmatch(r"\d+(\.\d+)+", str(pack["versao"])):
        raise ErroBuild(f"versão inválida: {pack['versao']!r} (exemplo: v0.3)")
    prontos = args.prontos.resolve() if args.prontos else None
    if prontos and not prontos.is_dir():
        raise ErroBuild(f"{prontos} não existe")
    limpar_build()
    PACK.mkdir(parents=True)
    log(f"RH Pack v{pack['versao']} - build em {BUILD}")
    componentes = conferir_updater_ini(cfg)
    pkg1_max = conferir_pkg1()

    lock = {"gerado_em": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
            "pack": pack["versao"], "itens": []}
    erros = []
    fixos = terceiros.conferir_lista(cfg, terceiros.carregar())
    for item in cfg["itens"]:
        if item not in terceiros.ativos(cfg):
            log(f"\n-- {item['nome']}: desativado, pulando")
            continue
        fixo = fixos[item["nome"]]
        log(f"\n== {item['nome']} ({fixo['repositorio']}, {fixo['tag']})")
        try:
            prontos_3 = terceiros.obter(fixo, DOWNLOADS / item["nome"].replace(" ", "_"), args.cache)
        except terceiros.ErroTerceiros as e:   # confere os outros antes de parar
            log(f"  PROBLEMA: {e}")
            erros.append(str(e))
            continue
        for arq, caminho, de_onde in prontos_3:
            log(f"  {arq['nome']}  sha256={arq['sha256']}  {arq['bytes']} bytes ({de_onde})")
            instalar(item, caminho)
        lock["itens"].append(fixo)
    if erros:
        raise ErroBuild("arquivos de terceiros com problema:\n  - " + "\n  - ".join(erros))

    lista_consoles, de_onde = consoles.carregar()
    log(f"\n== Consoles do RH-Emu ({de_onde.relative_to(REPO)})")
    for d in consoles.diferencas(lista_consoles):
        log(f"  AVISO: a lista não bate com o rhemu/src/core/sistemas.cpp: {d}")
    vazias = pack.get("pastas_vazias", []) + consoles.pastas(lista_consoles)
    for pasta in vazias:
        (PACK / pasta).mkdir(parents=True, exist_ok=True)
    lock["itens"].extend(instalar_temas(cfg))
    lock["itens"].append(instalar_rhboot(prontos))
    lock["itens"].extend(instalar_apps_nro(prontos))
    lock["itens"].append(instalar_uv_ok(prontos))
    apps_nro = [a[0] for a in APPS_NRO]
    gravar_hoc_kip()
    copiar_overlay(pack["versao"], lista_consoles)
    gravar_versoes(componentes, lock, pack, set(apps_nro) | {"RH Boot"})
    copiar_versao(pack)
    copiar_licencas(cfg, lock, apps_nro)
    gerar_fonte_rhboot(pack["versao"])
    copiar_meus_apps(PACK)
    MONTADO.write_text(json.dumps(lock, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    log(f"\nSHA-256 de tudo que entrou em build/{MONTADO.name}")

    gerar_zip(f"RH-Pack-v{pack['versao']}.zip", PACK, vazias)
    gerar_zip(f"RH-Pack-v{pack['versao']}-microSD.zip", montar_microsd(), [])
    gerar_release(componentes, lock, pack, pkg1_max)
    gravar_versoes_md(cfg, lock)
    log("\nBuild concluído (payload.bin = RH Boot).")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ErroBuild, terceiros.ErroTerceiros, consoles.ErroConsoles) as e:
        print(f"\nERRO: {e}", file=sys.stderr)
        sys.exit(1)
