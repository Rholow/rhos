#!/usr/bin/env python3
"""Gera o ícone do RH Launcher (256x256, JPEG) com as cores do RH.

    python3 gerar-icone.py            -> icon.jpg (ícone do hbmenu.nro)
                                         forwarder/icon.jpg (ícone do forwarder .nsp, prompt 5b)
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
    # três "apps" pequenos embaixo, sugerindo a lista do launcher
    lado, esp = 22 * esc, 12 * esc
    x0 = t / 2 - (3 * lado + 2 * esp) / 2
    y0 = t - m - 56 * esc
    for i in range(3):
        x = x0 + i * (lado + esp)
        d.rounded_rectangle([x, y0, x + lado, y0 + lado], radius=6 * esc,
                            fill=BRANCO if i == 0 else AZUL_CL)
    return img.resize((256, 256), Image.LANCZOS)


def main() -> int:
    img = icone()
    for destino in (AQUI / "icon.jpg", AQUI / "forwarder" / "icon.jpg"):
        destino.parent.mkdir(exist_ok=True)
        img.save(destino, "JPEG", quality=92, subsampling=0)
        print(destino, Image.open(destino).size)
    return 0


if __name__ == "__main__":
    sys.exit(main())
