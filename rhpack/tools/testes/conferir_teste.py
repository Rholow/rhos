#!/usr/bin/env python3
"""Testa a parte nova do tools/conferir.py: chave escrita em log, nenhum .nsp para instalar e o rh-uv-ok (D3-62, D3-64).
Nada de chave de verdade: os valores são de mentira, feitos aqui. Também o código-fonte do RH Boot (três arquivos de mudanças)."""
import hashlib
import json
import struct
import sys
import tempfile
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import conferir  # noqa: E402

falhas = []


def confere(cond, txt):
    print(("ok    " if cond else "FALHA ") + txt)
    if not cond:
        falhas.append(txt)


def falha(f, *a):
    try:
        f(*a)
        return ""
    except conferir.Falha as e:
        return str(e)


HEX32 = "0123456789abcdef" * 2
TS = "2026-12-23T17:13:30.1234567Z "
c = conferir.chave_nos_logs
confere(c(TS + "header_key = " + HEX32 * 2) == [1], "header_key com valor no log é achada")
confere(c("key_area_key_application_00 = " + HEX32) == [1], "key_area_key_application_00 é achada")
confere(c("master_key_0a=" + HEX32) == [1], "master_key sem espaço é achada")
confere(c(TS + HEX32 + " = " + HEX32) == [1], "linha de title.keys é achada")
confere(c("PROD_KEYS: aGVhZGVyX2tleSA9IDAxMjM=") == [1], "prod.keys em base64 é achada")
confere(c("header_key = ***") == [], "valor mascarado pelo GitHub passa")
confere(c(TS + "sha256 " + HEX32 * 2 + "\nCache saved with key: rhpack-nros-1a2b3c4d-" + HEX32[:40]) == [],
        "SHA-256 e chave de cache passam")
confere(c("::error::PROD_KEYS não parece uma prod.keys (faltam header_key ou key_area_key_application_00).") == [],
        "mensagem do workflow sem valor passa")

# Nenhum .nsp para instalar (D3-64): só os ExeFS do Atmosphère e dos sysmodules; e o rh-uv-ok (D3-62).
def pfs0(nomes, resto=b"x" * 64):
    tab = b"".join(n.encode() + b"\0" for n in nomes)
    tab += b"\0" * (-len(tab) % 0x20)
    ents = b"".join(struct.pack("<QQII", 0, 1, sum(len(x) + 1 for x in nomes[:i]), 0) for i in range(len(nomes)))
    return b"PFS0" + struct.pack("<III", len(nomes), len(tab), 0) + ents + tab + resto


EXEFS = pfs0(["main", "main.npdm"])
UV = pfs0(["main.npdm", "main"], b"ACI0" + b"\0" * 12 + bytes.fromhex(conferir.montador.UV_OK_TID)[::-1] + b"x" * 32)
with tempfile.TemporaryDirectory() as t:
    def zipar(nome, extra=None, tirar=()):
        z = Path(t) / nome
        base = {"atmosphere/hbl.nsp": EXEFS, "atmosphere/contents/010000000000bd00/exefs.nsp": EXEFS,
                conferir.montador.UV_OK_NO_SD + "/exefs.nsp": UV, conferir.montador.UV_OK_NO_SD + "/flags/boot2.flag": b""}
        base.update(extra or {})
        with zipfile.ZipFile(z, "w") as f:
            for k, v in base.items():
                if k not in tirar:
                    f.writestr(k, v)
        return conferir.Pack(z)

    p, m = zipar("a.zip"), zipar("b.zip")
    confere(falha(conferir.sem_nsp, p, m) == "", "só o hbl.nsp e os exefs.nsp dos sysmodules: passa")
    confere(".nsp para instalar" in falha(conferir.sem_nsp, zipar("c.zip", {"rhpack/instalar/RH-Emu.nsp": EXEFS}), m),
            "um forwarder em rhpack/instalar: falha")
    confere(".nsp para instalar" in falha(conferir.sem_nsp, p, zipar("d.zip", {"switch/jogo.NSP": b"x"})),
            ".nsp em qualquer outra pasta, no -microSD.zip: falha")
    confere(".nsp para instalar" in falha(conferir.sem_nsp, zipar("e.zip", {"atmosphere/contents/x/y/exefs.nsp": EXEFS}), m),
            "exefs.nsp fora do lugar de um sysmodule: falha")
    confere("não é um ExeFS" in falha(conferir.sem_nsp, zipar("f.zip", {"atmosphere/hbl.nsp": pfs0(["a.nca", "b.cnmt.nca"])}), m),
            "um .nsp instalável no caminho do hbl: falha")
    confere("rhpack/instalar" in falha(conferir.sem_nsp, zipar("g.zip", {"rhpack/instalar/LEIA-ME.txt": b"x"}), m),
            "a pasta rhpack/instalar/ no zip: falha")
    confere(falha(conferir.uv_ok_dois, p, m) == "", "rh-uv-ok nos dois zips: passa")
    confere("boot2" in falha(conferir.uv_ok_dois, zipar("h.zip", tirar=(conferir.montador.UV_OK_NO_SD + "/flags/boot2.flag",)), m),
            "rh-uv-ok sem o boot2.flag: falha")
    confere("Program ID" in falha(conferir.uv_ok_dois, *(zipar(n, {conferir.montador.UV_OK_NO_SD + "/exefs.nsp": EXEFS}) for n in ("i.zip", "j.zip"))),
            "rh-uv-ok sem o Program ID certo: falha")

