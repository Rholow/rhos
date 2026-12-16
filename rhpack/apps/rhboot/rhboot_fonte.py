#!/usr/bin/env python3
"""Gera nyx/nyx_gui/frontend/rhboot_fonte_pt.c: letras acentuadas do português para o Nyx.

O Nyx usa 1 byte por letra (LV_TXT_UTF8 = 0) e os bytes 0xC0..0xF1 já são os símbolos do
hekate, por isso as letras acentuadas ficam numa faixa livre (0x80..0x98). O texto é escrito
em UTF-8 no código do RH Boot e convertido por rh_pt() (gui_rhboot.c).

Cada letra = letra-base copiada do res.pak oficial do hekate (igual ao resto do texto) + o
acento desenhado da fonte Inter UI 2.5 (rsms/inter no GitHub, licença OFL 1.1), na mesma
escala da letra-base.

Uso (só quando mudar a lista de letras ou o hekate trocar as fontes):
    python3 rhboot_fonte.py <res.pak do zip oficial do hekate> <Inter-UI-Regular.ttf>

O res.pak e o .ttf não ficam no repositório; o .c gerado fica.
"""
import re
import sys
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFont

AQUI = Path(__file__).resolve().parent
FONTES = AQUI / "bdk" / "libs" / "lvgl" / "lv_fonts"
SAIDA = AQUI / "nyx" / "nyx_gui" / "frontend" / "rhboot_fonte_pt.c"

PRIMEIRO = 0x80
# Ordem = código a partir de 0x80. Mudou aqui, mude também RH_PT_LETRAS em gui_rhboot.c.
LETRAS = "áàâãéêíóôõúçÁÀÂÃÉÊÍÓÔÕÚÇè"
BASE = {"á": "a", "à": "a", "â": "a", "ã": "a", "é": "e", "ê": "e", "è": "e", "í": "i",
        "ó": "o", "ô": "o", "õ": "o", "ú": "u", "ç": "c",
        "Á": "A", "À": "A", "Â": "A", "Ã": "A", "É": "E", "Ê": "E", "Í": "I",
        "Ó": "O", "Ô": "O", "Õ": "O", "Ú": "U", "Ç": "C"}

# (arquivo da fonte do hekate, endereço no res.pak, altura, linha da base do texto)
TAMANHOS = [("interui_20.c", 0x3A00, 20), ("interui_30.c", 0x7900, 30)]

S = 1000  # tamanho da renderização em alta resolução


def tabela(nome):
    src = (FONTES / nome).read_text()
    parte = src[src.index("== 8"):]  # tabela de 8 bpp (lv_conf.h usa LV_FONT_QUALITY 8)
    dsc = [(int(w), int(i)) for w, i in re.findall(r"w_px = (\d+),\s*\.glyph_index = (\d+)", parte)]
    if len(dsc) < 95:
        raise SystemExit(f"{nome}: tabela de 8 bpp inesperada")
    return dsc[:95]


def glifo_res(pak, dsc, base, h, c):
    w, i = dsc[ord(c) - 32]
    ini = base + i
    return Image.frombytes("L", (w, h), pak[ini:ini + w * h])


def tinta(img, limite=40):
    return img.point(lambda v: 255 if v > limite else 0).getbbox()


