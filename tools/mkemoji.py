#!/usr/bin/env python3
"""mkemoji.py — gera src/ui/emoji_data.h a partir dos PNG do Twemoji (72x72).

Os tipos de letra Inter não têm emoji: o FieldDeck desenha-os a partir destas
imagens pequenas, guardadas no firmware. Entram os emoji de um só código, as
bandeiras (par de indicadores regionais) e as teclas 0-9 # * (tecla + U+20E3).
Os tons de pele e as sequências com ZWJ desenham-se com o emoji de base.

Cada emoji: SIZE×SIZE píxeis RGB565 + alfa de 4 bits (2 píxeis por byte).

Uso: mkemoji.py twemoji/assets/72x72 src/ui/emoji_data.h [--size 14]
Twemoji: gráficos © Twitter/X e colaboradores, CC-BY 4.0 (github.com/jdecked/twemoji).
"""
import argparse
import os

from PIL import Image

RI0, RI1 = 0x1F1E6, 0x1F1FF


def key_of(name):
    cps = [int(c, 16) for c in name.split("-") if c.lower() != "fe0f"]
    if len(cps) == 1:
        return cps[0]
    if len(cps) == 2 and all(RI0 <= c <= RI1 for c in cps):
        return 0x80000000 | (cps[0] - RI0) << 8 | (cps[1] - RI0)
    if len(cps) == 2 and cps[1] == 0x20E3 and cps[0] < 0x80:
        return 0x40000000 | cps[0]
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("src")
    ap.add_argument("dst")
    ap.add_argument("--size", type=int, default=14)
    a = ap.parse_args()
    S = a.size
    glyphs = {}
    for f in sorted(os.listdir(a.src)):
        if not f.endswith(".png"):
            continue
        k = key_of(f[:-4])
        if k is None or k in glyphs:
            continue
        img = Image.open(os.path.join(a.src, f)).convert("RGBA").resize((S, S), Image.LANCZOS)
        px = img.load()
        rgb, alpha = [], []
        for y in range(S):
            for x in range(S):
                r, g, b, al = px[x, y]
                rgb.append(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3))
                alpha.append(min(15, (al + 8) // 17))
        nib = []
        for i in range(0, len(alpha), 2):
            lo = alpha[i]
            hi = alpha[i + 1] if i + 1 < len(alpha) else 0
            nib.append(lo | hi << 4)
        glyphs[k] = (rgb, nib)
    keys = sorted(glyphs)
    with open(a.dst, "w") as o:
        o.write("// emoji_data.h — gerado por tools/mkemoji.py; não editar à mão.\n")
        o.write("// Twemoji (github.com/jdecked/twemoji), gráficos CC-BY 4.0.\n#pragma once\n#include <stdint.h>\n\n")
        o.write(f"static constexpr int EMOJI_SIZE = {S};\nstatic constexpr int EMOJI_COUNT = {len(keys)};\n")
        o.write("static const uint32_t EMOJI_KEYS[] = {\n")
        for i in range(0, len(keys), 8):
            o.write("  " + ", ".join(f"0x{k:08x}" for k in keys[i:i + 8]) + ",\n")
        o.write("};\n// por emoji: S*S uint16 RGB565\nstatic const uint16_t EMOJI_RGB[] = {\n")
        for k in keys:
            rgb = glyphs[k][0]
            o.write("  " + ",".join(f"0x{v:04x}" for v in rgb) + ",\n")
        o.write("};\n// por emoji: S*S/2 bytes de alfa (4 bits, píxel par no nibble baixo)\nstatic const uint8_t EMOJI_ALPHA[] = {\n")
        for k in keys:
            o.write("  " + ",".join(str(v) for v in glyphs[k][1]) + ",\n")
        o.write("};\n")
    print(f"{len(keys)} emoji de {S}px em {a.dst}")


if __name__ == "__main__":
    main()
