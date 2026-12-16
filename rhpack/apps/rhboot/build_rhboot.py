#!/usr/bin/env python3
"""Compila o RH Boot (fork do hekate) com o Makefile do próprio hekate.

    python3 build_rhboot.py [pasta_de_saida]

Sem caminhos fixos: tudo é relativo a este arquivo. Precisa do devkitARM do
devkitPro (variável DEVKITARM) e de make/gcc do sistema (no Windows, o MSYS2
que vem com o devkitPro). Saída padrão: rhpack/build/rhboot/.

Passos:
1. `make clean` (apaga build/ e output/ do fork: builds antigos nunca ficam).
2. `make` (igual ao README/Makefile do hekate: DEVKITARM no ambiente).
3. Confere os limites de tamanho do Makefile e copia para a pasta de saída:
   payload.bin, nyx.bin, libsys_lp0.bso, libsys_minerva.bso.
Código de saída 0 = sucesso; qualquer outro = falhou (o build.py decide o que fazer).
"""
import os
import shutil
import subprocess
import sys
from pathlib import Path

AQUI = Path(__file__).resolve().parent
SAIDA_PADRAO = AQUI.parent.parent / "build" / "rhboot"
OUTPUT = AQUI / "output"

# Limites do Makefile do hekate (alvo "all").
LIMITE_PAYLOAD = 126296
LIMITE_UNC = 140288

# arquivo em output/ -> nome na pasta de saída
PRODUTOS = {
    "hekate.bin": "payload.bin",
    "nyx.bin": "nyx.bin",
    "libsys_lp0.bso": "libsys_lp0.bso",
    "libsys_minerva.bso": "libsys_minerva.bso",
}


def achar_devkitarm():
    candidatos = [os.environ.get("DEVKITARM")]
    if os.environ.get("DEVKITPRO"):
        candidatos.append(str(Path(os.environ["DEVKITPRO"]) / "devkitARM"))
    candidatos += ["/opt/devkitpro/devkitARM", "C:/devkitPro/devkitARM"]
    for c in candidatos:
        if c and (Path(c) / "base_rules").exists():
            return c
    # No MSYS2 do Windows o DEVKITARM vem como /opt/devkitpro/devkitARM, que o
    # Python nativo não enxerga; confia no make para resolver.
    if os.environ.get("DEVKITARM"):
        return os.environ["DEVKITARM"]
    return None


def ambiente(devkitarm):
    env = dict(os.environ, DEVKITARM=devkitarm)
    # base_rules do devkitARM inclui $(DEVKITPRO)/devkitARM/base_tools.
    env.setdefault("DEVKITPRO", str(Path(devkitarm).parent).replace("\\", "/"))
    extras = [str(Path(devkitarm) / "bin")]
    if os.name == "nt":
        for msys in ("C:/devkitPro/msys2/usr/bin", "C:/msys64/usr/bin"):
            if Path(msys).is_dir():
                extras.append(msys)
    env["PATH"] = os.pathsep.join(extras + [env.get("PATH", "")])
    return env


def make(args, env):
    cmd = ["make", "--no-print-directory"] + args
    print("  $ " + " ".join(cmd), flush=True)
    return subprocess.run(cmd, cwd=AQUI, env=env).returncode


def main():
    saida = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else SAIDA_PADRAO
    devkitarm = achar_devkitarm()
    if not devkitarm:
        print("RH Boot: devkitARM não encontrado (defina DEVKITARM; na nuvem rode "
              "tools/preparar-nuvem.sh).", file=sys.stderr)
        return 2
    if shutil.which("make", path=ambiente(devkitarm)["PATH"]) is None:
        print("RH Boot: 'make' não encontrado (no Windows use o MSYS2 do devkitPro).",
              file=sys.stderr)
        return 2
    env = ambiente(devkitarm)
    print(f"RH Boot: compilando em {AQUI} com DEVKITARM={devkitarm}", flush=True)
    if make(["clean"], env) != 0:
        return 3
    jobs = f"-j{os.cpu_count() or 1}"
    if make([jobs], env) != 0:
        return 3

    for nome in list(PRODUTOS) + ["hekate_unc.bin"]:
        if not (OUTPUT / nome).is_file():
            print(f"RH Boot: o make terminou mas output/{nome} não existe.", file=sys.stderr)
            return 4
    tam = (OUTPUT / "hekate.bin").stat().st_size
    unc = (OUTPUT / "hekate_unc.bin").stat().st_size
    if tam > LIMITE_PAYLOAD or unc > LIMITE_UNC:
        print(f"RH Boot: payload grande demais ({tam} B, descomprimido {unc} B; "
              f"limites {LIMITE_PAYLOAD} e {LIMITE_UNC}).", file=sys.stderr)
        return 5

    if saida.exists():
        shutil.rmtree(saida)
    saida.mkdir(parents=True)
    for origem, destino in PRODUTOS.items():
        shutil.copy2(OUTPUT / origem, saida / destino)
        print(f"  {destino}: {(saida / destino).stat().st_size} bytes")
    print(f"RH Boot: pronto em {saida}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
