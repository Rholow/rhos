#!/usr/bin/env python3
"""Grava os valores do RH Pack na tabela CUST do hoc.kip do Horizon OC.

Uso: python3 patch_hoc_kip.py <hoc.kip> [--saida <arquivo>] [--so-ler]

- Acha a tabela CUST (tem de existir uma vez só).
- Confere custRev e kipVersion e que os campos que vamos mudar ainda estão
  com os padrões da release (customize.cpp do Horizon OC 2.6.2, branch 2.6.0).
- Grava os valores do RH Pack, relê o arquivo e mostra cada valor.

Só biblioteca padrão. Layout conferido em:
  Source/hoc-clk/sysmodule/src/file/kip.hpp (struct CustomizeTable)
  Source/Atmosphere/stratosphere/loader/source/oc/customize.hpp
"""
import argparse
import struct
import sys
from pathlib import Path

CUST_REV_ESPERADO = 7
KIP_VERSION_ESPERADO = 262  # Horizon OC 2.6.2

# Campos u32 da struct CustomizeTable, na ordem, depois de "u8 cust[4]".
# Só até marikoGpuVmax, que é o último campo que usamos.
CAMPOS = (
    ["custRev", "kipVersion", "hpMode", "commonEmcMemVolt", "eristaEmcMaxClock",
     "stepMode", "marikoEmcMaxClock", "marikoEmcVddqVolt", "emcDvbShift", "marikoSocVmax",
     "t1_tRCD", "t2_tRP", "t3_tRAS", "t4_tRRD", "t5_tRFC", "t6_tRTW", "t7_tWTR", "t8_tREFI",
     "timingEmcTbreak",
     "low_t1_tRCD", "low_t2_tRP", "low_t3_tRAS", "low_t4_tRRD", "low_t5_tRFC",
     "low_t6_tRTW", "low_t7_tWTR", "low_t8_tREFI"]
    + [f"readLatency{f}" for f in (1333, 1600, 1866, 2133)]
    + [f"writeLatency{f}" for f in (1333, 1600, 1866, 2133)]
    + ["eristaCpuUV", "eristaCpuVmin", "eristaCpuMaxVolt", "eristaCpuUnlock",
       "marikoCpuUVLow", "marikoCpuUVHigh", "tableConf", "marikoCpuLowVmin",
       "marikoCpuHighVmin", "marikoCpuMaxVolt", "marikoCpuMaxClock",
       "eristaCpuBoostClock", "marikoCpuBoostClock",
       "eristaGpuUV", "eristaGpuVmin",
       "marikoGpuUV", "marikoGpuVmin", "marikoGpuVmax"]
)
OFFSET = {nome: 4 + 4 * i for i, nome in enumerate(CAMPOS)}  # relativo ao "CUST"

TBREAK_1683 = 3
HIOPT = 2

# campo: (padrão esperado na release, valor do RH Pack)
MUDANCAS = {
    "marikoEmcMaxClock":   (2133000, 1600000),
    "marikoCpuMaxClock":   (1963500, 1963500),
    "marikoCpuBoostClock": (1963500, 1963500),
    "tableConf":           (TBREAK_1683, TBREAK_1683),
    "marikoCpuUVLow":      (0, 0),
    "marikoCpuUVHigh":     (0, 0),
    "marikoCpuLowVmin":    (620, 620),
    "marikoCpuHighVmin":   (750, 750),
    "marikoCpuMaxVolt":    (1120, 1120),
    "marikoGpuUV":         (HIOPT, HIOPT),
    "marikoGpuVmin":       (610, 610),
    "marikoGpuVmax":       (800, 800),
}

# Campos que não mudamos, mas que confirmam que o layout está certo.
SANIDADE = {"commonEmcMemVolt": 1175000, "eristaEmcMaxClock": 1600000,
            "eristaCpuVmin": 825, "eristaCpuMaxVolt": 1200, "eristaCpuBoostClock": 1785000,
            "eristaGpuVmin": 810}

NOMES_TABELA = {1: "DEFAULT_TABLE", 2: "TBREAK_1581", 3: "TBREAK_1683", 4: "EXTREME_TABLE"}
NOMES_GPU_UV = {0: "sem UV", 1: "SLT", 2: "HiOPT", 3: "HiOPT15", 4: "HighUV"}


