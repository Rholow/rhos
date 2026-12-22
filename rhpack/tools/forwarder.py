#!/usr/bin/env python3
"""Gera o forwarder .nsp do RH Launcher (ícone no menu do Switch que abre sdmc:/hbmenu.nro).

HISTÓRICO, não use: nada roda no PC do Rholow, e o hacBrewPack original não existe mais (D-79).
Os forwarders saem no GitHub: Actions > forwarders > Run workflow > "todos"
(.github/workflows/forwarders.yml, com tools/forwarders_ci.py e tools/nsp_pack.py).
Fica no repositório só como consulta; ao ser chamado, mostra este aviso e sai.

    python3 rhpack/tools/forwarder.py --keyset /caminho/para/prod.keys [--saida PASTA]
    python3 rhpack/tools/forwarder.py --so-compilar      # testa as ferramentas, sem chave e sem .nsp

O que o script faz, tudo numa pasta temporária fora do repositório (padrão: /tmp/rhforwarder):
  1. Baixa e compila, das páginas originais no GitHub:
     - switchbrew/nx-hbloader: o forwarder base. Ele abre um .nro pelo caminho; o caminho padrão
       DEFAULT_NRO é sdmc:/hbmenu.nro. O script troca o ID do título no hbl.json.
     - The-4n/hacBrewPack: monta o .nsp.
  2. Monta exefs (main + main.npdm) e control (control.nacp + ícone), sem romfs e sem logo.
  3. Copia a chave para <tmp>/keys/prod.keys (permissão 600) e chama o hacBrewPack com --keyset.
  4. Salva "RH Launcher [0552484C41000000].nsp" na pasta de saída.
  5. No fim apaga a pasta temporária inteira, com a cópia da chave, mesmo se algo falhar.

O .nsp nunca vai para o git, release
nem zip: *.nsp e *.keys estão no .gitignore e o build.py recusa o zip se achar um deles.
Precisa de: git, make, gcc e devkitPro (devkitA64 + libnx), com DEVKITPRO definido.
"""

import argparse
import json
import os
import shutil
import stat
import subprocess
import sys
from pathlib import Path

RAIZ_PACK = Path(__file__).resolve().parent.parent
RAIZ_REPO = RAIZ_PACK.parent
ICONE = RAIZ_PACK / "apps" / "rhlauncher" / "forwarder" / "icon.jpg"

TITULO_ID = "0552484C41000000"          # decisão E4-7
NOME = "RH Launcher"
AUTOR = "Rholow"
VERSAO = "1.0.0"
CAMINHO_NRO = "sdmc:/hbmenu.nro"        # DEFAULT_NRO do nx-hbloader

HBLOADER = "https://github.com/switchbrew/nx-hbloader.git"
HACBREWPACK = "https://github.com/The-4n/hacBrewPack.git"


def log(msg):
    print(f"[forwarder] {msg}", flush=True)


