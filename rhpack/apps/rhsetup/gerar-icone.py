#!/usr/bin/env python3
"""Gera o ícone do RH Setup (256x256, JPEG) com as cores do RH (as mesmas do RH Launcher).

    python3 gerar-icone.py   -> icon.jpg
Precisa do Pillow e da fonte DejaVu Sans Bold (ou $RHL_FONTE_ICONE).
"""
import os
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

AQUI = Path(__file__).resolve().parent
FONTE = os.environ.get("RHL_FONTE_ICONE", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf")
FUNDO, AZUL, BRANCO, AZUL_CL = (0x12, 0x16, 0x1C), (0x4B, 0x8D, 0xF8), (0xF2, 0xF2, 0xF2), (0x8F, 0xB9, 0xFF)


def icone() -> Image.Image:
    esc = 4  # desenha grande e reduz (bordas lisas)
    t = 256 * esc
    img = Image.new("RGB", (t, t), FUNDO)
    d = ImageDraw.Draw(img)
    m = 28 * esc
    d.rounded_rectangle([m, m, t - m, t - m], radius=40 * esc, fill=AZUL)
    rh = ImageFont.truetype(FONTE, 104 * esc)
    d.text((t / 2, t / 2 - 18 * esc), "RH", font=rh, fill=BRANCO, anchor="mm")
    # três passos (bolinhas ligadas por uma linha), sugerindo o assistente de 3 telas
    r, esp = 12 * esc, 44 * esc
    yc = t - m - 44 * esc
    d.line([t / 2 - esp, yc, t / 2 + esp, yc], fill=AZUL_CL, width=6 * esc)
    for i in range(3):
        xc = t / 2 + (i - 1) * esp
        d.ellipse([xc - r, yc - r, xc + r, yc + r], fill=BRANCO if i == 0 else AZUL_CL)
    return img.resize((256, 256), Image.LANCZOS)


def main() -> int:
    destino = AQUI / "icon.jpg"
    icone().save(destino, "JPEG", quality=92, subsampling=0)
    print(destino, Image.open(destino).size)
    return 0


if __name__ == "__main__":
    sys.exit(main())
