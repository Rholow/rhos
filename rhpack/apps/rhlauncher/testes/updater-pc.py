#!/usr/bin/env python3
"""Cenários do RH Updater no PC (chamado por testes/updater-pc.sh).

Monta um microSD falso e um GitHub falso (servidor-falso.py), roda o motorista
(updater-driver.c compilado) e confere o microSD depois de cada cenário.
Uso: updater-pc.py <motorista> <pasta-de-trabalho> <pasta switch/rh-launcher do sd-overlay>
"""
import json
import os
import shutil
import socket
import subprocess
import sys
import time
import zipfile

MOTORISTA, TRAB = sys.argv[1], sys.argv[2]
UPDATER_INI = os.path.join(sys.argv[3], "updater.ini")
FONTE_INI = os.path.join(sys.argv[3], "fonte-rh.ini")
AQUI = os.path.dirname(os.path.abspath(__file__))
SD = os.path.join(TRAB, "sd")
GH = os.path.join(TRAB, "gh")
falhas = []
ok_n = 0


def rhbt(texto):
    """Payload falso com a marca RHBT em 0x118."""
    b = bytearray(0x200)
    b[0x118:0x11C] = b"RHBT"
    b[0x140:0x140 + len(texto)] = texto.encode()
    return bytes(b)


def fusee(texto):
    return (b"FUSEE " + texto.encode()).ljust(0x200, b"\0")


def zip_bytes(arquivos):
    caminho = os.path.join(TRAB, "z.tmp")
    with zipfile.ZipFile(caminho, "w", zipfile.ZIP_DEFLATED) as z:
        for nome, dados in arquivos.items():
            z.writestr(nome, dados)
    dados = open(caminho, "rb").read()
    os.remove(caminho)
    return dados


RELEASES = {}


def release(repo, tag, data, assets, body="", pre=False):
    pasta = os.path.join(GH, "assets", repo.replace("/", "__"), tag)
    os.makedirs(pasta, exist_ok=True)
    for nome, dados in assets.items():
        with open(os.path.join(pasta, nome), "wb") as f:
            f.write(dados if isinstance(dados, bytes) else dados.encode())
    RELEASES.setdefault(repo, [])
    RELEASES[repo] = [r for r in RELEASES[repo] if r["tag_name"] != tag]
    RELEASES[repo].append({"tag_name": tag, "published_at": data, "body": body, "prerelease": pre,
                           "assets": list(assets)})


EXTRA = {"privados": [], "limite": [], "digest_errado": []}


def gravar_estado():
    with open(os.path.join(GH, "releases.json"), "w", encoding="utf-8") as f:
        json.dump({"repos": RELEASES, **EXTRA}, f, ensure_ascii=False)


def sd(rel):
    return os.path.join(SD, rel)


OVERRIDE_DONO = ("[hbl_config]\nprogram_id_0=0100ABCD00000000\noverride_key_0=!R\nprogram_id_1=010000000000100D\n"
                 "override_key_1=!R\noverride_any_app=true\noverride_any_app_key=ZR\n")


def escrever_sd(rel, dados):
    os.makedirs(os.path.dirname(sd(rel)) or SD, exist_ok=True)
    with open(sd(rel), "wb") as f:
        f.write(dados if isinstance(dados, bytes) else dados.encode())


def ler_sd(rel):
    try:
        return open(sd(rel), "rb").read()
    except OSError:
        return None


def confere(cond, txt):
    global ok_n
    if cond:
        ok_n += 1
        print(f"  ok   {txt}")
    else:
        falhas.append(txt)
        print(f"  FALHA {txt}")


VERSOES_VELHAS = {
    "Atmosphère": "1.12.2", "Horizon OC": "2.6.1", "RH Boot": "0.1.0", "Hekate oficial": "v6.5.5",
    "RH Launcher": "0.1.0", "RH Transfer": "0.1.0", "DBI": "860", "MissionControl": "v0.12.0",
    "Ultrahand": "v2.6.4", "sys-ftpd-light": "1.0.4", "NXThemes Installer": "v3.0.0",
}


def versoes(v, preparado=0):
    linhas = ["[versoes]"] + [f"{k}={t}" for k, t in v.items()] + ["", "[estado]", f"preparado={preparado}", ""]
    escrever_sd("switch/rh-launcher/versoes.ini", "\n".join(linhas))


def ler_versoes():
    t = (ler_sd("switch/rh-launcher/versoes.ini") or b"").decode()
    out = {}
    for l in t.splitlines():
        if "=" in l and not l.startswith("["):
            k, v = l.split("=", 1)
            out[k.strip()] = v.strip()
    return out


def sd_base(com_updater_ini=True):
    shutil.rmtree(SD, ignore_errors=True)
    os.makedirs(SD)
    escrever_sd("payload.bin", rhbt("RH Boot 0.1.0"))
    escrever_sd("bootloader/update.bin", rhbt("RH Boot 0.1.0"))
    escrever_sd("atmosphere/reboot_payload.bin", rhbt("RH Boot 0.1.0"))
    escrever_sd("hbmenu.nro", b"RH Launcher 0.1.0")
    escrever_sd("bootloader/hekate_ipl.ini", "[config]\nautoboot=0\n")
    escrever_sd("config/MissionControl/missioncontrol.ini", "meu=1\n")
    escrever_sd("atmosphere/config/override_config.ini", OVERRIDE_DONO)
    escrever_sd("atmosphere/kips/hoc.kip", b"hoc.kip do RH 2.6.1")
    versoes(VERSOES_VELHAS)
    if com_updater_ini:
        shutil.copy(UPDATER_INI, sd("switch/rh-launcher/updater.ini"))
        shutil.copy(FONTE_INI, sd("switch/rh-launcher/fonte-rh.ini"))
    escrever_sd("rhpack/recuperar-oc/hoc.kip", b"hoc.kip do RH 2.6.1")
    escrever_sd("switch/rh-launcher/sysnand_fw.txt",
                "[nand_original]\nversao=20.1.0\npkg1=20250101\nrhboot_suporta=1\nrhboot_pkg1_max=20260930\n")


