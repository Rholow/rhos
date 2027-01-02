#!/usr/bin/env python3
"""Conferência do RH Pack: abre os zips prontos e confere item por item. Roda no workflow build.

    python3 -I rhpack/tools/conferir.py [--build rhpack/build] [--resumo arquivo.md] [--sem-rede] [--logs-run ID]
    python3 -I rhpack/tools/conferir.py --so-logs ID     (só os logs de um run)

Só lê. Sai com 1 se algum item falhar. Precisa do histórico completo do git (fetch-depth: 0) para o
item das chaves; e da API do GitHub (GITHUB_TOKEN) para ler o ams_ver.txt do Horizon OC e, com --logs-run, os
logs dos jobs já terminados daquele run (procura chave escrita). O pack não leva .nsp para instalar (D3-64).
"""
import argparse
import base64
import configparser
import fnmatch
import hashlib
import io
import json
import os
import re
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
import zipfile
from pathlib import Path

RHPACK = Path(__file__).resolve().parent.parent
REPO = RHPACK.parent
sys.path[:0] = [str(RHPACK), str(RHPACK / "tools")]
import consoles  # noqa: E402
import build as montador  # noqa: E402  (listas "nunca no zip" e destinos)
import patch_hoc_kip as kip  # noqa: E402

# Logs do Actions já lidos (--logs-run): {nome do job: texto}.
LOGS = {}
# Chave escrita num log: nome de chave da prod.keys seguido do valor, linha de title.keys (rights ID = chave) ou a
# prod.keys em base64 ("header_key" no começo). O GitHub já troca o segredo por ***; isto é a segunda trava.
CHAVE_NO_LOG = [
    re.compile(r"(?i)\b(header_ke[ky]\w*|key_area_key\w*|master_ke[ky]\w*|titlekek\w*|package[12]_key\w*|bis_ke[ky]\w*|"
               r"eticket_rsa_kek\w*|mariko_\w+|tsec_\w+|sd_card_\w+|save_mac_\w+|aes_ke[ky]\w*|keyblob\w*|"
               r"ssl_rsa_kek\w*|retail_specific_aes_key_source|per_console_key_source)\s*[=:]\s*[0-9a-f]{32}"),
    re.compile(r"^\s*[0-9a-fA-F]{32}\s*[=,]\s*[0-9a-fA-F]{32}\s*$"),
    re.compile(r"aGVhZGVyX2tleS|aGVhZGVyX2tleSA9"),
]
# Os únicos .nsp que ficam nos zips: peças do Atmosphère em PFS0 (ExeFS), que o sistema carrega e não se instalam (D3-64).
NSP_DO_SISTEMA = re.compile(r"atmosphere/hbl\.nsp|atmosphere/contents/[0-9a-f]{16}/exefs\.nsp")

# Commit do Horizon OC que gerou a release 2.6.2 (docs/horizon-oc.md).
HOC_COMMIT = "2381f85"
RESULTADOS = []


class Falha(Exception):
    pass


def exigir(cond, msg):
    if not cond:
        raise Falha(msg)


def item(titulo, funcao, *a):
    try:
        detalhe = funcao(*a) or ""
        ok = True
    except (Falha, KeyError, OSError, ValueError, StopIteration, zipfile.BadZipFile, configparser.Error, consoles.ErroConsoles, subprocess.CalledProcessError) as e:
        detalhe, ok = f"{e}", False
    RESULTADOS.append((ok, titulo, detalhe))
    print(f"{'ok   ' if ok else 'FALHA'} {titulo}" + (f" — {detalhe}" if detalhe else ""), flush=True)


class Pack:
    def __init__(self, caminho):
        self.z = zipfile.ZipFile(caminho)
        self.nomes = self.z.namelist()
        self.conj = set(self.nomes)

    def ler(self, nome):
        exigir(nome in self.conj, f"falta {nome}")
        return self.z.read(nome)

    def texto(self, nome):
        return self.ler(nome).decode("utf-8-sig")

    def existe(self, *nomes):
        faltam = [n for n in nomes if n not in self.conj]
        exigir(not faltam, "falta " + ", ".join(faltam))

    def ini(self, nome):
        c = configparser.RawConfigParser(strict=False, comment_prefixes=(";", "#", "{"))  # {...} = título no hekate
        c.optionxform = str
        c.read_string(self.texto(nome))
        return c

    def nro(self, nome):
        d = self.ler(nome)
        exigir(d[0x10:0x14] == b"NRO0", f"{nome} não é um .nro")
        return d


def git(*args):
    return subprocess.run(["git", "-C", str(REPO), *args], capture_output=True, text=True, check=True).stdout


# ---------------------------------------------------------------- itens

def rhboot(p):
    payload = p.ler("payload.bin")
    exigir(payload[0x118:0x11C] == b"RHBT", "payload.bin sem a marca RHBT do RH Boot")
    for n in ("bootloader/update.bin", "atmosphere/reboot_payload.bin"):
        exigir(p.ler(n) == payload, f"{n} é diferente do payload.bin")
    oficial = p.ler("bootloader/payloads/hekate_oficial.bin")
    exigir(oficial[0x118:0x11C] != b"RHBT" and oficial != payload, "hekate_oficial.bin não é o hekate oficial")
    lock = json.loads((RHPACK / "terceiros.lock").read_text(encoding="utf-8"))
    hek = next(i for i in lock["itens"] if i["nome"] == "Hekate")
    pasta = RHPACK / "build/downloads/Hekate" / hek["arquivos"][0]["nome"]
    if pasta.is_file():
        with zipfile.ZipFile(pasta) as z:
            orig = [n for n in z.namelist() if fnmatch.fnmatch(n, "hekate_ctcaer_*.bin")]
            exigir(len(orig) == 1 and z.read(orig[0]) == oficial, "hekate_oficial.bin não bate com a release")
    p.existe("bootloader/sys/nyx.bin", "bootloader/sys/libsys_lp0.bso", "bootloader/sys/libsys_minerva.bso",
             "bootloader/sys/res.pak")
    # O RH Boot deste build: o compilado neste build, com o "Desligar" no menu (o menu fica no nyx.bin, D2-3).
    montado = json.loads((RHPACK / "build/montado.json").read_text(encoding="utf-8"))
    rh = {a["nome"]: a["sha256"] for a in next(i for i in montado["itens"] if i["nome"] == "RH Boot")["arquivos"]}
    nyx = p.ler("bootloader/sys/nyx.bin")
    for nome, dado in (("payload.bin", payload), ("nyx.bin", nyx)):
        exigir(hashlib.sha256(dado).hexdigest() == rh.get(nome), f"{nome} não é o RH Boot compilado neste build")
    for txt in ("Desligar", "NAND original", "Avançado"):
        exigir(txt.encode() in nyx, f"o nyx.bin do RH Boot não tem a opção '{txt}'")
    # Correção emuNAND (CE-3 a CE-5, v0.3): o log no microSD, a etapa na tela de falha e "Apagar cópias incompletas".
    for txt in ("rhpack/logs/rhboot-emunand.txt", "Parou na etapa", "Apagar cópias incompletas"):
        exigir(txt.encode() in nyx, f"o nyx.bin do RH Boot não tem a Correção emuNAND ('{txt}')")
    fonte = fonte_rhboot(p)
    return (f"payload.bin = RH Boot deste build (marca RHBT, {len(payload)} bytes), menu com Desligar e a Correção emuNAND; "
            f"hekate oficial {hek['tag']} igual ao da release; {fonte}")


