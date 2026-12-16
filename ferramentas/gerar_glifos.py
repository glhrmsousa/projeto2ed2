#!/usr/bin/env python3
"""Gera src/glifos.h a partir da Noto Sans (requer Pillow).

As setas e o sinal de menos vem da DejaVu Sans: a Noto Sans nao os tem.
"""
import sys
from PIL import Image, ImageDraw, ImageFont

NOTO = "/usr/share/fonts/truetype/noto/NotoSans-Medium.ttf"
DEJAVU = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
SETAS = "→←↑↓−"
TEXTO = "".join(map(chr, range(32, 127))) + "áâãàéêíóôõúçÁÂÃÀÉÊÍÓÔÕÚÇºª×·" + SETAS
BASE, ALT = 15, 19  # linha de base e altura da celula
noto, dejavu = ImageFont.truetype(NOTO, 15), ImageFont.truetype(DEJAVU, 15)
codigos = sorted(map(ord, TEXTO))
fontes = [dejavu if chr(c) in SETAS else noto for c in codigos]
largs = [round(f.getlength(chr(c))) for c, f in zip(codigos, fontes)]
larg = max(largs) + 2  # 1 pixel de folga de cada lado


def numeros(f, nome, tipo, valores, por_linha):
    f.write(f"static const unsigned {tipo} {nome} = {{\n")
    for i in range(0, len(valores), por_linha):
        f.write("    " + ",".join(map(str, valores[i:i + por_linha])) + ",\n")
    f.write("};\n\n")


with open(sys.argv[1], "w") as f:
    f.write("/* Gerado por ferramentas/gerar_glifos.py (Noto Sans e DejaVu Sans). */\n")
    f.write(f"#define GLIFO_L {larg}\n#define GLIFO_A {ALT}\n")
    f.write(f"#define GLIFOS {len(codigos)}\n\n")
    numeros(f, "glifo_codigos[GLIFOS]", "short", codigos, 12)
    f.write("/* Avanco de cada glifo, em pixels. */\n")
    numeros(f, "glifo_larguras[GLIFOS]", "char", largs, 20)
    nibs = []
    for c, fonte in zip(codigos, fontes):
        im = Image.new("L", (larg, ALT))
        ImageDraw.Draw(im).text((1, BASE), chr(c), 255, font=fonte, anchor="ls")
        nibs += [p // 17 for p in im.tobytes()]
    if len(nibs) % 2:
        nibs.append(0)
    b = [nibs[i] << 4 | nibs[i + 1] for i in range(0, len(nibs), 2)]
    f.write("/* Opacidade de cada pixel, de 0 a 15, dois por byte. */\n")
    numeros(f, "glifo_pixels[]", "char", b, 20)