# nuvem.ini e cliente do Google (D3-16). Os valores de mentira são montados em pedaços: o GitHub recusa o push de
# qualquer coisa parecida com um cliente do Google inteiro.
FIM, PRE = ".apps.google" "usercontent.com", "GOC" "SPX-"
ID = "123456789012-abcdefghijklmnopqrstuvwxyz1234" + FIM
SEG = PRE + "AbCdEfGhIjKlMnOpQrStUvWxYz12"
with tempfile.TemporaryDirectory() as t:
    def zip_com(nome, arquivos):
        z = Path(t) / nome
        with zipfile.ZipFile(z, "w") as f:
            f.writestr("LEIA-ME.txt", "RH Pack\n")
            for k, v in arquivos.items():
                f.writestr(k, v)
        return conferir.Pack(z)
    nro = b"NRO0" + b"\0" * 64 + FIM.encode() + b"\0" + PRE.encode() + b"\0" * 8
    confere(falha(conferir.limpo, zip_com("ok.zip", {"switch/rhemu/rhemu.nro": nro})) == "",
            "binário com os dois textos soltos (o RH-Emu confere o formato): passa")
    confere("nuvem do RH-Emu" in falha(conferir.limpo, zip_com("n1.zip", {"switch/rhemu/nuvem.ini": ""})),
            "nuvem.ini vazio no zip: falha")
    confere("nuvem do RH-Emu" in falha(conferir.limpo, zip_com("n2.zip", {"switch/rhemu/nuvem/conta.txt": "x"})),
            "conta da nuvem no zip: falha")
    # Conquistas sem internet (D3-21): a fila, a estragada, a conta e o cache nunca, em nenhuma pasta.
    for i, nome in enumerate(("switch/rhemu/conquistas/fila.json", "switch/rhemu/conquistas/fila-estragada-1798.json",
                              "switch/rhemu/conquistas/conta.txt", "switch/rhemu/conquistas/cache/1234.json",
                              "outra/pasta/fila.json", "x/conquistas/conta.txt")):
        confere("nuvem do RH-Emu" in falha(conferir.limpo, zip_com(f"c{i}.zip", {nome: "{}"})), f"{nome} no zip: falha")
    confere("Google" in falha(conferir.limpo, zip_com("n3.zip", {"switch/rhemu/cliente.txt": "id=" + ID})),
            "texto com o ID do Google: falha")
    confere("Google" in falha(conferir.limpo, zip_com("n4.zip", {"config/x.ini": "s=" + PRE + "x"})),
            "texto com o começo da chave secreta: falha")
    confere("Google" in falha(conferir.limpo, zip_com("n5.zip", {"switch/x.nro": nro + ID.encode() + b"\0" + SEG.encode()})),
            "binário com uma credencial inteira: falha")
    r = conferir.montador.meus_arquivos_recusa
    confere(r("switch/rhemu/nuvem.ini", b"") != "" and r("NUVEM.INI", b"") != "", "meus-arquivos recusa nuvem.ini")
    confere(r("switch/rhemu/conquistas/conta.txt", b"x") != "", "meus-arquivos recusa a conta das conquistas")
    confere(r("notas.txt", ("ver " + FIM).encode()) != "" and r("a.bin", b"\0" + PRE.encode()) != "",
            "meus-arquivos recusa os dois textos, até em binário")
    confere(r("switch/rhemu/rhemu.ini", b"tema=escuro\n") == "", "meus-arquivos aceita o resto")
    # Prompt V (D42-1): nenhuma capa de jogo, em nenhum zip; só o LEIA-ME.txt da pasta capas/.
    for i, nome in enumerate(("switch/rhemu/capas/snes/Jogo.png", "switch/rhemu/capas/ps1/baixadas-caixa/X.cue.png",
                              "switch/rhemu/capas/snes/escolhas.txt", "outra/capas/x.JPG")):
        confere("capas de jogos" in falha(conferir.limpo, zip_com(f"k{i}.zip", {nome: "x"})), f"{nome} no zip: falha")
    confere(falha(conferir.limpo, zip_com("k9.zip", {"switch/rhemu/capas/LEIA-ME.txt": "x"})) == "", "o capas/LEIA-ME.txt passa")
    confere(r("switch/rhemu/capas/snes/Jogo.png", b"x") != "" and r("switch/rhemu/capas/LEIA-ME.txt", b"x") == "",
            "meus-arquivos recusa capas e aceita o LEIA-ME delas")
    # Prompt 4 (D42-10): nenhuma trapaça nem patch de fã; só o LEIA-ME.txt de cheats/ e de patches/.
    for i, nome in enumerate(("switch/rhemu/cheats/snes/Jogo.cht", "switch/rhemu/patches/snes/Jogo/traducao.bps",
                              "switch/rhemu/patches/ps1/Jogo/x.xdelta", "outra/cheats/y.cht")):
        confere("trapaças e patches" in falha(conferir.limpo, zip_com(f"t{i}.zip", {nome: "x"})), f"{nome} no zip: falha")
    for i, nome in enumerate(("switch/rhemu/cheats/LEIA-ME.txt", "switch/rhemu/patches/LEIA-ME.txt")):
        confere(falha(conferir.limpo, zip_com(f"u{i}.zip", {nome: "x"})) == "", f"o {nome} passa")
    confere(r("switch/rhemu/cheats/snes/Jogo.cht", b"x") != "" and r("switch/rhemu/patches/snes/J/a.ips", b"x") != ""
            and r("switch/rhemu/patches/LEIA-ME.txt", b"x") == "", "meus-arquivos recusa trapaças e patches e aceita o LEIA-ME")