def fonte_rhboot(p):
    """O zip do código-fonte do RH Boot (rhpack/fonte/) com as mudanças das três versões e o LEIA-ME-FONTE citando as três."""
    versao = json.loads(p.texto("rhpack/version.json"))["versao"]
    nome = f"RH-Boot-src-v{versao}"
    with zipfile.ZipFile(io.BytesIO(p.ler(f"{montador.FONTE_NO_SD}/{nome}.zip"))) as z:
        dentro = set(z.namelist())
        faltam = [m for m in montador.MUDANCAS_RHBOOT if f"{nome}/{m}" not in dentro]
        exigir(not faltam, f"{nome}.zip sem " + ", ".join(faltam))
        leia = z.read(f"{nome}/LEIA-ME-FONTE.txt").decode("utf-8")
        exigir(all(m in leia for m in montador.MUDANCAS_RHBOOT), "LEIA-ME-FONTE.txt não cita os três arquivos de mudanças")
        v03 = z.read(f"{nome}/{montador.MUDANCAS_RHBOOT[2]}").decode("utf-8")
        ce = [f"CE-{i}" for i in range(1, 8) if f"**CE-{i} " not in v03]
        ce += [d for d in montador.DECISOES_V03_RHBOOT if f"**{d} " not in v03]   # D3-35 em diante: Correção sysNAND
        exigir(not ce, f"{montador.MUDANCAS_RHBOOT[2]} sem " + ", ".join(ce))
        exigir(f"{nome}/UPSTREAM.txt" in dentro and f"{nome}/LICENSE" in dentro, f"{nome}.zip sem UPSTREAM.txt ou LICENSE")
    return (f"{nome}.zip com os 3 arquivos de mudanças (v0.1, v0.2 e v0.3 com CE-1 a CE-7 e "
            + ", ".join(montador.DECISOES_V03_RHBOOT) + ")")


def apps_rh(p):
    d = p.nro("hbmenu.nro")
    exigir("RH Launcher".encode() in d and b"RH Updater" in d, "hbmenu.nro não é o RH Launcher com o RH Updater")
    p.nro("switch/rh-transfer/rh-transfer.nro")
    s = p.nro("switch/rhsetup/rhsetup.nro")
    # Prompt U (D43-6): um login só, o do QR do RH-Emu. O RH Setup abre o RH-Emu com --nuvem e volta com --voltou-da-nuvem;
    # a página antiga (nuvem.html, o servidor que gravava o nuvem.ini, os campos do ID e da chave) não existe mais.
    exigir(b"--nuvem --voltar" in s and b"--voltou-da-nuvem" in s and b"nuvem/conta.txt" in s,
           "rhsetup.nro sem o passo da nuvem pelo RH-Emu (--nuvem, --voltou-da-nuvem, conta.txt; D43-1)")
    velho = [t.decode() for t in (b"/api/nuvem", b"nuvem.ini", b"ID do cliente", *montador.GOOGLE_TEXTOS) if t in s]
    exigir(not velho, "rhsetup.nro ainda com a página antiga da nuvem: " + ", ".join(velho) + " (D43-6)")
    exigir(b"--nuvem --voltar rhlauncher" in d, "o RH Launcher não abre o RH-Emu com --nuvem (Ajustes, D43-5)")
    # Prompt R (D44-5): a conta do RetroAchievements também é uma só, a do RH-Emu (--conquistas).
    exigir(b"--conquistas --voltar rhsetup" in s and b"--voltou-das-conquistas" in s and b"conquistas/conta.txt" in s,
           "rhsetup.nro sem o passo das conquistas pelo RH-Emu (--conquistas, --voltou-das-conquistas, conta.txt; D44-1)")
    exigir(b"--conquistas --voltar rhlauncher" in d, "o RH Launcher não abre o RH-Emu com --conquistas (Ajustes, D44-2)")
    e = p.nro("switch/rhemu/rhemu.nro")
    exigir(b"--voltou-da-nuvem" in e, "rhemu.nro sem a volta do --nuvem (D-606)")
    exigir(b"--voltou-das-conquistas" in e, "rhemu.nro sem a volta do --conquistas (D-653)")
    html = [n for n in p.nomes if n.lower().endswith("nuvem.html")]
    exigir(not html, "a página antiga da nuvem no zip: " + ", ".join(html) + " (D43-6)")
    p.existe("switch/rh-launcher/updater.ini", "switch/rh-launcher/versoes.ini", "switch/rh-launcher/pesados.txt")
    # O endereço das partes do RH fica só no fonte-rh.ini, e o RH Launcher leva os dois arquivos dentro dele.
    for n in ("updater.ini", "fonte-rh.ini"):
        exigir(p.ler("switch/rh-launcher/" + n) in d, f"o RH Launcher não leva o {n} do pack")
    fonte = p.ini("switch/rh-launcher/fonte-rh.ini")["fonte"]["repositorio"].strip()
    exigir(re.fullmatch(r"[\w-]+/[\w.-]+", fonte), "fonte-rh.ini sem repositorio=dono/nome")
    return (f"RH Launcher (hbmenu.nro, com o RH Updater e os Ajustes), RH Transfer e RH Setup (a nuvem pelo QR do RH-Emu, sem a "
            f"página antiga, e as conquistas pelo RH-Emu); atualizações do RH em {fonte}")


def rhemu(p):
    d = p.nro("switch/rhemu/rhemu.nro")
    exigir(b"RH-Emu" in d, "rhemu.nro sem o nome RH-Emu")
    ini = p.texto("switch/rhemu/rhemu.ini")
    exigir("cpu=tradutor" in ini and "cache=1" in ini, "rhemu.ini sem os valores padrão")
    # Uma fonte só (D4-76): o do pack é o rhemu/config/rhemu.ini, e o app leva o mesmo texto dentro.
    fonte = montador.RHEMU_INI.read_text(encoding="utf-8")
    exigir(ini.replace("\r\n", "\n") == fonte, "rhemu.ini diferente do rhemu/config/rhemu.ini")
    exigir(fonte.encode() in d, "o rhemu.nro não leva o rhemu/config/rhemu.ini dentro")
    exigir("so_dock_ou_carregando=0" in ini and "overclock=1" in ini,
           "rhemu.ini sem so_dock_ou_carregando=0 e overclock=1 (D3-50)")
    lista, de_onde = consoles.carregar()
    p.existe(*[f"switch/rhemu/{x}/" for x in ("bios", "cache", "saves", "estados")], *[f"{x}/" for x in consoles.pastas(lista)])
    jogos = {n for n in p.nomes if re.fullmatch(r"switch/rhemu/jogos/[^/]+/", n)}
    exigir(jogos == {f"{x}/" for x in consoles.pastas(lista)}, "pasta de jogos de console que não está pronto")
    leia = p.texto("LEIA-ME.txt").replace("\r\n", "\n")
    exigir(consoles.texto_prontos(lista) in leia and consoles.texto_em_breve(lista, json.loads(p.texto("rhpack/version.json"))["versao"]) in leia, "LEIA-ME com outra lista de consoles")
    sobra = [n for n in p.nomes if n.startswith("switch/rhemu/") and not n.endswith("/")
             and n not in ("switch/rhemu/rhemu.nro", "switch/rhemu/rhemu.ini",
                           "switch/rhemu/capas/LEIA-ME.txt",    # Prompt V (D42-1): o resto de capas/ no item das capas
                           "switch/rhemu/cheats/LEIA-ME.txt", "switch/rhemu/patches/LEIA-ME.txt")]   # Prompt 4 (D42-10)
    exigir(not sobra, "arquivos a mais em switch/rhemu: " + ", ".join(sobra))
    # Licença do FFmpeg (LGPL 2.1, D3-20): o texto do rhemu/third_party, sem mudança, e a linha de onde está o código.
    lgpl = p.texto(f"{montador.LICENCAS_NO_SD}/{montador.FFMPEG_LGPL_NO_SD}")
    exigir(montador.FFMPEG_LGPL.read_text(encoding="utf-8") in lgpl and montador.FFMPEG_CODIGO in lgpl,
           f"{montador.FFMPEG_LGPL_NO_SD} sem o texto da LGPL 2.1 ou sem a linha do código")
    exigir(montador.FFMPEG_LGPL_NO_SD in leia, "o LEIA-ME não diz onde está a licença do FFmpeg")
    # O RH-Emu inteiro: GPL 3.0 (D4-75), igual ao rhemu/LICENSE.
    gpl = p.texto(f"{montador.LICENCAS_NO_SD}/{montador.RHEMU_GPL_NO_SD}")
    exigir(montador.RHEMU_GPL.read_text(encoding="utf-8") in gpl and montador.FFMPEG_CODIGO in gpl and "Version 3, 29 June 2007" in gpl,
           f"{montador.RHEMU_GPL_NO_SD} sem o texto da GPL 3 ou sem a linha do código")
    exigir(montador.RHEMU_GPL_NO_SD in leia, "o LEIA-ME não diz onde está a licença do RH-Emu")
    commit = git("log", "-1", "--format=%h", "--", "rhemu").strip()
    com, sem = ([c["nome"] for c in lista if c["pronto"] is x] for x in (True, False))
    difs = consoles.diferencas(lista)
    return (f"commit {commit}; licença do FFmpeg em {montador.LICENCAS_NO_SD}/; {de_onde.relative_to(REPO)}: roda {', '.join(com)}; em breve: {', '.join(sem) or 'nenhum'}; pastas vazias"
            + (f"; AVISO, não bate com o sistemas.cpp: {'; '.join(difs)}" if difs else ""))