def rodar(cmd, cwd=None, env=None):
    """Roda um comando sem nunca pôr a chave na linha: só o caminho da cópia temporária."""
    r = subprocess.run(cmd, cwd=cwd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if r.returncode != 0:
        print(r.stdout[-4000:])
        raise SystemExit(f"[forwarder] falhou: {' '.join(str(c) for c in cmd[:3])}…")
    return r.stdout


def clonar(url, destino):
    log(f"baixando {url}")
    rodar(["git", "clone", "--depth", "1", url, str(destino)])
    rev = rodar(["git", "rev-parse", "--short", "HEAD"], cwd=destino).strip()
    log(f"  commit {rev}")
    return rev


def compilar_hbloader(src, env):
    # O mesmo DEFAULT_NRO de sempre; conferido para não abrir outro .nro por engano.
    main_c = (src / "source" / "main.c").read_text()
    if f'#define DEFAULT_NRO "{CAMINHO_NRO}"' not in main_c:
        raise SystemExit("[forwarder] o nx-hbloader mudou: DEFAULT_NRO não é mais sdmc:/hbmenu.nro")
    js = src / "hbl.json"
    npdm = json.loads(js.read_text())
    npdm["name"] = "RHLauncher"
    for k in ("title_id", "title_id_range_min", "title_id_range_max"):
        if k in npdm:
            npdm[k] = "0x" + TITULO_ID.lower()
    if "program_id" in npdm:
        npdm["program_id"] = "0x" + TITULO_ID.lower()
    js.write_text(json.dumps(npdm, indent=4))
    log("compilando o nx-hbloader (forwarder base)")
    rodar(["make", f"-j{os.cpu_count() or 2}"], cwd=src, env=env)
    for f in ("hbl.nso", "hbl.npdm"):
        if not (src / f).is_file():
            raise SystemExit(f"[forwarder] {f} não saiu do build do nx-hbloader")


def compilar_hacbrewpack(src):
    log("compilando o hacBrewPack")
    if not (src / "config.mk").exists() and (src / "config.mk.template").exists():
        shutil.copy(src / "config.mk.template", src / "config.mk")
    rodar(["make", f"-j{os.cpu_count() or 2}"], cwd=src)
    exe = src / "hacbrewpack"
    if not exe.is_file():
        raise SystemExit("[forwarder] o executável hacbrewpack não saiu do build")
    return exe


def montar_pastas(tmp, hbl, env):
    exefs = tmp / "nsp" / "exefs"
    control = tmp / "nsp" / "control"
    exefs.mkdir(parents=True)
    control.mkdir(parents=True)
    shutil.copy(hbl / "hbl.nso", exefs / "main")
    shutil.copy(hbl / "hbl.npdm", exefs / "main.npdm")
    nacptool = Path(env["DEVKITPRO"]) / "tools" / "bin" / "nacptool"
    rodar([str(nacptool), "--create", NOME, AUTOR, VERSAO, str(control / "control.nacp"),
           f"--titleid={TITULO_ID}"])
    shutil.copy(ICONE, control / "icon_AmericanEnglish.dat")
    return exefs, control


def dentro_do_repo(p):
    try:
        p.resolve().relative_to(RAIZ_REPO)
        return True
    except ValueError:
        return False


def main():
    raise SystemExit("forwarder.py é só histórico: gere os .nsp no GitHub em Actions > forwarders > Run workflow.")
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--keyset", type=Path, help="caminho da sua prod.keys (fica fora do repositório)")
    ap.add_argument("--saida", type=Path, default=Path.home() / "RH-forwarders",
                    help="pasta onde salvar o .nsp (padrão: ~/RH-forwarders)")
    ap.add_argument("--tmp", type=Path, default=Path("/tmp/rhforwarder"),
                    help="pasta temporária, apagada no fim (padrão: /tmp/rhforwarder)")
    ap.add_argument("--so-compilar", action="store_true",
                    help="só baixa e compila as ferramentas e monta as pastas; não usa chave nem gera .nsp")
    a = ap.parse_args()

    if not a.so_compilar and not a.keyset:
        ap.error("informe --keyset (ou --so-compilar para só testar as ferramentas)")
    if a.keyset and not a.keyset.is_file():
        ap.error("o arquivo de --keyset não existe")
    if a.keyset and dentro_do_repo(a.keyset):
        ap.error("a prod.keys não pode ficar dentro do repositório; mova para fora e rode de novo")
    if dentro_do_repo(a.tmp) or (not a.so_compilar and dentro_do_repo(a.saida)):
        ap.error("--tmp e --saida precisam ficar fora do repositório")
    env = dict(os.environ)
    env.setdefault("DEVKITPRO", "/opt/devkitpro")
    if not (Path(env["DEVKITPRO"]) / "libnx").is_dir():
        ap.error("devkitPro (libnx) não encontrado; defina DEVKITPRO")

    tmp = a.tmp
    if tmp.exists():
        shutil.rmtree(tmp)
    try:
        (tmp / "src").mkdir(parents=True)
        rev_hbl = clonar(HBLOADER, tmp / "src" / "nx-hbloader")
        compilar_hbloader(tmp / "src" / "nx-hbloader", env)
        exefs, control = montar_pastas(tmp, tmp / "src" / "nx-hbloader", env)
        log(f"pastas montadas: exefs/main, exefs/main.npdm, control/control.nacp, ícone (nx-hbloader {rev_hbl})")

        rev_hbp = clonar(HACBREWPACK, tmp / "src" / "hacBrewPack")
        exe = compilar_hacbrewpack(tmp / "src" / "hacBrewPack")
        log(f"hacBrewPack {rev_hbp} pronto")
        if a.so_compilar:
            log("--so-compilar: parei antes da chave; nenhum .nsp gerado")
            return

        chaves = tmp / "keys"
        chaves.mkdir()
        os.chmod(chaves, stat.S_IRWXU)
        copia = chaves / "prod.keys"
        shutil.copyfile(a.keyset, copia)        # só copia; o conteúdo nunca é lido aqui
        os.chmod(copia, stat.S_IRUSR | stat.S_IWUSR)

        saida_nsp = tmp / "out"
        log("montando o .nsp com o hacBrewPack")
        rodar([str(exe), "--keyset", str(copia), "--titleid", TITULO_ID,
               "--exefsdir", str(exefs), "--controldir", str(control),
               "--noromfs", "--nologo",
               "--nspdir", str(saida_nsp), "--tempdir", str(tmp / "hbp-temp"),
               "--backupdir", str(tmp / "hbp-backup")],
              cwd=tmp)
        nsps = list(saida_nsp.glob("*.nsp"))
        if len(nsps) != 1:
            raise SystemExit("[forwarder] o hacBrewPack não gerou exatamente um .nsp")
        a.saida.mkdir(parents=True, exist_ok=True)
        final = a.saida / f"{NOME} [{TITULO_ID}].nsp"
        shutil.move(str(nsps[0]), final)
        log(f"pronto: {final} ({final.stat().st_size} bytes)")
    finally:
        if tmp.exists():
            shutil.rmtree(tmp, ignore_errors=True)
        log(f"pasta temporária {tmp} apagada" if not tmp.exists() else f"ATENÇÃO: apague {tmp} à mão")


if __name__ == "__main__":
    sys.exit(main())
