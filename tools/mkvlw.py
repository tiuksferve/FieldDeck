#!/usr/bin/env python3
"""mkvlw.py — converte um TTF numa fonte suavizada VLW (formato Processing/LovyanGFX)
e escreve-a como array C para ir dentro do firmware.

Uso: mkvlw.py fonte.ttf tamanho nome_c saida.h
Só entram os glifos que a fonte tem: ASCII, Latin-1 e alguns símbolos da interface.
"""
import struct
import sys

from PIL import ImageFont

CHARS = [*range(0x20, 0x7F), *range(0xA0, 0x100),
         0x2013, 0x2014, 0x2022, 0x2026, 0x2190, 0x2191, 0x2192, 0x2193, 0x2194,
         0x2195, 0x2713, 0x25B2, 0x25BC, 0x25C0, 0x25B6, 0x2264, 0x2265, 0x2212]


def glyph_ok(font, ch):
    # glifo em falta = mesmo bitmap que um carácter privado que nenhuma fonte tem
    if ch < 0x100:
        return True
    a, b = font.getmask(chr(ch)), font.getmask(chr(0xE000))
    return (a.size, bytes(a)) != (b.size, bytes(b))


def main():
    ttf, size, name, out = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
    font = ImageFont.truetype(ttf, size)
    asc, desc = font.getmetrics()
    glyphs, bitmaps = [], []
    for ch in CHARS:
        if not glyph_ok(font, ch):
            continue
        s = chr(ch)
        mask, offset = font.getmask2(s, mode="L")
        w, h = mask.size
        bbox = font.getbbox(s)
        adv = int(round(font.getlength(s)))
        if ch == 0x20 or w == 0 or h == 0:
            w = h = 0
            data = b""
            dy = dx = 0
        else:
            data = bytes(mask)
            dx = offset[0]
            dy = asc - offset[1]  # topExtent: da linha de base para cima
        glyphs.append((ch, h, w, adv, dy, dx))
        bitmaps.append(data)
    blob = struct.pack(">6i", len(glyphs), 11, size, 0, asc, desc)
    for g in glyphs:
        blob += struct.pack(">7i", *g, 0)
    for b in bitmaps:
        blob += b
    with open(out, "w") as f:
        f.write(f"// Gerado por tools/mkvlw.py a partir de {ttf.split('/')[-1]} ({size} px). Não editar.\n")
        f.write("#pragma once\n#include <stdint.h>\n")
        f.write(f"static const uint8_t {name}[{len(blob)}] = {{\n")
        for i in range(0, len(blob), 24):
            f.write("  " + ",".join(str(x) for x in blob[i:i + 24]) + ",\n")
        f.write("};\n")
    print(f"{out}: {len(glyphs)} glifos, {len(blob)} bytes")


if __name__ == "__main__":
    main()