def gh_base():
    shutil.rmtree(GH, ignore_errors=True)
    os.makedirs(GH)
    RELEASES.clear()
    for k in EXTRA:
        EXTRA[k] = []
    release("Rholow/rhos", "v0.2.0", "2026-12-10T00:00:00Z", {
        "RH-Boot.zip": zip_bytes({"payload.bin": rhbt("RH Boot 0.2.0"),
                                  "bootloader/update.bin": rhbt("RH Boot 0.2.0"),
                                  "atmosphere/reboot_payload.bin": rhbt("RH Boot 0.2.0"),
                                  "bootloader/sys/nyx.bin": b"nyx RH 0.2.0"}),
        "RH-Launcher.nro": b"RH Launcher 0.2.0",
        "rh-transfer.nro": b"RH Transfer 0.2.0",
        "hoc.kip": b"hoc.kip do RH 2.6.2",
        "rh-aprovados.ini": "[aprovados]\nAtmosphère=1.12.3\nHorizon OC=2.6.2\n\n[rh_boot]\npkg1_max=20260930\n",
    })
    ams = lambda tag: {"atmosphere/package3": f"package3 {tag}", "atmosphere/stratosphere.romfs": f"romfs {tag}",
                       "hbmenu.nro": f"hbmenu oficial {tag}", "atmosphere/reboot_payload.bin": fusee(tag),
                       "switch/daybreak.nro": f"daybreak {tag}",
                       "atmosphere/config_templates/system_settings.ini": "x=1\n",
                       "atmosphere/config/override_config.ini": "[hbl_config]\noverride_any_app=false\n"}
    release("Atmosphere-NX/Atmosphere", "1.12.2", "2026-09-01T00:00:00Z",
            {"atmosphere-1.12.2-master+hbl+hbmenu.zip": zip_bytes(ams("1.12.2"))},
            body="1.12.2 is Atmosphère's ...\nBasic support was added for 20.5.0.\n")
    release("Atmosphere-NX/Atmosphere", "1.12.3", "2026-11-01T00:00:00Z",
            {"atmosphere-1.12.3-master+hbl+hbmenu.zip": zip_bytes(ams("1.12.3"))},
            body="1.12.3 is Atmosphère's ...\nBasic support was added for 21.0.0.\n")
    release("Atmosphere-NX/Atmosphere", "1.13.0", "2026-12-01T00:00:00Z",
            {"atmosphere-1.13.0-pre.zip": zip_bytes(ams("1.13.0"))},
            body="Support was added for 22.0.0.\n", pre=True)
    release("Horizon-OC/Horizon-OC", "2.6.2", "2026-11-05T00:00:00Z", {"dist.zip": zip_bytes({
        "atmosphere/exosphere.bin": b"exosphere hoc 2.6.2", "atmosphere/kips/hoc.kip": b"hoc.kip oficial",
        "payload.bin": b"payload do hoc (nao RH)", "bootloader/update.bin": b"x", "bootloader/sys/nyx.bin": b"x",
        "switch/.overlays/hoc.ovl": b"hoc.ovl 2.6.2", "config/horizon-oc/config.ini": "padrao=1\n",
        "config/horizon-oc/kip/x.kip": b"x"})})
    release("CTCaer/hekate", "v6.5.6", "2026-10-01T00:00:00Z", {"hekate_ctcaer_6.5.6_Nyx_1.9.5.zip": zip_bytes({
        "hekate_ctcaer_6.5.6.bin": b"HEKATE OFICIAL 6.5.6", "bootloader/update.bin": b"hekate oficial",
        "bootloader/sys/nyx.bin": b"nyx oficial", "bootloader/res/icon.bmp": b"bmp"})})
    release("rashevskyv/DBIPatcher", "864", "2026-10-02T00:00:00Z",
            {"DBI.nro": b"DBI 864", "translation_ptbr.bin": b"traducao 864"})
    release("ndeadly/MissionControl", "v0.13.0", "2026-10-03T00:00:00Z", {"MissionControl-0.13.0-master.zip": zip_bytes({
        "atmosphere/contents/010000000000bd00/exefs.nsp": b"mc 0.13.0",
        "config/MissionControl/missioncontrol.ini": "padrao=1\n", "README.md": "leia"})})
    release("ppkantorski/Ultrahand-Overlay", "v2.6.5", "2026-10-04T00:00:00Z", {"sdout.zip": zip_bytes({
        "switch/.overlays/ovlmenu.ovl": b"ultrahand 2.6.5",
        "atmosphere/contents/420000000007E51A/exefs.nsp": b"ovlloader"})})
    release("cathery/sys-ftpd", "1.0.5", "2026-10-05T00:00:00Z", {"sys-ftpd-1.0.5.zip": zip_bytes({
        "atmosphere/contents/420000000000000E/exefs.nsp": b"ftpd 1.0.5",
        "atmosphere/contents/420000000000000E/flags/boot2.flag": b""})})
    release("exelix11/SwitchThemeInjector", "v3.1.0", "2026-10-06T00:00:00Z",
            {"NXThemesInstaller.nro": b"NXThemes 3.1.0"})
    gravar_estado()


def porta_livre():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


