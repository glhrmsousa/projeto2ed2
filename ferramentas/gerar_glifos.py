#!/usr/bin/env python3
"""Gera src/glifos.h a partir da DejaVu Sans Mono (requer Pillow)."""
import sys
from PIL import Image, ImageDraw, ImageFont

CAMINHO = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"
TEXTO = "".join(map(chr, range(32, 127))) + "áâãàéêíóôõúçÁÂÃÀÉÊÍÓÔÕÚÇºª×·→←↑↓▶◀"
fonte = ImageFont.truetype(CAMINHO, 15)
larg = round(fonte.getlength("M"))
sobe, desce = fonte.getmetrics()
alt = sobe + desce
codigos = sorted(map(ord, TEXTO))

with open(sys.argv[1], "w") as f:
    f.write("/* Gerado por ferramentas/gerar_glifos.py (DejaVu Sans Mono). */\n")
    f.write(f"#define GLIFO_L {larg}\n#define GLIFO_A {alt}\n")
    f.write(f"#define GLIFOS {len(codigos)}\n\n")
    f.write("static const unsigned short glifo_codigos[GLIFOS] = {\n")
    for i in range(0, len(codigos), 12):
        f.write("    " + ", ".join(map(str, codigos[i:i + 12])) + ",\n")
    f.write("};\n\n/* Opacidade de cada pixel, de 0 a 15, dois por byte. */\n")
    f.write("static const unsigned char glifo_pixels[] = {\n")
    nibs = []
    for c in codigos:
        im = Image.new("L", (larg, alt))
        ImageDraw.Draw(im).text((0, 0), chr(c), 255, font=fonte)
        nibs += [p // 17 for p in im.tobytes()]
    if len(nibs) % 2:
        nibs.append(0)
    b = [nibs[i] << 4 | nibs[i + 1] for i in range(0, len(nibs), 2)]
    for i in range(0, len(b), 20):
        f.write("    " + ",".join(map(str, b[i:i + 20])) + ",\n")
    f.write("};\n")
