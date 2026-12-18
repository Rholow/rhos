#!/usr/bin/env python3
"""Monta o .nsp de um forwarder (aplicativo sem romfs e sem logo): o trabalho que o hacBrewPack fazia.

A página original do hacBrewPack (github.com/The-4n/hacBrewPack) não existe mais e a regra do RH Pack
proíbe forks (rhemu/docs/decisoes.md D-79). Este módulo é código do próprio RH Pack e segue o formato
público dos arquivos (switchbrew.org: NCA, PFS0, RomFS, IVFC, CNMT). Quem confere o resultado é o
hactool da página original (SciresM/hactool), em forwarders_ci.py.

O .nsp tem três NCAs (formato NCA3, chave de área da geração 0, sem rights ID, sem ticket):
  - Program: seção 0 = ExeFS (PFS0 com main + main.npdm), hash SHA-256 em blocos, AES-CTR;
  - Control: seção 0 = RomFS (control.nacp + icon_AmericanEnglish.dat), hash IVFC, AES-CTR;
  - Meta:    seção 0 = PFS0 com Application_<id>.cnmt, que lista o Program e o Control.
As assinaturas RSA do cabeçalho ficam zeradas: nenhuma ferramenta caseira tem a chave da Nintendo.

Da prod.keys só são usados header_key e key_area_key_application_00, guardados na memória e nunca
impressos. Requer o pacote Python "cryptography".
"""

import hashlib
import os
import struct
from pathlib import Path

from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

MEDIA = 0x200
SDK_VERSION = 0x000C1100          # o mesmo valor padrão do hacBrewPack
TIPO_PROGRAM, TIPO_META, TIPO_CONTROL = 0, 1, 2


def alinhar(n, a):
    return (n + a - 1) // a * a


def ler_chaves(caminho):
    """Lê só as duas chaves necessárias. Nunca imprime nada do arquivo."""
    vals = {}
    for linha in Path(caminho).read_text(errors="replace").splitlines():
        if "=" not in linha:
            continue
        nome, valor = linha.split("=", 1)
        nome = nome.strip().lower()
        if nome in ("header_key", "key_area_key_application_00"):
            vals[nome] = bytes.fromhex(valor.strip())
    if len(vals.get("header_key", b"")) != 32 or len(vals.get("key_area_key_application_00", b"")) != 16:
        raise SystemExit("[nsp] a prod.keys não tem header_key e key_area_key_application_00 válidas")
    return vals["header_key"], vals["key_area_key_application_00"]


# ---------- criptografia ----------