# Caminhos citados no LEIA-ME que não vêm no zip: o console, o app ou o dono criam.
CRIADOS_DEPOIS = {"backup/", "rhpack/instalar/", "rhpack/undervolt/hoc.kip.bak", "rhpack/uv-ok.txt", "switch/SwitchNOW/", "switch/prod.keys",
                  "switch/rh-launcher/firmware/", "switch/rhemu/log.txt", "switch/rhsetup/log.txt",
                  "switch/rh-launcher/log.txt",   # o RH Launcher cria ao abrir (D3-32: as trocas de switch/MeusApps/)
                  "atmosphere/contents/420000000000000E/flags/",
                  # v0.3: o Relatório do teste (RH Launcher), o nuvem.ini (o dono manda; nunca no zip, D3-16) e o
                  # roteiro do teste, que fica no GitHub
                  "rhpack/relatorio/relatorio-", "switch/rhemu/nuvem.ini", "rhpack/docs/teste-final.md",
                  # e a pasta das conquistas sem internet, que o RH-Emu cria (nunca no zip, D3-21)
                  "switch/rhemu/conquistas/",
                  # v0.4: os números das partidas e do Teste de velocidade, que o RH-Emu grava (D-236, D-237; D4-78)
                  "switch/rhemu/medidas.txt", "switch/rhemu/teste-velocidade.txt",
                  # Prompt S: o Teste de som do RH-Emu (D-541)
                  "switch/rhemu/teste-som.txt", "switch/rhemu/teste-som.wav",
                  # Prompt O: a lista de otimizações por jogo do dono, que só existe se ele fizer uma (D-485)
                  "switch/rhemu/otimizacoes-jogos.txt",
                  # Prompt P1: o retrato de um jogo de PS2 parado, que o RH-Emu grava só se ele ficar preso (D-628; LEIA-ME, D44-43)
                  "switch/rhemu/ps2-preso.txt",
                  # Correção sysNAND: o log do RH Boot e o hekate_ipl.ini de antes de regravar a [NAND original] (D3-36)
                  "rhpack/logs/rhboot-emunand.txt", "bootloader/hekate_ipl-anterior.ini"}


def leia_me(p, m):
    t = p.texto("LEIA-ME.txt")
    exigir("@" not in t, "sobrou uma marca @...@ no LEIA-ME")
    citados = {c.rstrip(".") for c in re.findall(
        r"(?<![\w/.])((?:atmosphere|bootloader|switch|config|rhpack|themes|backup)/[\w./\-]*)", t)}
    tem = {n.lower() for n in p.nomes} | {n[:i + 1].lower() for n in p.nomes for i, c in enumerate(n) if c == "/"}
    falta = sorted(c for c in citados - CRIADOS_DEPOIS - {"rhpack/meus-arquivos"} if c.lower() not in tem)
    exigir(not falta, "cita o que não está no zip: " + ", ".join(falta))
    # As opções do RH Boot, com o nome exato do código dele.
    menu = "".join(f.read_text(encoding="utf-8", errors="replace") for f in (RHPACK / "apps/rhboot/nyx/nyx_gui/frontend").glob("*.c"))
    for nome in ("NAND original", "Criar emuNAND", "Entrar na emuNAND", "Usar padrão", "Avançado", "Nyx original",
                 "Undervolt", "Atualizar firmware da emuNAND", "Desligar", "Copiar jogos do microSD para a emuNAND",
                 "Copiar também os jogos instalados no microSD"):
        exigir(nome in t and nome in menu, f"a opção '{nome}' não está igual no LEIA-ME e no RH Boot")
    puro, micro = ({i.filename: i.CRC for i in x.z.infolist()} for x in (p, m))
    meus = [f for f in (RHPACK / "meus-arquivos").rglob("*") if f.is_file() and f.name != ".gitkeep"]
    exigir((puro == micro) or meus, "meus-arquivos vazia, mas os dois zips são diferentes")
    return f"{len(citados)} caminhos e as opções do RH Boot certos; " + (
        f"{len(meus)} arquivo(s) de meus-arquivos no -microSD.zip" if meus else "meus-arquivos vazia: os dois zips iguais por dentro")


def temas(p, m):
    """Os 5 temas do Themezer em themes/ nos dois zips, com o SHA-256 do terceiros.lock (D2-1)."""
    cfg = json.loads((RHPACK / "packages.json").read_text(encoding="utf-8"))
    fixos = {t["codigo"]: t for t in json.loads((RHPACK / "terceiros.lock").read_text(encoding="utf-8")).get("temas", [])}
    lista = cfg.get("temas", [])
    exigir(len(lista) == 5, f"o packages.json tem {len(lista)} temas; esperado 5")
    esperados = sorted(t["arquivo"] for t in lista)
    for z in (p, m):
        achados = sorted(n for n in z.nomes if n.lower().endswith(".nxtheme"))
        exigir(achados == esperados, f"{Path(z.z.filename).name}: temas {achados}; esperado {esperados}")
        for t in lista:
            f = fixos.get(t["codigo"])
            exigir(f and f["url"] == f"https://api.themezer.net/switch/themes/{t['codigo']}/download",
                   f"{t['arquivo']}: fora do Themezer no terceiros.lock")
            d = z.ler(t["arquivo"])
            exigir(hashlib.sha256(d).hexdigest() == f["sha256"] and len(d) == f["bytes"],
                   f"{Path(z.z.filename).name}: {t['arquivo']} diferente do terceiros.lock")
            with zipfile.ZipFile(io.BytesIO(d)) as nx:
                info = json.loads(nx.read("info.json").decode("utf-8-sig"))
            exigir(f":{t['codigo']}:" in str(info.get("Id")) and info.get("Target") == t["alvo"],
                   f"{t['arquivo']}: info.json com Id {info.get('Id')!r} e Target {info.get('Target')!r}")
    # "Instalar todos os temas" do RH Setup (D3-84): os mesmos 5, na mesma ordem, cada um com o destino da sua tela.
    cfg_s = (RHPACK / "apps/rhsetup/source/config.h").read_text(encoding="utf-8")
    def lista_c(nome):
        m = re.search(r"#define\s+" + nome + r"\s+\{(.*?)\}", cfg_s, re.S)
        exigir(m, f"{nome} não achado no config.h do RH Setup")
        return re.findall(r'"([^"]+)"', m.group(1))
    exigir(lista_c("RHS_TODOS_ARQ") == [t["arquivo"].split("/")[-1] for t in lista],
           "RHS_TODOS_ARQ do RH Setup diferente da lista temas do packages.json")
    destino = {"home": "0100000000001000/romfs/lyt/ResidentMenu.szs", "apps": "0100000000001000/romfs/lyt/Flaunch.szs",
               "lock": "0100000000001000/romfs/lyt/Entrance.szs", "psl": "0100000000001007/romfs/lyt/Psl.szs",
               "set": "0100000000001000/romfs/lyt/Set.szs"}
    exigir(lista_c("RHS_TODOS_DEST") == ["/atmosphere/contents/" + destino[t["alvo"]] for t in lista],
           "RHS_TODOS_DEST do RH Setup não bate com a tela (alvo) de cada tema")
    exigir("Instalar todos os temas".encode() in p.nro("switch/rhsetup/rhsetup.nro"),
           "rhsetup.nro sem \"Instalar todos os temas\" (D3-84)")
    return ", ".join(f"{t['arquivo'].split('/')[-1]} ({fixos[t['codigo']]['bytes'] // 1000} KB)" for t in lista) + \
        "; iguais nos dois zips e ao terceiros.lock; nenhum aplicado; \"Instalar todos os temas\" no RH Setup"


