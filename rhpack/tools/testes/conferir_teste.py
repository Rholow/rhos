#!/usr/bin/env python3
"""Testa a parte nova do tools/conferir.py: chave escrita em log e os forwarders nos zips (C11-4, C11-6).
Nada de chave de verdade: os valores são de mentira, feitos aqui."""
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

print(f"\n{'FALHOU' if falhas else 'Tudo certo'}: {len(falhas)} falha(s)")
sys.exit(1 if falhas else 0)
