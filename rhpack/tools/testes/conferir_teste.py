#!/usr/bin/env python3
"""Testa a parte nova do tools/conferir.py: chave escrita em log e os forwarders nos zips (C11-4, C11-6).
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

# Forwarders nos zips
apps = conferir.apps_forwarders()


def nsp(semente):
    nomes = [f"{semente}a.nca", f"{semente}b.nca", f"{semente}c.cnmt.nca"]
    tab = b"".join(n.encode() + b"\0" for n in nomes)
    tab += b"\0" * (-len(tab) % 0x20)
    return b"PFS0" + struct.pack("<III", 3, len(tab), 0) + b"\0" * (0x18 * 3) + tab + semente.encode() * 50


with tempfile.TemporaryDirectory() as t:
    def zipar(nome, extra=None, tirar=None):
        z = Path(t) / nome
        with zipfile.ZipFile(z, "w") as f:
            for a in apps.values():
                if a["arquivo"] != tirar:
                    f.writestr("rhpack/instalar/" + a["arquivo"], nsp(a["npdm"]))
            for k, v in (extra or {}).items():
                f.writestr(k, v)
        return conferir.Pack(z)

    p, m = zipar("a.zip"), zipar("b.zip")
    conferir.LOGS.clear()
    confere(falha(conferir.forwarders_zips, p, m) == "", "os 5 nos dois zips, sem log: passa")
    conferir.LOGS["Gerar forwarders"] = "\n".join(
        f"{TS}[forwarders]   pronto: {a['arquivo']} [{a['tid']}] ({len(nsp(a['npdm']))} bytes, "
        f"sha256 {hashlib.sha256(nsp(a['npdm'])).hexdigest()})" for a in apps.values())
    confere(falha(conferir.forwarders_zips, p, m) == "", "com o log do hactool: passa")
    conferir.LOGS["Gerar forwarders"] = conferir.LOGS["Gerar forwarders"].replace("0552484C45000000", "0552484C45000001")
    confere("Title ID" in falha(conferir.forwarders_zips, p, m), "Title ID diferente no log: falha")
    conferir.LOGS.clear()
    confere("esperado" in falha(conferir.forwarders_zips, zipar("c.zip", tirar="Moonlight.nsp"), m), "faltando um: falha")
    confere("fora do lugar" in falha(conferir.forwarders_zips, zipar("d.zip", {"switch/jogo.nsp": "x"}), m),
            ".nsp fora de rhpack/instalar: falha")

    # Cache dos forwarders (D3-5): gerados neste run, a conferência grava o origem.json; do cache, lê o log do run que
    # os gerou (ou, se ele não existe mais, o que foi gravado).
    log_bom = "\n".join(
        f"{TS}[forwarders]   pronto: {a['arquivo']} [{a['tid']}] ({len(nsp(a['npdm']))} bytes, "
        f"sha256 {hashlib.sha256(nsp(a['npdm'])).hexdigest()})" for a in apps.values())
    origem = Path(t) / "fwd" / "origem.json"
    conferir.FWD_ORIGEM, conferir.RUN_ATUAL = origem, "111"
    conferir.LOGS["Forwarders / Gerar forwarders (todos)"] = log_bom
    confere(falha(conferir.forwarders_zips, p, m) == "" and origem.is_file(), "gerados neste run: passa e grava o origem.json")
    gravado = json.loads(origem.read_text())
    confere(gravado["run"] == "111" and len(gravado["prontos"]) == 5, "origem.json com o run e os 5")
    conferir.LOGS.clear()
    conferir.LOGS["O que fazer"] = "nada"   # run com cache: o job dos forwarders nem roda
    original, pedidos = conferir.ler_logs, []

    def logs_falsos(run, destino=None, filtro=None, tentativas=8):
        pedidos.append(run)
        if FALSO["fora"]:
            raise conferir.LogIndisponivel("HTTP 410")
        return {"Forwarders / Gerar forwarders (todos)": FALSO["log"]}
    FALSO = {"fora": False, "log": log_bom}
    conferir.ler_logs = logs_falsos
    try:
        r = falha(conferir.forwarders_zips, p, m)
        confere(r == "" and pedidos == ["111"], "do cache: liga pelo log do run que os gerou")
        FALSO["log"] = log_bom.replace("0552484C4D000000", "0552484C4D000001")
        confere("não bate" in falha(conferir.forwarders_zips, p, m), "do cache, log do run diferente do origem.json: falha")
        FALSO["fora"] = True
        r = falha(conferir.forwarders_zips, p, m)
        confere(r == "", "do cache, log do run já apagado: vale o origem.json")
        gravado["prontos"]["RH-Emu.nsp"][0] = "0552484C45000009"
        origem.write_text(json.dumps(gravado))
        confere("Title ID" in falha(conferir.forwarders_zips, p, m), "do cache, Title ID errado no origem.json: falha")
    finally:
        conferir.ler_logs = original
        conferir.FWD_ORIGEM, conferir.RUN_ATUAL = None, ""
        conferir.LOGS.clear()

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