def terceiros_fixos(_p):
    fixos = json.loads((RHPACK / "terceiros.lock").read_text(encoding="utf-8"))
    montado = json.loads((RHPACK / "build/montado.json").read_text(encoding="utf-8"))
    tags = {i["nome"]: i for i in montado["itens"] if i.get("tag")}
    exigir(tags == {i["nome"]: i for i in fixos["itens"] if i["nome"] in tags}, "o pack montado não usou o terceiros.lock")
    imagens = {f"{i['nome']}@{i['digest']}" for i in fixos["imagens"]}
    for w in sorted((REPO / ".github/workflows").glob("*.yml")):
        usadas = set(re.findall(r"container:\s*(\S+)", w.read_text(encoding="utf-8")))
        exigir(usadas <= imagens, f"{w.name} usa imagem fora do terceiros.lock: {', '.join(sorted(usadas - imagens))}")
    n = sum(len(i["arquivos"]) for i in fixos["itens"])
    return f"{n} arquivos por SHA-256, {len(fixos['ferramentas'])} ferramentas por commit e {len(imagens)} imagens por digest"


def horizon(p, rede):
    cfg = json.loads((RHPACK / "packages.json").read_text(encoding="utf-8"))
    ams = next(i for i in cfg["itens"] if i["nome"] == "Atmosphère")["versao"]
    hoc = next(i for i in cfg["itens"] if i["nome"] == "Horizon OC")["versao"]
    pede = "não conferido (sem rede)"
    if rede:
        pede = ler_ams_ver()
        exigir(pede == ams, f"o Horizon OC {hoc} pede o Atmosphère {pede} e o pack usa {ams}")
    lock = json.loads((RHPACK / "terceiros.lock").read_text(encoding="utf-8"))
    exigir(next(i for i in lock["itens"] if i["nome"] == "Atmosphère")["tag"] == ams, "Atmosphère baixado é outro")
    p.existe("atmosphere/package3", "atmosphere/hbl.nsp")
    d = p.ler("atmosphere/kips/hoc.kip")
    base = kip.achar_cust(d)
    kip.conferir_cabecalho(d, base)
    errados = [f"{c}={kip.ler(d, base, c)}" for c, (_, v) in kip.MUDANCAS.items() if kip.ler(d, base, c) != v]
    exigir(not errados, "hoc.kip com valores diferentes: " + ", ".join(errados))
    exigir(p.ler("rhpack/recuperar-oc/hoc.kip") == d, "a cópia de recuperação do hoc.kip é diferente")
    ini = p.ini("bootloader/hekate_ipl.ini")
    exigir(ini["emuNAND"]["kip1"] == "atmosphere/kips/hoc.kip" and ini["emuNAND"]["emummcforce"] == "1",
           "hekate_ipl.ini sem o hoc.kip na emuNAND")
    exigir("kip1" not in ini["NAND original"] and ini["NAND original"]["stock"] == "1", "NAND original não é stock")
    perfis = [f"{a}-{b}.ini" for a in ("seguro", "desempenho") for b in ("oled", "lite")]
    p.existe(*["config/horizon-oc/rhpack/" + x for x in perfis])
    pacote = p.texto("switch/.packages/RH Perfis/package.ini")
    for x in ("[Original]", "[Seguro]", "[Desempenho]", "[Seguro (Lite)]", "[Desempenho (Lite)]"):
        exigir(x in pacote, f"RH Perfis sem {x}")
    p.existe("switch/.overlays/ovlmenu.ovl")
    return f"Atmosphère {ams} (ams_ver.txt do Horizon OC {hoc}: {pede}); hoc.kip com {len(kip.MUDANCAS)} valores certos; 4 perfis; RH Perfis"


def api(url):
    req = urllib.request.Request("https://api.github.com/" + url, headers={"User-Agent": "rhpack-conferir",
                                 "Accept": "application/vnd.github+json"})
    if os.environ.get("GITHUB_TOKEN"):
        req.add_header("Authorization", "Bearer " + os.environ["GITHUB_TOKEN"])
    with urllib.request.urlopen(req, timeout=60) as r:
        return json.load(r)


def ler_ams_ver():
    arv = api(f"repos/Horizon-OC/Horizon-OC/git/trees/{HOC_COMMIT}?recursive=1")
    alvo = [x for x in arv["tree"] if x["path"].rsplit("/", 1)[-1] == "ams_ver.txt"]
    exigir(alvo, f"ams_ver.txt não achado no commit {HOC_COMMIT} do Horizon OC")
    txt = base64.b64decode(api(f"repos/Horizon-OC/Horizon-OC/git/blobs/{alvo[0]['sha']}")["content"]).decode()
    m = re.search(r"\d+\.\d+\.\d+", txt)
    exigir(m, "ams_ver.txt sem versão")
    return m.group(0)


def programas(p):
    p.nro("switch/DBI/DBI.nro")
    p.existe("switch/DBI/translation.bin", "switch/DBI/dbi.config")
    p.nro("switch/NXThemesInstaller.nro")
    p.nro("switch/appstore/appstore.nro")
    p.nro("switch/PortNX/PortNX.nro")
    p.nro("switch/JKSV/JKSV.nro")
    p.nro("switch/SysDVR-conf.nro")
    p.existe("switch/.overlays/Status-Monitor-Overlay.ovl")
    # MissionControl: 010000000000bd00; sys-con: 690000000000000D; SysDVR: 00FF0000A53BB665; ftpd: 420000000000000E
    baixo = {n.lower() for n in p.nomes}
    for nome, tid, ligado in (("MissionControl", "010000000000bd00", True), ("sys-con", "690000000000000d", True),
                              ("SysDVR", "00ff0000a53bb665", True), ("sys-ftpd-light", "420000000000000e", False)):
        pasta = f"atmosphere/contents/{tid}/"
        exigir(pasta + "exefs.nsp" in baixo, f"{nome}: falta {pasta}exefs.nsp")
        tem = pasta + "flags/boot2.flag" in baixo
        exigir(tem == ligado, f"{nome} está {'ligado' if tem else 'desligado'}")
    ftp = p.texto("config/sys-ftpd/config.ini")
    exigir(re.search(r"^user:=\s*$", ftp, re.M) and re.search(r"^password:=\s*$", ftp, re.M)
           and re.search(r"^anonymous:=0\s*$", ftp, re.M), "sys-ftpd com usuário, senha ou acesso anônimo no arquivo")
    return "DBI, NXThemes, App Store, PortNX, JKSV, SysDVR, Status Monitor; MissionControl e sys-con ligados; sys-ftpd-light desligado"


def streaming(p):
    upd = p.texto("switch/rh-launcher/updater.ini")
    pes = p.texto("switch/rh-launcher/pesados.txt").split()
    ver = p.texto("switch/rh-launcher/versoes.ini")
    cfg = (RHPACK / "apps/rhlauncher/source/config.h").read_text(encoding="utf-8")
    hb = p.ler("hbmenu.nro")
    for nome, repo, arq in (("GeForce NOW", "OpenCloudGaming/OpenNOW-Switch", "switch/opennow/opennow.nro"),
                            ("Xbox Cloud Gaming", "rmrf404/green-nx", "switch/green-nx/green-nx.nro"),
                            ("Moonlight (streaming do PC)", "XITRIX/Moonlight-Switch", "switch/moonlight/moonlight.nro")):
        p.nro(arq)
        exigir(f"[{nome}]" in upd and f"repositorio={repo}" in upd, f"{nome} fora do RH Updater")
        exigir(f"{nome}=" in ver, f"{nome} sem versão no versoes.ini")
        exigir(f'"{nome}"' in cfg and nome.encode() in hb, f"{nome} fora do RH Launcher")
        exigir(arq.rsplit("/", 1)[-1] in pes, f"{nome} fora do pesados.txt")
    exigir("rhemu.nro" in pes and "[RH-Emu]" in upd, "RH-Emu fora do pesados.txt ou do RH Updater")
    return "OpenNOW, green-nx e Moonlight-Switch no pack, no RH Launcher e no RH Updater"