def xts_cifrar(chave32, dados, setor_inicial=0):
    """AES-128-XTS do jeito da Nintendo: setor de 0x200, tweak = número do setor em big-endian."""
    saida = bytearray()
    for i in range(0, len(dados), MEDIA):
        tweak = (setor_inicial + i // MEDIA).to_bytes(16, "big")
        enc = Cipher(algorithms.AES(chave32), modes.XTS(tweak)).encryptor()
        saida += enc.update(dados[i:i + MEDIA]) + enc.finalize()
    return bytes(saida)


def ctr_cifrar(chave16, ctr_alto8, offset_abs, dados):
    contador = ctr_alto8 + (offset_abs >> 4).to_bytes(8, "big")
    enc = Cipher(algorithms.AES(chave16), modes.CTR(contador)).encryptor()
    return enc.update(dados) + enc.finalize()


def ecb_cifrar(chave16, dados):
    enc = Cipher(algorithms.AES(chave16), modes.ECB()).encryptor()
    return enc.update(dados) + enc.finalize()


# ---------- sistemas de arquivos ----------

def pfs0(arquivos):
    """arquivos: lista de (nome, bytes). Cabeçalho alinhado a 0x20, como nas ferramentas de referência."""
    nomes = b""
    offs_nome = []
    for nome, _ in arquivos:
        offs_nome.append(len(nomes))
        nomes += nome.encode() + b"\0"
    cab = 0x10 + 0x18 * len(arquivos)
    tam_tab = alinhar(cab + len(nomes), 0x20) - cab
    nomes = nomes.ljust(tam_tab, b"\0")
    out = bytearray(b"PFS0" + struct.pack("<III", len(arquivos), tam_tab, 0))
    pos = 0
    for (nome, dados), on in zip(arquivos, offs_nome):
        out += struct.pack("<QQII", pos, len(dados), on, 0)
        pos += len(dados)
    out += nomes
    for _, dados in arquivos:
        out += dados
    return bytes(out)


def _romfs_hash(pai, nome):
    h = (pai ^ 123456789) & 0xFFFFFFFF
    for b in nome:
        h = ((h >> 5) | (h << 27)) & 0xFFFFFFFF
        h ^= b
    return h


def _romfs_buckets(n):
    if n < 3:
        return 3
    if n < 19:
        return n | 1
    c = n
    while any(c % d == 0 for d in (2, 3, 5, 7, 11, 13, 17)):
        c += 1
    return c


def romfs(arquivos):
    """RomFS com um diretório só (a raiz) e os arquivos dados, como o build_romfs do devkitPro."""
    arquivos = sorted(arquivos, key=lambda x: x[0])
    # dados dos arquivos a partir de 0x200, cada um alinhado a 0x10
    dados = bytearray()
    pos_dados = []
    for _, d in arquivos:
        dados += b"\0" * (alinhar(len(dados), 0x10) - len(dados))
        pos_dados.append(len(dados))
        dados += d
    # metadados dos arquivos
    n_buckets_f = _romfs_buckets(len(arquivos))
    buckets_f = [0xFFFFFFFF] * n_buckets_f
    meta_f = bytearray()
    offs_f = []
    for nome, _ in arquivos:
        offs_f.append(len(meta_f))
        nb = nome.encode()
        meta_f += b"\0" * (0x20 + alinhar(len(nb), 4))
    for i, ((nome, d), off) in enumerate(zip(arquivos, offs_f)):
        nb = nome.encode()
        irmao = offs_f[i + 1] if i + 1 < len(arquivos) else 0xFFFFFFFF
        h = _romfs_hash(0, nb)
        b = h % n_buckets_f
        prox = buckets_f[b]
        buckets_f[b] = off
        struct.pack_into("<IIQQII", meta_f, off, 0, irmao, pos_dados[i], len(d), prox, len(nb))
        meta_f[off + 0x20: off + 0x20 + len(nb)] = nb
    # raiz
    n_buckets_d = _romfs_buckets(1)
    buckets_d = [0xFFFFFFFF] * n_buckets_d
    buckets_d[_romfs_hash(0, b"") % n_buckets_d] = 0
    meta_d = struct.pack("<IIIIII", 0, 0xFFFFFFFF, 0xFFFFFFFF, 0 if arquivos else 0xFFFFFFFF, 0xFFFFFFFF, 0)

    off_dados = 0x200
    off_tab = alinhar(off_dados + len(dados), 4)
    tab_dh = struct.pack(f"<{n_buckets_d}I", *buckets_d)
    tab_fh = struct.pack(f"<{n_buckets_f}I", *buckets_f)
    o_dh = off_tab
    o_dm = o_dh + len(tab_dh)
    o_fh = o_dm + len(meta_d)
    o_fm = o_fh + len(tab_fh)
    cab = struct.pack("<10Q", 0x50, o_dh, len(tab_dh), o_dm, len(meta_d), o_fh, len(tab_fh),
                      o_fm, len(meta_f), off_dados)
    out = bytearray(cab.ljust(off_dados, b"\0"))
    out += dados
    out += b"\0" * (off_tab - len(out))
    out += tab_dh + meta_d + tab_fh + meta_f
    return bytes(out)


# ---------- seções com hash ----------

def secao_sha256(conteudo, bloco):
    """HierarchicalSha256 (PFS0): tabela de hashes + conteúdo. Devolve (dados da seção, superbloco)."""
    hashes = b"".join(hashlib.sha256(conteudo[i:i + bloco]).digest() for i in range(0, len(conteudo), bloco))
    off_pfs0 = alinhar(len(hashes), MEDIA)
    dados = hashes.ljust(off_pfs0, b"\0") + conteudo
    sb = hashlib.sha256(hashes).digest() + struct.pack("<IIQQQQ", bloco, 2, 0, len(hashes), off_pfs0, len(conteudo))
    return dados, sb


def secao_ivfc(conteudo, log2_bloco=14):
    """HierarchicalIntegrity (IVFC) com 6 níveis: 0..4 de hashes e 5 com o RomFS."""
    bloco = 1 << log2_bloco

    def hashes_de(d):
        return b"".join(hashlib.sha256(d[i:i + bloco].ljust(bloco, b"\0")).digest()
                        for i in range(0, len(d), bloco))

    niveis = [conteudo]
    for _ in range(5):
        niveis.insert(0, hashes_de(niveis[0]))
    if len(niveis[0]) > bloco:
        raise SystemExit("[nsp] RomFS grande demais para o IVFC simples")
    dados = bytearray()
    hdr_niveis = b""
    for n in niveis:
        off = alinhar(len(dados), bloco)
        dados += b"\0" * (off - len(dados))
        dados += n
        hdr_niveis += struct.pack("<QQII", off, len(n), log2_bloco, 0)
    mestre = hashlib.sha256(niveis[0].ljust(bloco, b"\0")).digest()
    sb = b"IVFC" + struct.pack("<III", 0x20000, 0x20, 7) + hdr_niveis + b"\0" * 0x20 + mestre
    return bytes(dados), sb


# ---------- NCA e NSP ----------

def nca(tipo, title_id, tipo_fs, conteudo, chaves):
    """Uma NCA3 com uma seção só. tipo_fs: 'pfs0' (bloco 0x10000 no ExeFS, 0x1000 no Meta) ou 'romfs'."""
    header_key, kak = chaves
    if tipo_fs == "romfs":
        dados, sb = secao_ivfc(conteudo)
        part, fs = 0, 3
    else:
        dados, sb = secao_sha256(conteudo, 0x10000 if tipo == TIPO_PROGRAM else 0x1000)
        part, fs = 1, 2
    dados = dados.ljust(alinhar(len(dados), MEDIA), b"\0")
    inicio = 0xC00
    fim = inicio + len(dados)

    ctr_hdr = os.urandom(4) + b"\0\0\0\0"         # section_ctr (0x140): valor seguro aleatório
    ctr_alto = bytes(reversed(ctr_hdr))            # como o hactool monta o contador
    fs_hdr = bytearray(MEDIA)
    struct.pack_into("<HBBB", fs_hdr, 0, 2, part, fs, 3)   # versão 2, tipo, hash, AES-CTR
    fs_hdr[0x8:0x8 + len(sb)] = sb
    fs_hdr[0x140:0x148] = ctr_hdr

    chave_secao = os.urandom(16)
    area = os.urandom(16) + os.urandom(16) + chave_secao + b"\0" * 16   # índice 2 = chave do AES-CTR
    area_cifrada = ecb_cifrar(kak, area)

    h = bytearray(0x400)
    h[0x200:0x204] = b"NCA3"
    h[0x204] = 0                       # download
    h[0x205] = tipo
    h[0x206] = 0                       # geração de chave antiga: 0 (master key 0)
    h[0x207] = 0                       # índice da chave de área: aplicativo
    struct.pack_into("<QQ", h, 0x208, fim, int(title_id, 16))
    struct.pack_into("<I", h, 0x21C, SDK_VERSION)
    h[0x220] = 0
    struct.pack_into("<II", h, 0x240, inicio // MEDIA, fim // MEDIA)
    h[0x280:0x2A0] = hashlib.sha256(fs_hdr).digest()
    h[0x300:0x340] = area_cifrada
    cabecalho = bytes(h) + bytes(fs_hdr) + b"\0" * (MEDIA * 3)
    return xts_cifrar(header_key, cabecalho) + ctr_cifrar(chave_secao, ctr_alto, inicio, dados)


def cnmt(title_id, conteudos):
    """conteudos: lista de (bytes da NCA, tipo no cnmt: 1 Program, 3 Control)."""
    tid = int(title_id, 16)
    out = bytearray(struct.pack("<QIBBHHHB3sII", tid, 0, 0x80, 0, 0x10, len(conteudos), 0, 0, b"\0" * 3, 0, 0))
    out += struct.pack("<QII", tid | 0x800, 0, 0)
    for dados, tipo in conteudos:
        h = hashlib.sha256(dados).digest()
        out += h + h[:16] + len(dados).to_bytes(6, "little") + bytes([tipo, 0])
    out += b"\0" * 0x20
    return bytes(out)


def montar_nsp(title_id, exefs, control, keyset, destino):
    """exefs: dict nome -> bytes (main, main.npdm); control: dict nome -> bytes. Grava o .nsp."""
    chaves = ler_chaves(keyset)
    title_id = title_id.upper()
    prog = nca(TIPO_PROGRAM, title_id, "pfs0", pfs0([("main", exefs["main"]), ("main.npdm", exefs["main.npdm"])]), chaves)
    ctl = nca(TIPO_CONTROL, title_id, "romfs", romfs(list(control.items())), chaves)
    meta_cnmt = cnmt(title_id, [(prog, 1), (ctl, 3)])
    meta = nca(TIPO_META, title_id, "pfs0", pfs0([(f"Application_{title_id.lower()}.cnmt", meta_cnmt)]), chaves)
    del chaves

    def nome(d, ext):
        return hashlib.sha256(d).digest()[:16].hex() + ext

    nsp = pfs0([(nome(prog, ".nca"), prog), (nome(ctl, ".nca"), ctl), (nome(meta, ".cnmt.nca"), meta)])
    Path(destino).write_bytes(nsp)
    return destino