class ErroKip(Exception):
    pass


def achar_cust(dados: bytes) -> int:
    pos = dados.find(b"CUST")
    if pos < 0:
        raise ErroKip("tabela CUST não encontrada (o kip está comprimido ou não é do Horizon OC)")
    if dados.find(b"CUST", pos + 1) >= 0:
        raise ErroKip("mais de uma tabela CUST no arquivo")
    if pos + OFFSET[CAMPOS[-1]] + 4 > len(dados):
        raise ErroKip("tabela CUST cortada")
    return pos


def ler(dados: bytes, base: int, campo: str) -> int:
    return struct.unpack_from("<I", dados, base + OFFSET[campo])[0]


def descrever(campo: str, v: int) -> str:
    if campo == "tableConf":
        return f"{v} ({NOMES_TABELA.get(v, '?')})"
    if campo == "marikoGpuUV":
        return f"{v} ({NOMES_GPU_UV.get(v, '?')})"
    return str(v)


def mostrar(dados: bytes, base: int) -> None:
    print(f"  CUST em 0x{base:x}; custRev={ler(dados, base, 'custRev')} "
          f"kipVersion={ler(dados, base, 'kipVersion')}")
    for campo in MUDANCAS:
        print(f"  {campo:20s} = {descrever(campo, ler(dados, base, campo))}")


def conferir_cabecalho(dados: bytes, base: int) -> None:
    if dados[:4] != b"KIP1":
        raise ErroKip("o arquivo não começa com KIP1")
    rev, ver = ler(dados, base, "custRev"), ler(dados, base, "kipVersion")
    if rev != CUST_REV_ESPERADO or ver != KIP_VERSION_ESPERADO:
        raise ErroKip(f"custRev/kipVersion = {rev}/{ver}, esperado "
                      f"{CUST_REV_ESPERADO}/{KIP_VERSION_ESPERADO}: outra versão do Horizon OC, "
                      "confira o layout antes de gravar")
    errados = [f"{c}={ler(dados, base, c)} (esperado {v})"
               for c, v in SANIDADE.items() if ler(dados, base, c) != v]
    if errados:
        raise ErroKip("layout diferente do esperado: " + ", ".join(errados))


def gravar(origem: Path, saida: Path) -> None:
    dados = bytearray(origem.read_bytes())
    base = achar_cust(dados)
    conferir_cabecalho(dados, base)

    print(f"Valores atuais em {origem}:")
    mostrar(dados, base)
    diferentes = [f"{c}={ler(dados, base, c)} (padrão esperado {p})"
                  for c, (p, _) in MUDANCAS.items() if ler(dados, base, c) != p]
    if diferentes:
        raise ErroKip("valores atuais não são os padrões esperados: " + ", ".join(diferentes))

    for campo, (_, novo) in MUDANCAS.items():
        struct.pack_into("<I", dados, base + OFFSET[campo], novo)
    saida.write_bytes(bytes(dados))

    relido = saida.read_bytes()
    base2 = achar_cust(relido)
    print(f"Valores relidos de {saida}:")
    mostrar(relido, base2)
    errados = [c for c, (_, novo) in MUDANCAS.items() if ler(relido, base2, c) != novo]
    if errados or len(relido) != len(dados):
        raise ErroKip("a releitura não bate com o que foi gravado: " + ", ".join(errados))
    print("OK: hoc.kip gravado e conferido.")


def main() -> int:
    ap = argparse.ArgumentParser(description="Grava os valores do RH Pack no hoc.kip.")
    ap.add_argument("kip", type=Path)
    ap.add_argument("--saida", type=Path, help="arquivo de saída (padrão: o próprio kip)")
    ap.add_argument("--so-ler", action="store_true", help="só mostra os valores, não grava")
    args = ap.parse_args()
    try:
        if args.so_ler:
            dados = args.kip.read_bytes()
            base = achar_cust(dados)
            print(f"Valores em {args.kip}:")
            mostrar(dados, base)
        else:
            gravar(args.kip, args.saida or args.kip)
    except (ErroKip, OSError) as e:
        print(f"ERRO: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