# Correção sysNAND (D3-36, D3-41): a NAND original em stock e a emuNAND sem a Nintendo.
NAND_ORIGINAL = [("pkg3", "atmosphere/package3"), ("stock", "1"), ("emummc_force_disable", "1")]
IP_TESTE_CONEXAO = "95.216.149.205"   # o do emummc.txt do guia "Blocking Nintendo servers" (nh-server/switch-guide)
# Nomes que têm de dar 127.0.0.1: os 34 domínios do guia (pelo próprio nome e por um subdomínio), os da Nintendo que o
# console usa e os outros domínios da Nintendo por país (D3-41).
DOMINIOS_GUIA = (
    "nintendo.com nintendo.net nintendo.jp nintendo.co.jp nintendo.co.uk nintendo-europe.com nintendowifi.net nintendo.es "
    "nintendo.co.kr nintendo.tw nintendo.com.hk nintendo.com.au nintendo.co.nz nintendo.at nintendo.be nintendods.cz "
    "nintendo.dk nintendo.de nintendo.fi nintendo.fr nintendo.gr nintendo.hu nintendo.it nintendo.nl nintendo.no "
    "nintendo.pt nintendo.ru nintendo.co.za nintendo.se nintendo.ch nintendo.pl nintendoswitch.com nintendoswitch.com.cn "
    "nintendoswitch.cn").split()
DOMINIOS_EXTRAS = ("nintendo.com.br nintendo.com.mx nintendo.com.ar nintendo.ca nintendo.eu nintendo.ie nintendo.com.tw "
                   "nintendo.com.sg nintendo.com.cn nintendo.cn nintendoswitch.com.hk nintendoswitch.com.tw "
                   "nintendoswitch.co.kr").split()
NINTENDO_DO_CONSOLE = ("atum.hac.lp1.d4c.nintendo.net", "sun.hac.lp1.d4c.nintendo.net", "aqua.hac.lp1.d4c.nintendo.net",
                       "bugyo.hac.lp1.eshop.nintendo.net", "ecs-lp1.hac.shop.nintendo.net", "accounts.nintendo.com",
                       "api.accounts.nintendo.com", "receive-lp1.dg.srv.nintendo.net", "receive-lp1.er.srv.nintendo.net",
                       "dauth-lp1.ndas.srv.nintendo.net", "aauth-lp1.ndas.srv.nintendo.net", "g.hac.lp1.npns.srv.nintendo.net",
                       "bcat-list-lp1.cdn.nintendo.net", "pushmo.hac.lp1.eshop.nintendo.net", "e0d67c509fb203858ebcb2fe3f88c2aa.baas.nintendo.com")
# Nada disso pode ser bloqueado: o que o pack usa na emuNAND.
LIBERADOS = ("github.com", "api.github.com", "objects.githubusercontent.com", "raw.githubusercontent.com",
             "google.com", "www.googleapis.com", "oauth2.googleapis.com", "accounts.google.com", "drive.google.com",
             "retroachievements.org", "media.retroachievements.org", "play.geforcenow.com",
             "prod.cloudmatchbeta.nvidiagrid.net", "www.xbox.com", "xhome.gssv-play-prod.xboxlive.com", "login.live.com",
             "moonlight-stream.org")
# system_settings.ini: só estes nomes (todos do template da Atmosphère 1.12.3), com estes valores.
SYSTEM_SETTINGS = {("eupld", "upload_enabled"): "u8!0x0", ("atmosphere", "enable_dns_mitm"): "u8!0x1",
                   ("atmosphere", "add_defaults_to_dns_hosts"): "u8!0x1"}


def secao_ini(texto, nome):
    """As linhas chave=valor da seção [nome] do hekate_ipl.ini, na ordem e com repetidas (None se não há a seção)."""
    kvs, dentro, achou = [], False, False
    for l in texto.replace("\r", "").split("\n"):
        s = l.strip()
        if s.startswith("["):
            dentro = s == f"[{nome}]"
            achou |= dentro
        elif dentro and "=" in s and not s.startswith(("#", ";", "{")):
            k, v = s.split("=", 1)
            kvs.append((k.strip(), v.strip()))
    return kvs if achou else None


def hosts_dns(texto):
    """As linhas do hosts da Atmosphère como o dns_mitm lê: (ip, nome) na ordem; '#' e o que não é IP ficam de fora."""
    pares = []
    for l in texto.replace("\r", "").split("\n"):
        p = l.split()
        if p and re.fullmatch(r"\d{1,3}(\.\d{1,3}){3}", p[0]):
            pares += [(p[0], n) for n in p[1:]]
    return pares


def resolve(pares, nome):
    """O IP que o dns_mitm da Atmosphère 1.12.3 dá ao nome: cada linha entra no começo da lista e a busca vai do começo,
    então vale a ÚLTIMA linha que casa (o '*' do wildcardcmp casa qualquer coisa; maiúsculas contam). None = não casa."""
    ip = None
    for i, n in pares:
        if fnmatch.fnmatchcase(nome, n.replace("[", "[[]").replace("?", "[?]")):
            ip = i
    return ip


def nintendo(p):
    # [NAND original] sempre em stock (D3-36): exatamente estas três chaves, cada uma uma vez.
    kvs = secao_ini(p.texto("bootloader/hekate_ipl.ini"), "NAND original")
    exigir(kvs is not None, "hekate_ipl.ini sem [NAND original]")
    exigir(sorted(kvs) == sorted(NAND_ORIGINAL), f"[NAND original] diferente de stock: {kvs}")
    emu = dict(secao_ini(p.texto("bootloader/hekate_ipl.ini"), "emuNAND") or [])
    exigir(emu.get("emummcforce") == "1", "[emuNAND] sem emummcforce=1")
    # DNS MITM e o que o system_settings.ini desliga (D3-41).
    s = p.ini("atmosphere/config/system_settings.ini")
    tem = {(sec, k): v.strip() for sec in s.sections() for k, v in s[sec].items()}
    exigir(tem == SYSTEM_SETTINGS, f"system_settings.ini diferente do esperado: {tem}")
    # Hosts: só o emummc.txt (nem sysmmc.txt, nem default.txt, nem emummc_XXXX.txt).
    outros = sorted(n for n in p.nomes if n.lower().startswith("atmosphere/hosts/") and not n.endswith("/")
                    and n.lower() != "atmosphere/hosts/emummc.txt")
    exigir(not outros, "arquivo de hosts a mais: " + ", ".join(outros))
    bruto = p.ler("atmosphere/hosts/emummc.txt")
    exigir(len(bruto) < 0x8000, "emummc.txt grande demais para o dns_mitm (0x8000)")
    pares = hosts_dns(bruto.decode("utf-8"))
    nomes = [n for d in DOMINIOS_GUIA + DOMINIOS_EXTRAS for n in (d, "www." + d, "a.b." + d)] + list(NINTENDO_DO_CONSOLE)
    soltos = [n for n in nomes if resolve(pares, n) != "127.0.0.1"]
    exigir(not soltos, "não bloqueados: " + ", ".join(soltos))
    for n in ("conntest.nintendowifi.net", "ctest.cdn.nintendo.net"):
        exigir(resolve(pares, n) == IP_TESTE_CONEXAO, f"{n} não vai para {IP_TESTE_CONEXAO} (o IP do guia)")
    presos = [n for n in LIBERADOS if resolve(pares, n) is not None]
    exigir(not presos, "bloqueados por engano: " + ", ".join(presos))
    e = p.ini("exosphere.ini")["exosphere"]
    exigir(e["blank_prodinfo_emummc"].strip() == "1", "PRODINFO da emuNAND não está em branco")
    exigir(e["blank_prodinfo_sysmmc"].strip() == "0" and e["allow_writing_to_cal_sysmmc"].strip() == "0",
           "o PRODINFO da NAND original seria mexido")
    return (f"[NAND original] em stock; DNS MITM com {len(nomes)} nomes da Nintendo em 127.0.0.1 e o teste de conexão em "
            f"{IP_TESTE_CONEXAO}; {len(LIBERADOS)} liberados; relatórios de erro desligados; só o emummc.txt; "
            "blank_prodinfo_emummc=1")


def nintendo_dois(p, m):
    nintendo(m)   # o -microSD também (o meus-arquivos não pode desfazer nada disso)
    return nintendo(p) + " — nos dois zips"


def override(p):
    c = p.ini("atmosphere/config/override_config.ini")
    exigir("hbl_config" in c, "sem [hbl_config]")
    h = c["hbl_config"]
    exigir(h.get("program_id_0", "").strip().upper() == "010000000000100D", "program_id_0 não é o Álbum")
    exigir(h.get("override_key_0", "").strip() == "!R", "override_key_0 não é !R")
    # D3-29: segurar R ao abrir qualquer jogo abre o RH Launcher com a memória cheia.
    exigir(h.get("override_any_app", "").strip().lower() == "true", "override_any_app não é true")
    exigir(h.get("override_any_app_key", "").strip() == "R", "override_any_app_key não é R")
    return ("program_id_0=010000000000100D (Álbum) com override_key_0=!R; "
            "override_any_app=true e override_any_app_key=R (segurar R em qualquer jogo)")