PORTA = porta_livre()
REINICIO = os.path.join(TRAB, "reiniciou")
FW_INST = os.path.join(TRAB, "fw-instalado")


def rodar(*cmds, **amb):
    for m in (REINICIO, FW_INST):
        if os.path.exists(m):
            os.remove(m)
    env = dict(os.environ)
    env.update({"RHL_SD": SD, "RHL_API": f"http://127.0.0.1:{PORTA}", "RHL_REINICIO": REINICIO,
                "RHL_FW_INSTALADO": FW_INST, "RHL_UPDATER_INI_PADRAO": UPDATER_INI, "RHL_FONTE_RH_PADRAO": FONTE_INI,
                "NO_PROXY": "127.0.0.1,localhost", "no_proxy": "127.0.0.1,localhost",
                "RHL_FW": "20.1.0", "RHL_EMUNAND": "1", "RHL_BATERIA": "80", "RHL_CARREGADOR": "0"})
    env.update({k: str(v) for k, v in amb.items()})
    r = subprocess.run([MOTORISTA, *cmds], env=env, capture_output=True, text=True, timeout=180)
    if r.returncode != 0:
        print(r.stdout, r.stderr)
    return r.stdout


def pedidos(repo):
    """Quantas vezes o RH Updater perguntou por este repositório à API (zera a conta)."""
    p = os.path.join(GH, "pedidos.txt")
    n = open(p, encoding="utf-8").read().count(f"/repos/{repo}/") if os.path.exists(p) else 0
    if os.path.exists(p):
        os.remove(p)
    return n


def fonte(texto):
    escrever_sd("switch/rh-launcher/fonte-rh.ini", f"[fonte]\nrepositorio={texto}\n")


PARTES_RH = ["RH Boot", "RH Launcher", "RH Transfer"]      # as que o GitHub falso publica
OS_CINCO = PARTES_RH + ["RH Setup", "RH-Emu"]


def linha(saida, nome):
    ultima = None
    for l in saida.splitlines():
        p = l.split("|")
        if p[0] == "linha" and p[1] == nome:
            ultima = p
    return ultima


def campo(saida, tipo):
    ultima = None
    for l in saida.splitlines():
        p = l.split("|")
        if p[0] == tipo:
            ultima = p
    return ultima


