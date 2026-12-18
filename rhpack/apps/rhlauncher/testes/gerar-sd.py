#!/usr/bin/env python3
"""Monta um microSD falso para os testes do RH Launcher no PC.

    python3 -I testes/gerar-sd.py <pasta>

Cria .nro mínimos (cabeçalho NRO0 + seção ASET com ícone JPEG e NACP), no mesmo formato que o
elf2nro do devkitPro grava, em /switch/ e numa subpasta, mais casos de borda.
"""
import io
import struct
import sys
from pathlib import Path
from PIL import Image, ImageDraw

NACP_TAM = 0x4000


def jpeg(cor, texto):
    img = Image.new("RGB", (256, 256), cor)
    d = ImageDraw.Draw(img)
    d.ellipse([48, 48, 208, 208], fill=(255, 255, 255))
    d.text((110, 120), texto, fill=(0, 0, 0))
    b = io.BytesIO()
    img.save(b, "JPEG", quality=85)
    return b.getvalue()


def nacp(nome, autor, versao, idioma=0, ptbr=None):
    n = bytearray(NACP_TAM)
    def entrada(i, nm, au):
        n[i * 0x300:i * 0x300 + len(nm)] = nm
        n[i * 0x300 + 0x200:i * 0x300 + 0x200 + len(au)] = au
    entrada(idioma, nome.encode(), autor.encode())
    if ptbr:
        entrada(15, ptbr.encode(), autor.encode())
    n[0x3060:0x3060 + len(versao)] = versao.encode()
    return bytes(n)


def nro(caminho, nome=None, autor="", versao="", icone=None, sem_assets=False, ptbr=None, idioma=0):
    corpo = bytearray(0x100)            # "código" fictício
    corpo[0x10:0x14] = b"NRO0"
    struct.pack_into("<I", corpo, 0x18, len(corpo))
    dados = bytes(corpo)
    if not sem_assets:
        ico = icone or b""
        nc = nacp(nome, autor, versao, idioma, ptbr) if nome is not None else b""
        cab = 0x38
        ofs_ico = cab
        ofs_nacp = ofs_ico + len(ico)
        aset = b"ASET" + struct.pack("<I", 0) + struct.pack("<QQQQQQ", ofs_ico, len(ico), ofs_nacp,
                                                            len(nc), 0, 0)
        dados += aset + ico + nc
    caminho.parent.mkdir(parents=True, exist_ok=True)
    caminho.write_bytes(dados)


def main():
    sd = Path(sys.argv[1])
    sw = sd / "switch"
    # streaming (prompt 7): o RH Launcher mostra o nome do RH no lugar do NACP
    nro(sw / "moonlight" / "moonlight.nro", "Moonlight", "XITRIX", "1.5.0", jpeg((90, 90, 90), "ML"))
    nro(sd / "hbmenu.nro", "hbmenu raiz", "x", "1")                       # raiz: nunca listado
    nro(sw / "hbmenu.nro", "hbmenu na switch", "x", "1")                  # nem em /switch/
    nro(sw / "NXThemesInstaller.nro", "NXThemes Installer", "exelix11", "3.0.2", jpeg((200, 60, 60), "NX"))
    nro(sw / "rh-transfer" / "rh-transfer.nro", "RH Transfer", "RH Pack", "0.1.0", jpeg((75, 141, 248), "RT"))
    nro(sw / "DBI" / "DBI.nro", "DBI", "duckbill", "921", jpeg((90, 90, 90), "DBI"))
    nro(sw / "OlympusPort" / "OlympusPort.nro", "OlympusPort", "RH", "0.3", jpeg((200, 150, 40), "OP"))
    nro(sw / "RH-Emu.nro", "RH Emu", "RH Pack", "0.1", jpeg((40, 160, 90), "EMU"))
    nro(sw / "Goldleaf.nro", "Goldleaf", "XorTroll", "1.0.0", jpeg((220, 180, 0), "GL"))
    nro(sw / "sem-assets.nro", sem_assets=True)                          # sem ASET: nome do arquivo
    nro(sw / "so-icone.nro", nome=None, icone=jpeg((120, 0, 120), "I"))   # ícone sem NACP
    nro(sw / "Ícone Português.nro", "App Inglês", "Autor Ção", "2.1", jpeg((0, 120, 120), "PT"),
        ptbr="Aplicativo em Português")
    nro(sw / "japones.nro", "日本語のアプリ", "作者", "1.0", None, idioma=2)
    nro(sw / "a" / "b" / "fundo-demais.nro", "Fundo demais", "x", "1")    # 2 níveis: fora
    nro(sw / ".oculto.nro", "Oculto", "x", "1")
    nro(sw / "._DBI.nro", "lixo do macOS", "x", "1")
    (sw / "pasta.nro").mkdir(parents=True, exist_ok=True)                 # pasta com nome .nro
    (sw / "lixo.nro").write_bytes(b"nao e um nro")                        # arquivo inválido
    (sw / "leia.txt").write_text("não é .nro")
    for i in range(12):
        nro(sw / f"extra{i:02d}" / f"Extra{i:02d}.nro", f"App Extra {i:02d}", "Teste", f"1.{i}",
            jpeg((30 + i * 15, 80, 200 - i * 10), f"{i}") if i % 3 else None)


if __name__ == "__main__":
    main()