def override_dois(p, m):
    override(m)   # o -microSD pode ter o do dono (meus-arquivos), mas também tem de segurar R em qualquer jogo
    return override(p) + " — nos dois zips"


def meus_apps(p, do_dono=()):
    """switch/MeusApps/ (D3-32): uma cópia, igual byte a byte, de cada .nro do zip, com o nome da lista do
    meusapps.h; o LEIA-ME.txt da pasta lista cada cópia e o original; nada a mais nem a menos."""
    pares, texto = montador.meus_apps_lista()
    pasta = montador.MEUSAPPS_NO_SD + "/"
    nros = [n for n in p.nomes if n.lower().endswith(".nro") and not n.startswith(pasta)]
    copia_de = {o: c for o, c in pares}
    sem = [n for n in nros if n not in copia_de]
    exigir(not sem, "sem cópia em switch/MeusApps/: " + ", ".join(sem))
    for o in nros:
        c = pasta + copia_de[o]
        exigir(c in p.conj, f"falta {c} (cópia de {o})")
        exigir(p.ler(c) == p.ler(o), f"{c} diferente de {o}")
    sobra = [o for o, _ in pares if o not in set(nros)]
    exigir(not sobra, "a lista do meusapps.h tem .nro que o zip não tem: " + ", ".join(sobra))
    dentro = sorted(n[len(pasta):] for n in p.nomes if n.startswith(pasta) and not n.endswith("/")
                    and n not in do_dono)   # no -microSD, o que o dono pôs em meus-arquivos/switch/MeusApps/
    esperado = sorted([c for _, c in pares] + ["LEIA-ME.txt"])
    exigir(dentro == esperado, f"switch/MeusApps/ com {dentro}; esperado {esperado}")
    leia = p.ler(pasta + "LEIA-ME.txt")
    exigir(leia == montador.meus_apps_leia(pares, texto), "LEIA-ME.txt de switch/MeusApps/ diferente do meusapps.h")
    t = leia.decode("utf-8")
    exigir(all(f"{c}  <-  {o}\r\n" in t for o, c in pares), "o LEIA-ME.txt não lista cada cópia e o original")
    return f"{len(nros)} .nro, {len(nros)} cópias iguais e o LEIA-ME.txt"


def meus_apps_dois(p, m):
    dono = montador.MEUS_ARQUIVOS / montador.MEUSAPPS_NO_SD
    do_dono = {f"{montador.MEUSAPPS_NO_SD}/{x.relative_to(dono).as_posix()}" for x in dono.rglob("*") if x.is_file()
               and x.name != ".gitkeep" and x.name.lower() != "leia-me.txt"} if dono.is_dir() else set()
    meus_apps(m, do_dono)
    return meus_apps(p) + " — nos dois zips"


# Prompt U3 (D3-80 a D3-83): os apps de mods e o NXThemes Installer, nos dois zips, com a cópia em switch/MeusApps,
# a licença, o RH Updater (repositório original) e o nome no RH Launcher.
MODS = (("Baixar mods e traduções", "SimpleModDownloader", "PoloNX/SimpleModDownloader",
         "switch/SimpleModDownloader/SimpleModDownloader.nro", "SimpleModDownloader.nro"),
        ("Gerenciar mods", "SimpleModManager", "nadrino/SimpleModManager",
         "switch/SimpleModManager.nro", "SimpleModManager.nro"),
        ("NXThemes Installer", "NXThemes Installer", "exelix11/SwitchThemeInjector",
         "switch/NXThemesInstaller.nro", "NXThemes-Installer.nro"))


def mods_dois(p, m):
    cfg = (RHPACK / "apps/rhlauncher/source/config.h").read_text(encoding="utf-8")
    hb = p.ler("hbmenu.nro")
    lock = {i["nome"]: i for i in json.loads((RHPACK / "terceiros.lock").read_text(encoding="utf-8"))["itens"]}
    for z in (p, m):
        upd = z.texto("switch/rh-launcher/updater.ini")
        cred = z.texto("rhpack/licencas/CREDITOS.txt")
        exigir(z.ler("rhpack/licencas/GPL-3.0.txt") and z.ler("rhpack/licencas/GPL-2.0.txt"), "faltam as licenças GPL")
        exigir(z.ler(f"rhpack/licencas/{montador.RHEMU_GPL_NO_SD}") and z.ler(f"rhpack/licencas/{montador.FFMPEG_LGPL_NO_SD}"), "falta a licença do RH-Emu ou a do FFmpeg")
        # Prompt V (D42-2): a licença da Inter (a letra do RH-Emu), no CREDITOS.txt e nos avisos do RH-Emu.
        ofl = z.texto(f"rhpack/licencas/{montador.INTER_OFL_NO_SD}")
        exigir("SIL OPEN FONT LICENSE Version 1.1" in ofl and "The Inter Project Authors" in ofl, "falta a licença da Inter (OFL)")
        exigir(montador.INTER_OFL_NO_SD in cred and "rsms/inter" in cred and "nothings/stb" in cred, "a Inter e o stb fora do CREDITOS.txt")
        exigir("rsms/inter" in z.texto("rhpack/licencas/RH-Emu-avisos.txt"), "a Inter fora do RH-Emu-avisos.txt")
        for nome, item, repo, arq, copia in MODS:
            d = z.nro(arq)
            fixo = lock[item]["arquivos"][0]
            exigir(hashlib.sha256(d).hexdigest() == fixo["sha256"], f"{arq} diferente do terceiros.lock")
            exigir(z.ler("switch/MeusApps/" + copia) == d, f"switch/MeusApps/{copia} diferente de {arq}")
            exigir(f"[{item}]" in upd and f"repositorio={repo}" in upd, f"{item} fora do RH Updater")
            exigir(repo in cred, f"{item} fora do CREDITOS.txt")
            if item != "NXThemes Installer":
                exigir(f'"{nome}"' in cfg and nome.encode() in hb, f"{nome} fora do RH Launcher")
    return "SimpleModDownloader 2.3.0, SimpleModManager 2.1.4 e NXThemes Installer, com cópias, licenças e RH Updater"


def uv_ok_dois(p, m):
    """Sysmodule rh-uv-ok (D3-62) nos dois zips, igual: ExeFS só com main e main.npdm, Program ID certo, ligado no
    boot2 e só em atmosphere/contents (a NAND original não carrega)."""
    pasta = montador.UV_OK_NO_SD + "/"
    for z in (p, m):
        achados = sorted(n[len(pasta):] for n in z.nomes if n.startswith(pasta) and not n.endswith("/"))
        exigir(achados == ["exefs.nsp", "flags/boot2.flag"],
               f"{Path(z.z.filename).name}: {pasta} com {achados}, esperado exefs.nsp e flags/boot2.flag")
    d = p.ler(pasta + "exefs.nsp")
    exigir(m.ler(pasta + "exefs.nsp") == d, "rh-uv-ok diferente nos dois zips")
    exigir(sorted(montador.pfs0_nomes(d)) == ["main", "main.npdm"], "rh-uv-ok: o exefs.nsp não tem só main e main.npdm")
    i = d.find(b"ACI0")
    exigir(i > 0 and d[i + 0x10:i + 0x18] == bytes.fromhex(montador.UV_OK_TID)[::-1], "rh-uv-ok: Program ID errado")
    return f"{pasta}exefs.nsp ({len(d)} bytes, main e main.npdm, Program ID {montador.UV_OK_TID}) e flags/boot2.flag nos dois zips"


def topo(_p):
    cfg = (RHPACK / "apps/rhlauncher/source/config.h").read_text(encoding="utf-8")
    exigir(re.search(r'RHL_FIXO_0_ARQ\s+"NXThemesInstaller\.nro"', cfg)
           and re.search(r'RHL_FIXO_1_ARQ\s+"rh-transfer\.nro"', cfg)
           and re.search(r"RHL_N_FIXOS\s+2", cfg), "fixos do RH Launcher mudaram")
    return "1º NXThemes Installer, 2º RH Transfer (config.h; testado no logica-pc.sh)"