servidor = subprocess.Popen([sys.executable, "-I", os.path.join(AQUI, "servidor-falso.py"), GH, str(PORTA)])
try:
    gh_base()
    for _ in range(50):
        try:
            socket.create_connection(("127.0.0.1", PORTA), timeout=0.2).close()
            break
        except OSError:
            time.sleep(0.1)

    print("1. Ver versões (sem updater.ini no microSD: cria com a cópia embutida)")
    sd_base(com_updater_ini=False)
    s = rodar("estado", "aba", "estado")
    confere(os.path.exists(sd("switch/rh-launcher/updater.ini")), "updater.ini recriado")
    confere(ler_sd("switch/rh-launcher/fonte-rh.ini") == open(FONTE_INI, "rb").read(), "fonte-rh.ini recriado")
    n = pedidos("Rholow/rhos")
    confere(n == 1, f"a release do RH Pack é pedida uma vez só ({n})")
    confere(linha(s, "RH Boot") and linha(s, "RH Boot")[3] == "0.1.0", "mostra a versão instalada do RH Boot")
    for nome, est, nova in [("Atmosphère", "NOVA", "1.12.3"), ("Horizon OC", "NOVA", "2.6.2"),
                            ("RH Boot", "NOVA", "v0.2.0"), ("Hekate oficial", "NOVA", "v6.5.6"),
                            ("NXThemes Installer", "NOVA", "v3.1.0"), ("DBI", "NOVA", "864")]:
        l = linha(s, nome)
        confere(l and l[2] == est and l[4] == nova, f"{nome}: {est} {nova} (veio {l and l[2:5]})")
    confere(campo(s, "novas")[1] == "11", f"11 atualizações (veio {campo(s, 'novas')[1]})")
    confere("pre" not in (linha(s, "Atmosphère") or [""] * 5)[4], "Atmosphère ignora a pre-release 1.13.0")

    print("2. Atualizar um app pequeno (NXThemes Installer)")
    s = rodar("procurar", "item:NXThemes Installer", "estado")
    confere(ler_sd("switch/NXThemesInstaller.nro") == b"NXThemes 3.1.0", "NXThemesInstaller.nro novo")
    confere(ler_versoes().get("NXThemes Installer") == "v3.1.0", "versoes.ini atualizado")
    confere(not os.path.exists(REINICIO), "não reinicia (app sem reiniciar=1)")
    confere(not os.path.exists(sd("switch/rh-launcher/tmp")), "tmp/ apagado")

    print("3. Atualizar tudo")
    s = rodar("procurar", "tudo", "sim", "estado")
    confere(os.path.exists(REINICIO), "reiniciou no RH Boot no fim")
    confere(ler_sd("payload.bin") == rhbt("RH Boot 0.2.0"), "payload.bin = RH Boot novo (do RH)")
    confere(ler_sd("bootloader/update.bin") == rhbt("RH Boot 0.2.0"), "update.bin = RH Boot novo")
    confere(ler_sd("atmosphere/reboot_payload.bin") == rhbt("RH Boot 0.2.0"),
            "reboot_payload.bin = RH Boot (não o fusee do Atmosphère)")
    confere(ler_sd("bootloader/payloads/hekate_oficial.bin") == b"HEKATE OFICIAL 6.5.6",
            "hekate oficial só em bootloader/payloads/hekate_oficial.bin")
    confere(ler_sd("bootloader/sys/nyx.bin") == b"nyx RH 0.2.0", "nyx.bin do RH (não o oficial)")
    confere(ler_sd("hbmenu.nro") == b"RH Launcher 0.2.0", "hbmenu.nro = RH Launcher novo (não o hbmenu oficial)")
    confere(ler_sd("atmosphere/package3") == b"package3 1.12.3", "Atmosphère 1.12.3 (aprovado)")
    confere(ler_sd("atmosphere/kips/hoc.kip") == b"hoc.kip do RH 2.6.2", "hoc.kip vem da release do RH")
    confere(ler_sd("rhpack/recuperar-oc/hoc.kip") == b"hoc.kip do RH 2.6.2", "e a cópia de recuperação também muda")
    confere(ler_sd("atmosphere/exosphere.bin") == b"exosphere hoc 2.6.2", "exosphere.bin do Horizon OC")
    confere(ler_sd("config/MissionControl/missioncontrol.ini") == b"meu=1\n", "configuração existente preservada")
    confere(ler_sd("atmosphere/config/override_config.ini") == OVERRIDE_DONO.encode(),
            "override_config.ini do dono não é trocado (preservar=atmosphere/config/*)")
    confere(ler_sd("config/horizon-oc/config.ini") == b"padrao=1\n", "configuração nova é criada")
    confere(ler_sd("config/horizon-oc/kip/x.kip") is None, "excluir= do Horizon OC respeitado")
    confere(ler_sd("atmosphere/contents/420000000000000E/flags/boot2.flag") is None, "boot2.flag do ftpd fora")
    confere(ler_sd("switch/DBI/translation.bin") == b"traducao 864", "DBI: translation_ptbr.bin -> translation.bin")
    # D3-32: cada .nro gravado pelo RH Updater também vai para a cópia em switch/MeusApps/
    confere(ler_sd("switch/MeusApps/DBI.nro") == b"DBI 864" == ler_sd("switch/DBI/DBI.nro"),
            "MeusApps: cópia do DBI trocada junto com o original")
    confere(ler_sd("switch/MeusApps/RH-Launcher.nro") == b"RH Launcher 0.2.0",
            "MeusApps: cópia do RH Launcher (hbmenu.nro) trocada junto")
    confere(ler_sd("switch/MeusApps/DBI.nro.rhtmp") is None, "MeusApps: sem .rhtmp no fim")
    confere(ler_sd("bootloader/hekate_ipl.ini") == b"[config]\nautoboot=0\n", "hekate_ipl.ini intacto")
    confere(ler_sd("README.md") is None, "README.md não é copiado")
    v = ler_versoes()
    confere(v.get("Atmosphère") == "1.12.3" and v.get("RH Boot") == "v0.2.0" and v.get("Ultrahand") == "v2.6.5",
            "versoes.ini com as versões novas")
    confere(not os.path.exists(sd("switch/rh-launcher/tmp")), "tmp/ apagado")
    s = rodar("procurar", "estado")
    confere(campo(s, "novas")[1] == "0", "depois: tudo em dia")

    print("4. Recusas: item de chaves no updater.ini e zip com chaves")
    with open(sd("switch/rh-launcher/updater.ini"), "a", encoding="utf-8") as f:
        f.write("\n[Lockpick]\nrepositorio=shchmue/Lockpick_RCM\narquivo=Lockpick_RCM.bin\n")
        f.write("\n[Chaves]\nrepositorio=alguem/coisas\narquivo=prod.keys\n")
    release("ndeadly/MissionControl", "v0.14.0", "2026-12-01T00:00:00Z", {"MissionControl-0.14.0-master.zip": zip_bytes({
        "atmosphere/contents/010000000000bd00/exefs.nsp": b"mc 0.14.0", "switch/prod.keys": b"chaves"})})
    gravar_estado()
    s = rodar("procurar", "item:MissionControl", "estado")
    confere(linha(s, "Lockpick")[2] == "RECUSADO", "item Lockpick_RCM recusado")
    confere(linha(s, "Chaves")[2] == "RECUSADO", "item prod.keys recusado")
    confere(linha(s, "MissionControl")[2] == "ERRO", "zip com prod.keys: erro")
    confere(ler_sd("switch/prod.keys") is None, "prod.keys não foi gravado")
    confere(ler_sd("atmosphere/contents/010000000000bd00/exefs.nsp") == b"mc 0.13.0", "nada do zip foi instalado")

    print("5. RH Boot sem a marca RHBT não entra")
    release("Rholow/rhos", "v0.3.0", "2026-12-15T00:00:00Z", {
        "RH-Boot.zip": zip_bytes({"payload.bin": b"HEKATE OFICIAL disfarcado"}),
        "RH-Launcher.nro": b"RH Launcher 0.3.0", "rh-transfer.nro": b"RH Transfer 0.3.0",
        "hoc.kip": b"hoc.kip do RH 2.6.2",
        "rh-aprovados.ini": "[aprovados]\nAtmosphère=1.12.3\nHorizon OC=2.6.2\n[rh_boot]\npkg1_max=20260930\n"})
    gravar_estado()
    s = rodar("procurar", "item:RH Boot", "estado")
    confere(linha(s, "RH Boot")[2] == "ERRO" and "RHBT" in linha(s, "RH Boot")[5], "RH Boot sem RHBT: erro")
    confere(ler_sd("payload.bin") == rhbt("RH Boot 0.2.0"), "payload.bin continua o RH Boot")

    print("6. Arquivo em uso: fica .rhnovo e troca depois do reinício")
    if os.path.exists(sd("switch/rh-transfer/rh-transfer.nro")):
        os.remove(sd("switch/rh-transfer/rh-transfer.nro"))
    os.makedirs(sd("switch/rh-transfer/rh-transfer.nro/ocupado"), exist_ok=True)   # rename falha: "em uso"
    s = rodar("procurar", "item:RH Transfer", "estado")
    confere(ler_sd("switch/rh-transfer/rh-transfer.nro.rhnovo") == b"RH Transfer 0.3.0", ".rhnovo gravado")
    confere(b"rh-transfer.nro" in (ler_sd("switch/rh-launcher/pendentes.ini") or b""), "pendentes.ini anotado")
    confere(os.path.exists(REINICIO), "reinicia por causa do arquivo pendente")
    shutil.rmtree(sd("switch/rh-transfer/rh-transfer.nro"))
    rodar("estado")
    confere(ler_sd("switch/rh-transfer/rh-transfer.nro") == b"RH Transfer 0.3.0", "trocado na abertura seguinte")
    confere(ler_sd("switch/rh-launcher/pendentes.ini") is None, "pendentes.ini apagado")
    confere(ler_sd("switch/MeusApps/RH-Transfer.nro") == b"RH Transfer 0.3.0",
            "MeusApps: cópia trocada quando o pendente é trocado (D3-32)")

    print("7. SHA-256 errado")
    EXTRA["digest_errado"] = ["NXThemesInstaller.nro"]
    release("exelix11/SwitchThemeInjector", "v3.2.0", "2026-12-02T00:00:00Z",
            {"NXThemesInstaller.nro": b"NXThemes 3.2.0"})
    gravar_estado()
    s = rodar("procurar", "item:NXThemes Installer", "estado")
    confere(linha(s, "NXThemes Installer")[2] == "ERRO", "SHA-256 diferente: erro")
    confere(ler_sd("switch/NXThemesInstaller.nro") == b"NXThemes 3.1.0", "arquivo antigo mantido")
    EXTRA["digest_errado"] = []
    gravar_estado()

    print("8. Bateria baixa pede o carregador")
    s = rodar("procurar", "item:NXThemes Installer", "estado", "carregador=1", "esperar", "estado",
              RHL_BATERIA=20)
    confere(campo(s, "carregador") is not None, "com 20% abre a janela do carregador")
    confere(ler_sd("switch/NXThemesInstaller.nro") == b"NXThemes 3.2.0", "com o carregador ligado, continua")

    print("9. Atmosphère: firmware que as notas não confirmam")
    gh_base()
    sd_base()
    s = rodar("procurar", "tudo", "sim", "estado", RHL_FW="22.0.0")
    confere(linha(s, "Atmosphère")[2] == "AVISO_FW", "Atmosphère: aviso de firmware")
    confere(linha(s, "Horizon OC")[2] == "AVISO_FW", "Horizon OC segue o Atmosphère (grupo)")
    confere(ler_sd("atmosphere/package3") is None, "Atualizar tudo não instala o Atmosphère")
    confere(ler_sd("payload.bin") == rhbt("RH Boot 0.2.0"), "os outros foram atualizados")
    s = rodar("procurar", "item:Atmosphère", "estado", "nao", RHL_FW="22.0.0")
    d = campo(s, "dlg")
    confere(d[1] == "PERGUNTA" and d[4] == "Atualizar mesmo assim" and d[5] == "1",
            f"Atualizar pergunta, com Voltar marcado ({d[1:]})")
    confere(ler_sd("atmosphere/package3") is None, "Voltar não instala")
    s = rodar("procurar", "item:Atmosphère", "sim", "estado", RHL_FW="22.0.0")
    confere(ler_sd("atmosphere/package3") == b"package3 1.12.3" and
            ler_sd("atmosphere/kips/hoc.kip") == b"hoc.kip do RH 2.6.2",
            "Atualizar mesmo assim: Atmosphère e Horizon OC juntos")

    print("10. Releases do RH Pack fora do alcance do console (repositório privado)")
    BASE_V01 = {**VERSOES_VELHAS, "Atmosphère": "1.12.3", "Horizon OC": "2.6.2"}   # o que o zip instala
    gh_base()
    sd_base()
    versoes(BASE_V01)
    EXTRA["privados"] = ["Rholow/rhos"]
    gravar_estado()
    pedidos("Rholow/rhos")
    s = rodar("procurar", "estado")
    for nome in OS_CINCO:
        l = linha(s, nome)
        confere(l[2] == "PELO_ZIP" and l[5] == "Atualize pelo zip da release", f"{nome}: pelo zip ({l[2:]})")
    for nome, ver in [("Atmosphère", "1.12.3"), ("Horizon OC", "2.6.2")]:
        l = linha(s, nome)
        confere(l[2] == "EM_DIA" and l[3] == ver, f"{nome} {ver}: em dia, com a versão certa ({l[2:]})")
    confere(pedidos("Rholow/rhos") == 1, "um pedido só ao repositório do RH Pack")
    confere(linha(s, "NXThemes Installer")[2] == "NOVA", "os outros programas atualizam normal")
    s = rodar("procurar", "item:RH Boot", "estado")
    d = campo(s, "dlg")
    confere(d[1] == "AVISO" and "microSD.zip" in d[3] and "fonte-rh.ini" in d[3], "A no RH Boot explica o zip")
    s = rodar("procurar", "tudo", "sim", "estado")
    confere(ler_sd("payload.bin") == rhbt("RH Boot 0.1.0") and ler_sd("atmosphere/package3") is None,
            "Atualizar tudo não mexe no RH Boot nem no Atmosphère")
    s = rodar("procurar", "fw", "estado")
    confere("release nova do RH Pack" in campo(s, "dlg")[3], "Preparar manda conferir o RH Pack antes")
    confere("preparado=1" not in (ler_sd("switch/rh-launcher/versoes.ini") or b"").decode(), "e não marca como pronto")
    # O GitHub falso não tem todos os repositórios do updater.ini: tira os que dariam erro por isso.
    partes = ler_sd("switch/rh-launcher/updater.ini").decode().split("\n[")
    partes = partes[:1] + [p for p in partes[1:] if "repositorio=" not in p or
                           any(f"repositorio={r}\n" in p + "\n" for r in RELEASES)]
    escrever_sd("switch/rh-launcher/updater.ini", "\n[".join(partes))
    s = rodar("procurar", "estado")
    confere(campo(s, "resumo")[1].startswith("Tudo em dia; o que é do RH Pack"), f"resumo ({campo(s, 'resumo')[1]})")

    print("    Saiu um Atmosphère que o Horizon OC instalado não aceita")
    release("Atmosphere-NX/Atmosphere", "1.13.0", "2026-12-20T00:00:00Z", {"atmosphere-1.13.0-master.zip": b"zip"},
            body="Support was added for 22.0.0.\n")
    gravar_estado()
    s = rodar("procurar", "item:Atmosphère", "estado")
    l, h = linha(s, "Atmosphère"), linha(s, "Horizon OC")
    confere(l[2:5] == ["TRAVADO", "1.12.3", "1.13.0"] and "Horizon OC 2.6.2" in l[5], f"Atmosphère travado, com o motivo ({l[2:]})")
    confere(h[2:4] == ["EM_DIA", "2.6.2"], f"Horizon OC 2.6.2 em dia ({h[2:]})")
    d = campo(s, "dlg")
    confere(d[1] == "AVISO" and "1.13.0" in d[3] and "zip da release" in d[3], "A mostra o motivo inteiro")
    EXTRA["privados"] = []
    gravar_estado()
    s = rodar("procurar", "estado")
    confere(linha(s, "Atmosphère")[2] == "TRAVADO", "com a release visível e sem aprovar a 1.13.0: travado também")
    versoes({**VERSOES_VELHAS, "Atmosphère": "1.12.3"})
    s = rodar("procurar", "estado")
    confere(linha(s, "Horizon OC")[2] == "NOVA" and linha(s, "Atmosphère")[2] == "TRAVADO",
            f"o Atmosphère já certo não segura o Horizon OC 2.6.1 -> 2.6.2 ({linha(s, 'Horizon OC')[2:]})")
    versoes(VERSOES_VELHAS)
    s = rodar("procurar", "estado")
    confere(linha(s, "Atmosphère")[2] == "NOVA" and linha(s, "Atmosphère")[4] == "1.12.3",
            "1.12.2: atualiza para a aprovada (1.12.3), não para a 1.13.0")

    print("    Limite de pedidos do GitHub (403) não é \"pelo zip\"")
    gh_base()
    versoes(BASE_V01)
    EXTRA["limite"] = ["Rholow/rhos"]
    gravar_estado()
    s = rodar("procurar", "fw", "estado")
    l = linha(s, "RH Boot")
    confere(l[2] == "ERRO" and "Limite de pedidos" in l[5], f"RH Boot: erro de limite ({l[2:]})")
    confere(linha(s, "Atmosphère")[2] == "EM_DIA", "Atmosphère na versão mais nova: em dia")
    confere(campo(s, "dlg")[1] == "NENHUM" and campo(s, "fw")[1] == "IGUAL" and
            "preparado=1" not in ler_sd("switch/rh-launcher/versoes.ini").decode(),
            "Preparar não diz que está tudo na versão mais nova")
    confere("com erro" in campo(s, "resumo")[1], f"resumo avisa dos erros ({campo(s, 'resumo')[1]})")

    print("    fonte-rh.ini: outro repositório, só de releases")
    gh_base()
    sd_base()
    RELEASES["alguem/rh-pack-releases"] = []
    shutil.copytree(os.path.join(GH, "assets", "Rholow__rhos"), os.path.join(GH, "assets", "alguem__rh-pack-releases"))
    RELEASES["alguem/rh-pack-releases"] = [dict(x) for x in RELEASES["Rholow/rhos"]]
    EXTRA["privados"] = ["Rholow/rhos"]
    gravar_estado()
    for texto in ("alguem/rh-pack-releases", "https://github.com/alguem/rh-pack-releases/releases"):
        fonte(texto)
        pedidos("Rholow/rhos")
        s = rodar("procurar", "estado")
        confere(all(linha(s, n)[2] == "NOVA" for n in PARTES_RH + ["Atmosphère", "Horizon OC"]),
                f"repositorio={texto}: partes do RH e versões aprovadas vêm dele")
        confere(pedidos("Rholow/rhos") == 0, "e o Rholow/rhos nem é consultado")
    s = rodar("procurar", "tudo", "sim", "estado")
    confere(ler_sd("payload.bin") == rhbt("RH Boot 0.2.0") and ler_sd("atmosphere/kips/hoc.kip") == b"hoc.kip do RH 2.6.2",
            "Atualizar tudo instala do repositório novo")

    print("    fonte-rh.ini vazio, inválido ou faltando; updater.ini no formato antigo")
    sd_base()
    versoes(BASE_V01)
    for texto in ("", "não é endereço", "so-um-nome", "alguem/prod.keys", "../../x"):
        fonte(texto)
        s = rodar("procurar", "estado")
        confere(linha(s, "RH Boot")[2] == "PELO_ZIP" and linha(s, "Atmosphère")[2] == "EM_DIA",
                f"repositorio=[{texto}]: pelo zip, sem erro")
    os.remove(sd("switch/rh-launcher/fonte-rh.ini"))
    EXTRA["privados"] = []
    gravar_estado()
    ini = ler_sd("switch/rh-launcher/updater.ini").decode()
    ini = ini.replace("aprovados=rh-aprovados.ini", "aprovados=Rholow/rhos:rh-aprovados.ini")
    ini = ini.replace("pacote=RH Boot\n", "pacote=RH Boot\nrepositorio=Rholow/rhos\n")
    ini = ini.replace(";rhpack/recuperar-oc/hoc.kip", "")
    escrever_sd("switch/rh-launcher/updater.ini", ini)
    versoes(VERSOES_VELHAS)
    s = rodar("procurar", "tudo", "sim", "estado")
    confere(ler_sd("payload.bin") == rhbt("RH Boot 0.2.0") and ler_sd("atmosphere/package3") == b"package3 1.12.3",
            "updater.ini antigo e sem fonte-rh.ini: continua funcionando")

    print("11. Firmware da emuNAND (Parte B)")
    gh_base()
    sd_base()
    s = rodar("procurar", "estado", RHL_EMUNAND=0)
    confere(campo(s, "fw")[1] == "SEM_EMUNAND", "na NAND original: só na emuNAND")
    os.remove(sd("switch/rh-launcher/sysnand_fw.txt"))
    s = rodar("estado")
    confere(campo(s, "fw")[1] == "SEM_LEITURA", "sem sysnand_fw.txt: reinicie uma vez")
    # NAND original 21.0.0, Atmosphère instalado 1.12.2 (até 20.5.0): preparar primeiro
    escrever_sd("switch/rh-launcher/sysnand_fw.txt",
                "[nand_original]\nversao=21.0.0\npkg1=20251001\nrhboot_suporta=1\nrhboot_pkg1_max=20260930\n")
    s = rodar("procurar", "estado")
    confere(campo(s, "fw")[1] == "PREPARAR", f"NAND original mais nova: preparar ({campo(s, 'fw')[1]})")
    s = rodar("procurar", "fw", "sim", "estado")
    confere(ler_sd("atmosphere/package3") == b"package3 1.12.3", "preparar atualizou o Atmosphère")
    confere(ler_sd("payload.bin") == rhbt("RH Boot 0.2.0"), "preparar atualizou o RH Boot")
    confere(os.path.exists(REINICIO), "e reiniciou")
    s = rodar("procurar", "estado")
    confere(campo(s, "fw")[1] == "COPIAR", f"agora: Atualizar firmware ({campo(s, 'fw')[1]})")
    s = rodar("procurar", "fw", "sim", "estado")
    confere(b"copiar-firmware" in (ler_sd("switch/rh-launcher/pedido-firmware.ini") or b""), "pedido gravado")
    confere(os.path.exists(REINICIO), "reinicia no RH Boot para copiar")
    # NAND original 22.0.0: ninguém suporta
    escrever_sd("switch/rh-launcher/sysnand_fw.txt",
                "[nand_original]\nversao=22.0.0\npkg1=20261201\nrhboot_suporta=1\nrhboot_pkg1_max=20270101\n")
    s = rodar("procurar", "estado")
    confere(campo(s, "fw")[1] == "ESPERAR", "firmware sem Atmosphère: esperar")
    # package1 desconhecido pelo RH Boot instalado e pela release
    escrever_sd("switch/rh-launcher/sysnand_fw.txt",
                "[nand_original]\nversao=\npkg1=20270301\nrhboot_suporta=0\nrhboot_pkg1_max=20260930\n")
    s = rodar("procurar", "estado")
    confere(campo(s, "fw")[1] == "ESPERAR", "package1 novo demais: esperar o RH Boot")
    # iguais: preparar para a NAND original
    escrever_sd("switch/rh-launcher/sysnand_fw.txt",
                "[nand_original]\nversao=20.1.0\npkg1=20250101\nrhboot_suporta=1\nrhboot_pkg1_max=20260930\n")
    s = rodar("procurar", "estado", "fw", "estado")
    confere(campo(s, "dlg")[1] == "AVISO" and "pelo jeito normal da Nintendo" in campo(s, "dlg")[3],
            "iguais e em dia: mensagem para atualizar a NAND original")
    confere("preparado=1" in (ler_sd("switch/rh-launcher/versoes.ini") or b"").decode(), "preparado=1")
    s = rodar("estado", "aba", "estado")
    confere("Configurações do sistema" in s, "a mensagem aparece de novo ao abrir a aba")

    print("12. Instalar o firmware copiado pelo RH Boot")
    escrever_sd("switch/rh-launcher/firmware/abc.cnmt.nca", b"x" * 100)
    escrever_sd("switch/rh-launcher/firmware/def.nca", b"y" * 100)
    escrever_sd("switch/rh-launcher/firmware.ini",
                "[firmware]\nversao=21.0.0\nemunand_antes=20.1.0\narquivos=2\nbytes=200\n")
    s = rodar("estado", "sim", "estado", "carregador=1", "esperar", "estado")
    confere(campo(s, "iniciar")[1] == "1", "o launcher abre direto na instalação")
    confere(campo(s, "carregador") is not None, "sem carregador: pede o carregador")
    confere(os.path.exists(FW_INST) and open(FW_INST).read().strip() == "21.0.0", "firmware instalado")
    confere(not os.path.exists(sd("switch/rh-launcher/firmware")), "pasta firmware/ apagada")
    confere(os.path.exists(REINICIO), "reinicia no fim")
    escrever_sd("switch/rh-launcher/firmware/abc.cnmt.nca", b"x")
    escrever_sd("switch/rh-launcher/firmware.ini", "[firmware]\nversao=20.1.0\narquivos=1\nbytes=1\n")
    s = rodar("estado")
    confere(campo(s, "iniciar")[1] == "0" and not os.path.exists(sd("switch/rh-launcher/firmware")),
            "cópia da mesma versão da emuNAND: apagada sem perguntar")
    print("13. nuvem.ini, contas, capas, trapaças e patches do RH-Emu nunca são tocados (D3-16, D42-3, D42-11)")
    sd_base()
    gh_base()
    rodar("procurar", "tudo", "sim", "estado")
    escrever_sd("switch/rhemu/nuvem.ini", "identificador=do-dono\nsegredo=do-dono\n")
    escrever_sd("switch/rhemu/nuvem/conta.txt", "conta do dono")
    escrever_sd("switch/rhemu/capas/snes/Jogo do Dono.png", "capa do dono")   # Prompt V (D42-3)
    escrever_sd("switch/rhemu/cheats/snes/Jogo do Dono.cht", "trapaça do dono")   # Prompt 4 (D42-11)
    escrever_sd("switch/rhemu/patches/snes/Jogo do Dono/traducao.bps", "patch do dono")
    release("ndeadly/MissionControl", "v0.15.0", "2026-12-20T00:00:00Z", {"MissionControl-0.15.0-master.zip": zip_bytes({
        "atmosphere/contents/010000000000bd00/exefs.nsp": b"mc 0.15.0", "switch/rhemu/nuvem.ini": b"",
        "switch/rhemu/nuvem/conta.txt": b"de outro", "switch/rhemu/conquistas/conta.txt": b"de outro",
        "switch/rhemu/capas/snes/Jogo do Dono.png": b"de outro", "switch/rhemu/capas/nes/Outro.png": b"de outro",
        "switch/rhemu/cheats/snes/Jogo do Dono.cht": b"de outro", "switch/rhemu/patches/nes/Outro/x.ips": b"de outro"})})
    release("Rholow/rhos", "v0.4.0", "2026-12-21T00:00:00Z", {
        "RH-Boot.zip": zip_bytes({"payload.bin": rhbt("RH Boot 0.4.0"), "bootloader/update.bin": rhbt("RH Boot 0.4.0"),
                                  "atmosphere/reboot_payload.bin": rhbt("RH Boot 0.4.0"),
                                  "switch/rhemu/nuvem.ini": b"identificador=\nsegredo=\n"}),
        "RH-Launcher.nro": b"RH Launcher 0.4.0", "rh-transfer.nro": b"RH Transfer 0.4.0", "hoc.kip": b"hoc.kip do RH 2.6.2",
        "rh-aprovados.ini": "[aprovados]\nAtmosphère=1.12.3\nHorizon OC=2.6.2\n[rh_boot]\npkg1_max=20260930\n"})
    gravar_estado()
    rodar("procurar", "item:MissionControl", "estado")
    s = rodar("procurar", "item:RH Boot", "sim", "estado")
    confere(ler_sd("atmosphere/contents/010000000000bd00/exefs.nsp") == b"mc 0.15.0", "MissionControl atualizou")
    confere(ler_sd("payload.bin") == rhbt("RH Boot 0.4.0"), f"RH Boot atualizou ({linha(s, 'RH Boot')[2:]})")
    confere(ler_sd("switch/rhemu/nuvem.ini") == b"identificador=do-dono\nsegredo=do-dono\n",
            "nuvem.ini do dono igual (nem o de terceiro nem o do RH entram)")
    confere(ler_sd("switch/rhemu/nuvem/conta.txt") == b"conta do dono", "nuvem/conta.txt do dono igual")
    confere(ler_sd("switch/rhemu/conquistas/conta.txt") is None, "conquistas/conta.txt não foi criado")
    confere(ler_sd("switch/rhemu/capas/snes/Jogo do Dono.png") == b"capa do dono", "a capa do dono igual (Prompt V)")
    confere(ler_sd("switch/rhemu/capas/nes/Outro.png") is None, "nenhuma capa de fora entrou em capas/")
    confere(ler_sd("switch/rhemu/cheats/snes/Jogo do Dono.cht") == "trapaça do dono".encode()
            and ler_sd("switch/rhemu/patches/snes/Jogo do Dono/traducao.bps") == b"patch do dono", "trapaça e patch do dono iguais (Prompt 4)")
    confere(ler_sd("switch/rhemu/patches/nes/Outro/x.ips") is None, "nenhum patch de fora entrou em patches/")
    os.remove(sd("switch/rhemu/nuvem.ini"))
    release("ndeadly/MissionControl", "v0.16.0", "2026-12-22T00:00:00Z", {"MissionControl-0.16.0-master.zip": zip_bytes({
        "atmosphere/contents/010000000000bd00/exefs.nsp": b"mc 0.16.0", "switch/rhemu/nuvem.ini": b""})})
    gravar_estado()
    rodar("procurar", "item:MissionControl", "estado")
    confere(ler_sd("atmosphere/contents/010000000000bd00/exefs.nsp") == b"mc 0.16.0", "MissionControl atualizou de novo")
    confere(ler_sd("switch/rhemu/nuvem.ini") is None, "sem nuvem.ini no microSD: o RH Updater não cria um (nem vazio)")
    confere(not os.path.exists(sd("switch/rh-launcher/tmp")), "tmp/ apagado")
finally:
    servidor.terminate()

print()
print(f"{ok_n} ok, {len(falhas)} falha(s)")
for f in falhas:
    print("  FALHA:", f)
sys.exit(1 if falhas else 0)