def alta(fonte, c):
    """Letra em alta resolução, linha de base em y = 1,4 S, origem em x = S/2."""
    im = Image.new("L", (S * 2, S * 2))
    ImageDraw.Draw(im).text((S // 2, int(S * 1.4)), c, font=fonte, fill=255, anchor="ls")
    return im


def gerar_tamanho(pak, fonte, nome, base, h):
    dsc = tabela(nome)
    # Linha da base e escala vertical: pela altura do "H" no res.pak.
    bb_h = tinta(glifo_res(pak, dsc, base, h, "H"))
    linha_base = bb_h[3]                    # primeira linha abaixo da tinta
    alt_h = bb_h[3] - bb_h[1]
    bb_ah = alta(fonte, "H").getbbox()
    fy = alt_h / (bb_ah[3] - bb_ah[1])
    topo_x = tinta(glifo_res(pak, dsc, base, h, "x"))[1]  # topo das minúsculas

    glifos = []
    for c in LETRAS:
        b = BASE[c]
        g = glifo_res(pak, dsc, base, h, b).copy()
        if b == "i":  # tira o pingo do i
            ImageDraw.Draw(g).rectangle((0, 0, g.size[0], topo_x - 1), fill=0)
        a_c, a_b = alta(fonte, c), alta(fonte, b)
        bb_b = a_b.getbbox()
        fx = g.size[0] / (bb_b[2] - bb_b[0])
        marca = ImageChops.subtract(a_c, a_b)
        bb_m = marca.getbbox()
        if not bb_m:
            raise SystemExit(f"sem acento em {c!r}")
        m = marca.crop(bb_m)
        mw = max(1, round(m.size[0] * fx))
        mh = max(1, round(m.size[1] * fy))
        m = m.resize((mw, mh), Image.BOX)
        x = round((bb_m[0] - bb_b[0]) * fx)
        y = linha_base - round((int(S * 1.4) - bb_m[1]) * fy)
        if b.isupper() and y < 0:      # maiúscula: o acento precisa caber na caixa
            y = 0
        esq = min(0, x)
        larg = max(g.size[0], x + mw) - esq
        out = Image.new("L", (larg, h))
        out.paste(g, (-esq, 0))
        camada = Image.new("L", (larg, h))
        camada.paste(m, (x - esq, y))
        glifos.append(ImageChops.lighter(out, camada))
    return glifos


def c_fonte(nome_c, h, glifos):
    linhas = []
    dsc = []
    idx = 0
    for c, g in zip(LETRAS, glifos):
        w = g.size[0]
        dados = g.tobytes()
        dsc.append(f"  {{.w_px = {w},\t.glyph_index = {idx}}},\t/* 0x{PRIMEIRO + LETRAS.index(c):02X} = {c} */")
        linhas.append(f"  /* {c} */")
        for y in range(h):
            linhas.append("  " + ", ".join(f"0x{v:02X}" for v in dados[y * w:(y + 1) * w]) + ",")
        idx += w * h
    ultimo = PRIMEIRO + len(LETRAS) - 1
    return f"""
static const uint8_t {nome_c}_bitmap[] =
{{
{chr(10).join(linhas)}
}};

static const lv_font_glyph_dsc_t {nome_c}_dsc[] =
{{
{chr(10).join(dsc)}
}};

lv_font_t {nome_c} =
{{
    .unicode_first = 0x{PRIMEIRO:02X},
    .unicode_last = 0x{ultimo:02X},
    .h_px = {h},
    .glyph_bitmap = {nome_c}_bitmap,
    .glyph_dsc = {nome_c}_dsc,
    .glyph_cnt = {len(LETRAS)},
    .unicode_list = NULL,
    .get_bitmap = lv_font_get_bitmap_continuous,
    .get_width = lv_font_get_width_continuous,
    .bpp = 8,
    .monospace = 0,
    .next_page = NULL,
}};
"""


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 1
    pak = Path(sys.argv[1]).read_bytes()
    ttf = sys.argv[2]
    fonte = ImageFont.truetype(ttf, S)
    corpo = []
    for nome, base, h in TAMANHOS:
        glifos = gerar_tamanho(pak, fonte, nome, base, h)
        corpo.append(c_fonte(f"rhboot_pt_{h}", h, glifos))
    texto = (
        "/*\n"
        " * RH Boot: letras acentuadas do português (0x80..0x98) para as fontes Inter UI do Nyx.\n"
        " * GERADO por rhpack/apps/rhboot/rhboot_fonte.py. Não edite à mão.\n"
        " * Letra-base: res.pak do hekate. Acentos: Inter UI 2.5 (rsms/inter, SIL OFL 1.1,\n"
        " * ver rhboot_fonte_pt-OFL.txt).\n"
        f" * Letras: {LETRAS}\n"
        " */\n\n"
        '#include <libs/lvgl/lv_misc/lv_font.h>\n'
        + "".join(corpo)
    )
    SAIDA.write_text(texto, encoding="utf-8")
    print(f"gravado {SAIDA} ({len(LETRAS)} letras x {len(TAMANHOS)} tamanhos)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