def sem_nsp(p, m):
    """Nenhum .nsp para instalar nos dois zips (D3-64): nem os forwarders, nem a pasta rhpack/instalar/, nem o
    forwarders.yml ou o segredo PROD_KEYS nos workflows. Só ficam o atmosphere/hbl.nsp e o exefs.nsp de cada sysmodule,
    ExeFS (main e main.npdm, sem nenhuma .nca), que o Atmosphère carrega sozinho."""
    exigir(not (REPO / ".github/workflows/forwarders.yml").exists(), "o .github/workflows/forwarders.yml voltou")
    for wf in sorted((REPO / ".github/workflows").glob("*.yml")):
        exigir("PROD_KEYS" not in wf.read_text(encoding="utf-8"), f"{wf.name} ainda usa o segredo PROD_KEYS")
    sistema = set()
    for z in (p, m):
        nome_zip = Path(z.z.filename).name
        ruins = [n for n in z.nomes if re.search(r"\.(nsp|nsz|xci|xcz)$", n, re.I) and not NSP_DO_SISTEMA.fullmatch(n.lower())]
        exigir(not ruins, f"{nome_zip}: .nsp para instalar: {ruins[:10]}")
        exigir(not [n for n in z.nomes if n.lower().startswith("rhpack/instalar/")], f"{nome_zip}: tem a pasta rhpack/instalar/")
        for n in z.nomes:
            if NSP_DO_SISTEMA.fullmatch(n.lower()):
                dentro = montador.pfs0_nomes(z.ler(n))
                exigir(dentro and not any(x.lower().endswith((".nca", ".ncz", ".cnmt")) for x in dentro)
                       and "main" in dentro, f"{nome_zip}: {n} não é um ExeFS (tem {dentro})")
                sistema.add(n)
    return (f"nenhum .nsp para instalar nos dois zips, sem rhpack/instalar/ e sem o segredo PROD_KEYS nos workflows; "
            f"ficam só os {len(sistema)} ExeFS do Atmosphère e dos sysmodules (hbl.nsp e exefs.nsp, sem .nca)")


def capas_dois(p, m):
    """Prompt V (D42-1): a pasta switch/rhemu/capas/ vai nos dois zips só com o LEIA-ME.txt; nenhuma imagem de capa
    (nem em outra pasta capas/) entra, e a licença da fonte (OFL da Inter) vai nos dois."""
    for z in (p, m):
        nome_zip = Path(z.z.filename).name
        dentro = sorted(n for n in z.nomes if n.lower().startswith("switch/rhemu/capas/") and not n.endswith("/"))
        exigir(dentro == ["switch/rhemu/capas/LEIA-ME.txt"], f"{nome_zip}: switch/rhemu/capas/ com {dentro[:10]}")
        imagens = [n for n in z.nomes if re.search(r"(^|/)capas/.*\.(png|jpe?g|webp)$", n, re.I)]
        exigir(not imagens, f"{nome_zip}: imagem de capa no zip: {imagens[:10]}")
        leia = z.texto("switch/rhemu/capas/LEIA-ME.txt")
        exigir("capas/snes/" in leia and "Escolher capa" in leia, f"{nome_zip}: o capas/LEIA-ME.txt não explica como pôr a capa")
        exigir(z.ler(f"rhpack/licencas/{montador.INTER_OFL_NO_SD}"), f"{nome_zip}: falta a licença da Inter")
    return "switch/rhemu/capas/ só com o LEIA-ME.txt, nenhuma capa e a licença da Inter (OFL) nos dois zips"


def trapacas_patches_dois(p, m):
    """Prompt 4 (D42-10): as pastas switch/rhemu/cheats/ e switch/rhemu/patches/ vão nos dois zips só com o LEIA-ME.txt;
    nenhum .cht nem patch de fã entra, e o rhemu.ini traz as chaves novas (vibração, trapaças e patches)."""
    for z in (p, m):
        nome_zip = Path(z.z.filename).name
        for pasta, exemplo in (("cheats", "cheats/snes/"), ("patches", "patches/snes/")):
            dentro = sorted(n for n in z.nomes if n.lower().startswith(f"switch/rhemu/{pasta}/") and not n.endswith("/"))
            exigir(dentro == [f"switch/rhemu/{pasta}/LEIA-ME.txt"], f"{nome_zip}: switch/rhemu/{pasta}/ com {dentro[:10]}")
            leia = z.texto(f"switch/rhemu/{pasta}/LEIA-ME.txt")
            exigir(exemplo in leia and "RH Transfer não apagam" in leia, f"{nome_zip}: o {pasta}/LEIA-ME.txt não explica o que pôr lá")
        de_fa = [n for n in z.nomes if re.search(r"\.(cht|bps|ups|xdelta|vcdiff|ppf)$", n, re.I)
                 or (n.lower().endswith(".ips") and not n.lower().startswith("atmosphere/"))]
        exigir(not de_fa, f"{nome_zip}: trapaça ou patch de fã no zip: {de_fa[:10]}")
        ini = z.texto("switch/rhemu/rhemu.ini")
        exigir(all(k in ini for k in ("vibracao=", "joycon_lado=", "trapacas=", "patches=")),
               f"{nome_zip}: o rhemu.ini sem as chaves do Prompt 4")
    return "switch/rhemu/cheats/ e patches/ só com o LEIA-ME.txt, nenhum .cht nem patch de fã, e o rhemu.ini com as chaves novas nos dois zips"


class SemRedirecionar(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *a, **k):
        return None


class LogIndisponivel(Falha):
    pass


def ler_logs(run, destino=None, filtro=None, tentativas=8):
    """Logs dos jobs já terminados do run (o do próprio job da conferência ainda não existe). Guarda em LOGS ou em
    destino; filtro = só os jobs com isto no nome."""
    destino = LOGS if destino is None else destino
    try:
        jobs = api(f"repos/{os.environ.get('GITHUB_REPOSITORY', 'Rholow/rhos')}/actions/runs/{run}/jobs?per_page=100&filter=latest")["jobs"]
    except (urllib.error.URLError, OSError, ValueError, KeyError) as e:
        raise LogIndisponivel(f"jobs do run {run}: {e}")
    abrir = urllib.request.build_opener(SemRedirecionar)
    for j in jobs:
        # Job pulado não tem log; o de um job que acabou de terminar pode levar alguns segundos para existir.
        if j["status"] != "completed" or j["conclusion"] == "skipped" or (filtro and filtro not in j["name"]):
            continue
        for tentativa in range(tentativas):
            req = urllib.request.Request(j["url"] + "/logs", headers={"User-Agent": "rhpack-conferir"})
            if os.environ.get("GITHUB_TOKEN"):
                req.add_header("Authorization", "Bearer " + os.environ["GITHUB_TOKEN"])
            try:
                try:
                    texto = abrir.open(req, timeout=60).read()
                except urllib.error.HTTPError as e:   # 302: o log fica num endereço assinado, sem o token
                    if e.code not in (301, 302, 303, 307) or not e.headers.get("Location"):
                        raise
                    with urllib.request.urlopen(e.headers["Location"], timeout=120) as r2:
                        texto = r2.read()
                break
            except urllib.error.HTTPError as e:
                if not (e.code == 404 and tentativa < tentativas - 1):
                    raise LogIndisponivel(f"log do job '{j['name']}': HTTP {e.code}")
                time.sleep(10)
        destino[j["name"]] = texto.decode("utf-8", "replace")
    if not destino:
        raise LogIndisponivel(f"nenhum job terminado no run {run}" + (f" com '{filtro}'" if filtro else ""))
    return destino


def chave_nos_logs(texto):
    """Linhas com cara de chave (só os números das linhas; o conteúdo nunca é impresso)."""
    achadas = []
    for i, linha in enumerate(texto.splitlines(), 1):
        linha = re.sub(r"^\ufeff?\d{4}-\d\d-\d\dT[\d:.]+Z ", "", linha)
        if any(x.search(linha) for x in CHAVE_NO_LOG):
            achadas.append(i)
    return achadas


def logs_actions(run):
    ler_logs(run)
    ruins = {nome: n for nome, texto in LOGS.items() if (n := chave_nos_logs(texto))}
    exigir(not ruins, "chave escrita no log: " + "; ".join(f"job '{k}', linha(s) {v[:10]}" for k, v in ruins.items()))
    tam = sum(len(t) for t in LOGS.values())
    return f"run {run}: {len(LOGS)} job(s) terminados, {tam // 1000} kB de log, nenhuma chave escrita"