# Código-fonte do RH Boot: os três arquivos de mudanças (v0.1, v0.2 e v0.3) e o LEIA-ME-FONTE citando os três.
with tempfile.TemporaryDirectory() as t:
    M = conferir.montador.MUDANCAS_RHBOOT
    V03 = "".join(f"- **CE-{i} — x.**\n" for i in range(1, 8)) + "".join(
        f"- **{d} — x.**\n" for d in conferir.montador.DECISOES_V03_RHBOOT)

    def pack_fonte(nome, tirar=None, leia=None, v03=V03):
        import io as _io
        b = _io.BytesIO()
        with zipfile.ZipFile(b, "w") as f:
            d = "RH-Boot-src-v0.3/"
            for n in ("UPSTREAM.txt", "LICENSE"):
                f.writestr(d + n, "x")
            for n in M:
                if n != tirar:
                    f.writestr(d + n, v03 if n == M[2] else "x")
            f.writestr(d + "LEIA-ME-FONTE.txt", leia if leia is not None else " ".join(M))
        z = Path(t) / nome
        with zipfile.ZipFile(z, "w") as f:
            f.writestr("rhpack/version.json", json.dumps({"versao": "0.3"}))
            f.writestr("rhpack/fonte/RH-Boot-src-v0.3.zip", b.getvalue())
        return conferir.Pack(z)
    confere(falha(conferir.fonte_rhboot, pack_fonte("f1.zip")) == "", "fonte do RH Boot com os 3 arquivos: passa")
    confere(M[2] in falha(conferir.fonte_rhboot, pack_fonte("f2.zip", tirar=M[2])), "fonte sem o da v0.3: falha")
    confere("LEIA-ME-FONTE" in falha(conferir.fonte_rhboot, pack_fonte("f3.zip", leia=" ".join(M[:2]))),
            "LEIA-ME-FONTE sem citar o da v0.3: falha")
    confere("CE-7" in falha(conferir.fonte_rhboot, pack_fonte("f4.zip", v03=V03.replace("CE-7", "CE-X"))),
            "mudanças da v0.3 sem a CE-7: falha")
    txt = conferir.montador.mudancas_rhboot_v03()
    confere(all(f"**CE-{i} " in txt for i in range(1, 8)) and "**D3-10 " in txt and "**D3-23 " in txt
            and "**D3-25 " not in txt, "RH-BOOT-MUDANCAS-v0.3.txt do decisoes-v0.3.md: CE-1 a CE-7, D3-10 e D3-23")

    # override_config.ini (D3-29): o do pack passa; any_app desligado ou outra tecla falham.
    OV = (conferir.RHPACK / "sd-overlay/atmosphere/config/override_config.ini").read_text(encoding="utf-8")

    def pack_ov(nome, texto):
        z = Path(t) / nome
        with zipfile.ZipFile(z, "w") as f:
            f.writestr("atmosphere/config/override_config.ini", texto)
        return conferir.Pack(z)
    confere(falha(conferir.override, pack_ov("o1.zip", OV)) == "", "override_config.ini do pack: passa")
    confere("override_any_app não é true" in falha(conferir.override, pack_ov(
        "o2.zip", OV.replace("override_any_app=true", "override_any_app=false"))), "override_any_app=false: falha")
    confere("override_any_app_key não é R" in falha(conferir.override, pack_ov(
        "o3.zip", OV.replace("override_any_app_key=R", "override_any_app_key=ZR"))), "override_any_app_key=ZR: falha")
    confere("override_any_app_key" in falha(conferir.override, pack_ov(
        "o4.zip", OV.replace("override_any_app_key=R\n", ""))), "sem override_any_app_key: falha")
    confere("Álbum" in falha(conferir.override, pack_ov(
        "o5.zip", OV.replace("program_id_0=010000000000100D", "program_id_0=0100ABCD00000000"))),
        "program_id_0 que não é o Álbum: falha")

    # switch/MeusApps (D3-32): uma cópia igual de cada .nro, com o nome do meusapps.h.
    pares, texto = conferir.montador.meus_apps_lista()

    def pack_ma(nome, mudar=None, tirar=None, extra=None):
        z = Path(t) / nome
        with zipfile.ZipFile(z, "w") as f:
            for o, c in pares:
                d = b"NRO " + o.encode()
                f.writestr(o, d)
                if c != tirar:
                    f.writestr("switch/MeusApps/" + c, d + (b"x" if c == mudar else b""))
            f.writestr("switch/MeusApps/LEIA-ME.txt", conferir.montador.meus_apps_leia(pares, texto))
            if extra:
                f.writestr(extra, b"NRO extra")
        return conferir.Pack(z)
    confere(falha(conferir.meus_apps, pack_ma("m1.zip")) == "", "MeusApps: todas as cópias iguais passam")
    confere("diferente de switch/DBI/DBI.nro" in falha(conferir.meus_apps, pack_ma("m2.zip", mudar="DBI.nro")),
            "MeusApps: cópia diferente do original falha")
    confere("falta switch/MeusApps/JKSV.nro" in falha(conferir.meus_apps, pack_ma("m3.zip", tirar="JKSV.nro")),
            "MeusApps: cópia faltando falha")
    confere("sem cópia" in falha(conferir.meus_apps, pack_ma("m4.zip", extra="switch/novo/Novo.nro")),
            "MeusApps: .nro do pack sem cópia falha")
    confere("esperado" in falha(conferir.meus_apps, pack_ma("m5.zip", extra="switch/MeusApps/Sobra.nro")),
            "MeusApps: arquivo a mais na pasta falha")

    confere(all(f"**{d} " in txt for d in ("D3-35", "D3-36", "D3-37", "D3-38", "D3-39", "D3-40")),
            "RH-BOOT-MUDANCAS-v0.3.txt com a Correção sysNAND (D3-35 a D3-40)")
    confere("D3-36" in falha(conferir.fonte_rhboot, pack_fonte("f5.zip", v03=V03.replace("**D3-36 ", "**D3-3X "))),
            "mudanças da v0.3 sem a D3-36 (Correção sysNAND): falha")

    # Correção sysNAND (D3-36, D3-41): [NAND original], hosts e system_settings.ini do sd-overlay.
    OVL = conferir.RHPACK / "sd-overlay"
    BASE = {n: (OVL / n).read_text(encoding="utf-8") for n in (
        "bootloader/hekate_ipl.ini", "atmosphere/config/system_settings.ini", "atmosphere/hosts/emummc.txt", "exosphere.ini")}

    def pack_ni(nome, **troca):
        z = Path(t) / nome
        arqs = dict(BASE)
        for k, v in troca.items():
            arqs[k.replace("__", "/").replace("_ponto_", ".")] = v
        with zipfile.ZipFile(z, "w") as f:
            for n, c in arqs.items():
                if c is not None:
                    f.writestr(n, c)
        return conferir.Pack(z)
    INI, HO, SS = BASE["bootloader/hekate_ipl.ini"], BASE["atmosphere/hosts/emummc.txt"], BASE["atmosphere/config/system_settings.ini"]
    confere(falha(conferir.nintendo, pack_ni("n1.zip")) == "", "Nintendo: o sd-overlay passa")
    confere("[NAND original] diferente" in falha(conferir.nintendo, pack_ni("n2.zip", bootloader__hekate_ipl_ponto_ini=INI.replace(
        "stock=1\n", "stock=1\nkip1=atmosphere/kips/hoc.kip\n", 1))), "[NAND original] com kip1: falha")
    confere("[NAND original] diferente" in falha(conferir.nintendo, pack_ni("n3.zip", bootloader__hekate_ipl_ponto_ini=INI.replace(
        "emummc_force_disable=1\n", "", 1))), "[NAND original] sem emummc_force_disable: falha")
    confere("sem [NAND original]" in falha(conferir.nintendo, pack_ni("n4.zip", bootloader__hekate_ipl_ponto_ini=INI.replace(
        "[NAND original]", "[NAND]"))), "sem [NAND original]: falha")
    confere("95.216.149.205" in falha(conferir.nintendo, pack_ni("n5.zip", atmosphere__hosts__emummc_ponto_txt=HO.replace(
        "95.216.149.205", "157.230.80.146"))), "teste de conexão com o IP antigo: falha")
    linhas = HO.splitlines(keepends=True)
    teste = [l for l in linhas if l.startswith("95.")]
    confere("não vai para" in falha(conferir.nintendo, pack_ni("n6.zip", atmosphere__hosts__emummc_ponto_txt="".join(
        teste + [l for l in linhas if l not in teste]))), "teste de conexão antes do *nintendowifi.net (perde): falha")
    confere("nintendo.com.br" in falha(conferir.nintendo, pack_ni("n7.zip", atmosphere__hosts__emummc_ponto_txt=HO.replace(
        "127.0.0.1 *nintendo.com.br\n", ""))), "domínio faltando: falha")
    confere("github.com" in falha(conferir.nintendo, pack_ni("n8.zip", atmosphere__hosts__emummc_ponto_txt=HO + "127.0.0.1 *github.com\n")),
            "GitHub bloqueado por engano: falha")
    confere("sysmmc.txt" in falha(conferir.nintendo, pack_ni("n9.zip", atmosphere__hosts__sysmmc_ponto_txt=HO)),
            "atmosphere/hosts/sysmmc.txt no zip: falha")
    confere("default.txt" in falha(conferir.nintendo, pack_ni("n10.zip", atmosphere__hosts__default_ponto_txt="# x\n")),
            "atmosphere/hosts/default.txt no zip: falha")
    confere("system_settings.ini diferente" in falha(conferir.nintendo, pack_ni("n11.zip", atmosphere__config__system_settings_ponto_ini=SS.replace(
        "upload_enabled = u8!0x0", "upload_enabled = u8!0x1"))), "relatórios de erro ligados: falha")
    confere("system_settings.ini diferente" in falha(conferir.nintendo, pack_ni("n12.zip", atmosphere__config__system_settings_ponto_ini=SS + "[ns.notification]\nenable_auto_update = u8!0x0\n")),
            "nome que não é do template: falha")
    confere("system_settings.ini diferente" in falha(conferir.nintendo, pack_ni("n13.zip", atmosphere__config__system_settings_ponto_ini=SS.replace(
        "enable_dns_mitm = u8!0x1", "enable_dns_mitm = u8!0x0"))), "DNS MITM desligado: falha")
    confere("PRODINFO" in falha(conferir.nintendo, pack_ni("n14.zip", exosphere_ponto_ini=BASE["exosphere.ini"].replace(
        "blank_prodinfo_sysmmc=0", "blank_prodinfo_sysmmc=1"))), "blank_prodinfo_sysmmc=1: falha")
    pr = conferir.hosts_dns("127.0.0.1 *nintendowifi.net\n95.216.149.205 *conntest.nintendowifi.net\n")
    confere(conferir.resolve(pr, "conntest.nintendowifi.net") == "95.216.149.205"
            and conferir.resolve(pr, "x.nintendowifi.net") == "127.0.0.1" and conferir.resolve(pr, "github.com") is None,
            "resolve(): vale a última linha que casa, como o dns_mitm")

print(f"\n{'FALHOU' if falhas else 'Tudo certo'}: {len(falhas)} falha(s)")
sys.exit(1 if falhas else 0)