def segredos_git(_p):
    exigir(git("rev-parse", "--is-shallow-repository").strip() == "false", "histórico do git incompleto (fetch-depth: 0)")
    nomes = set(git("log", "--all", "--no-renames", "-m", "--format=", "--name-only", "-z").replace("\n", "\0").split("\0"))
    ruim = sorted(n for n in nomes if re.search(r"\.(keys|nsp|xci|nsz|xcz|nca|ncz)$|(^|/)(prod|title|dev)\.keys", n, re.I))
    exigir(not ruim, "no histórico: " + ", ".join(ruim[:20]))
    r = subprocess.run(["git", "-C", str(REPO), "grep", "-lIE",
                        r"^[[:space:]]*(header_key|master_key_[0-9a-f]{2}|key_area_key_application_[0-9a-f]{2})[[:space:]]*=[[:space:]]*[0-9a-fA-F]{32}"],
                       capture_output=True, text=True)
    exigir(not r.stdout.strip(), "chave escrita em: " + r.stdout.replace("\n", " "))
    n = git("rev-list", "--all", "--count").strip()
    return f"nenhum .keys nem .nsp em {n} commits de todos os branches"


def limpo(p):
    ruins = montador.proibidos(p.nomes)
    exigir(not ruins, "; ".join(f"{c}: {n}" for c, n in ruins))
    # Zips dentro do zip (código-fonte do RH Boot) também.
    with tempfile.TemporaryDirectory() as t:
        for n in p.nomes:
            if n.lower().endswith(".zip"):
                p.z.extract(n, t)
                with zipfile.ZipFile(Path(t) / n) as z:
                    r = [x for x in montador.proibidos(z.namelist()) if not x[1].lower().endswith(".md")]
                    exigir(not r, f"dentro de {n}: {r}")
    # Cliente do Google (D3-16): em texto, qualquer um dos dois textos; em binário, uma credencial inteira.
    google = [f"{n} ({a})" for n in p.nomes if not n.endswith("/") for a in [montador.credencial_google(p.z.read(n), False)] if a]
    exigir(not google, "cliente do Google no zip: " + "; ".join(google[:10]))
    nsp = [n for n in p.nomes if n.lower().endswith(".nsp")]
    return (f"{len(p.nomes)} entradas, {Path(p.z.filename).stat().st_size / 1e6:.1f} MB; sem chaves, firmware, BIOS, jogos, "
            f"sigpatches, sys-patch, nuvem.ini ou cliente do Google; .nsp só os {len(nsp)} do próprio "
            "Atmosphère/sysmodules (hbl e exefs), nenhum para instalar")


def meus_arquivos(_p):
    """O rhpack/meus-arquivos do git: sem nuvem.ini nem cliente do Google (D3-16)."""
    base = montador.MEUS_ARQUIVOS
    ruins, n = [], 0
    for q in sorted(base.rglob("*")) if base.is_dir() else []:
        if q.is_file() and q.name != ".gitkeep":
            n += 1
            r = montador.meus_arquivos_recusa(q.relative_to(base).as_posix(), q.read_bytes())
            if r:
                ruins.append(f"{q.relative_to(base).as_posix()}: {r}")
    exigir(not ruins, "; ".join(ruins))
    return f"{n} arquivo(s), nenhum nuvem.ini nem cliente do Google"


def arvore(p):
    """Pastas até o 2º nível (3º em switch/), com o número de arquivos."""
    cont = {}
    for n in p.nomes:
        partes = n.rstrip("/").split("/")
        pastas = partes if n.endswith("/") else partes[:-1]
        lim = 3 if partes[0] == "switch" else 2
        for k in range(min(len(pastas), lim) + 1):
            chave = "/".join(pastas[:k])
            cont.setdefault(chave, 0)
            if not n.endswith("/"):
                cont[chave] += 1
    linhas = ["(raiz)  " + ", ".join(n for n in sorted(p.nomes) if "/" not in n)]
    for c in sorted(k for k in cont if k):
        linhas.append("  " * c.count("/") + c.rsplit("/", 1)[-1] + "/" + (f"  ({cont[c]})" if cont[c] else "  (vazia)"))
    return "\n".join(linhas)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--build", type=Path, default=RHPACK / "build")
    ap.add_argument("--resumo", type=Path)
    ap.add_argument("--sem-rede", action="store_true")
    ap.add_argument("--logs-run", help="id do run do Actions cujos logs são conferidos")
    ap.add_argument("--so-logs", metavar="ID", help="só confere os logs deste run")
    a = ap.parse_args()
    if a.so_logs:
        item("Logs do Actions sem chave", logs_actions, a.so_logs)
        return 0 if RESULTADOS[-1][0] else 1
    micro = sorted(a.build.glob("RH-Pack-v*-microSD.zip"))
    puro = sorted(set(a.build.glob("RH-Pack-v*.zip")) - set(micro))
    if len(micro) != 1 or len(puro) != 1:
        print(f"FALHA esperava um RH-Pack-v*.zip e um -microSD.zip em {a.build}")
        return 1
    p, m = Pack(puro[0]), Pack(micro[0])
    if a.logs_run:
        item("Logs do Actions sem chave", logs_actions, a.logs_run)
    item("RH Boot e hekate oficial", rhboot, p)
    item("Apps do RH", apps_rh, p)
    item("RH-Emu", rhemu, p)
    item("LEIA-ME.txt", leia_me, p, m)
    item("Arquivos de terceiros (terceiros.lock)", terceiros_fixos, p)
    item("Temas do Themezer (themes/)", temas, p, m)
    item("Atmosphère e Horizon OC", horizon, p, not a.sem_rede)
    item("Programas do pack", programas, p)
    item("Streaming", streaming, p)
    item("Bloqueio da Nintendo, NAND original e PRODINFO (dois zips)", nintendo_dois, p, m)
    item("override_config.ini (dois zips)", override_dois, p, m)
    item("switch/MeusApps (dois zips)", meus_apps_dois, p, m)
    item("Sysmodule rh-uv-ok do undervolt (dois zips)", uv_ok_dois, p, m)
    item("Apps de mods e NXThemes Installer (dois zips)", mods_dois, p, m)
    item("Topo do RH Launcher", topo, p)
    item("Nenhum .nsp para instalar (dois zips)", sem_nsp, p, m)
    item("Capas do RH-Emu e a licença da fonte (dois zips)", capas_dois, p, m)
    item("Trapaças e patches do RH-Emu (dois zips)", trapacas_patches_dois, p, m)
    item("Chaves e .nsp no git", segredos_git, p)
    item("rhpack/meus-arquivos sem nuvem.ini", meus_arquivos, p)
    item(puro[0].name, limpo, p)
    item(micro[0].name, limpo, m)
    # O zip do microSD tem de ter tudo do pack (meus-arquivos só acrescenta ou troca).
    item("microSD = pack + meus-arquivos", lambda: exigir({n for n in p.nomes if not n.endswith("/")} <= m.conj,
                                                          "falta arquivo do pack no zip do microSD"))
    ruins = [r for r in RESULTADOS if not r[0]]
    arv = arvore(p)
    print("\nÁrvore do " + puro[0].name + "\n" + arv)
    somas = "\n".join(f"{hashlib.sha256(z.read_bytes()).hexdigest()}  {z.name}  {z.stat().st_size} bytes" for z in puro + micro)
    print("\n" + somas)
    if a.resumo:
        with open(a.resumo, "a", encoding="utf-8") as f:
            f.write("## Conferência do RH Pack\n\n" + "\n".join(
                f"- {'✅' if ok else '❌'} **{t}** {('— ' + d) if d else ''}" for ok, t, d in RESULTADOS))
            f.write(f"\n\n```\n{somas}\n\n{arv}\n```\n")
            v = a.build / "versoes.md"
            if v.is_file():
                f.write("\n## Versões\n\n" + v.read_text(encoding="utf-8"))
    print(f"\n{len(RESULTADOS) - len(ruins)}/{len(RESULTADOS)} itens certos")
    return 1 if ruins else 0


if __name__ == "__main__":
    sys.exit(main())
