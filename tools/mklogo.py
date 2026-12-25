#!/usr/bin/env python3
"""Gera src/ui/mpowered_logo.h a partir do logótipo oficial "M-Powered"
(github.com/meshtastic/design, pasta "Meshtastic Powered Logo"), sem o alterar:
só é reduzido e convertido para RGB565 com alfa de 4 bits.

O logótipo M-Powered pode ser usado sem autorização por projetos compatíveis
(regras de marca em meshtastic.org/docs/legal/licensing-and-trademark/).

Uso: python3 tools/mklogo.py <pasta do repositório meshtastic/design>
"""
import os
import sys

from PIL import Image

SIZES = [("MPWR_BIG", 28), ("MPWR_SMALL", 14)]  # altura em píxeis (largura proporcional)


def rgb565(r, g, b):
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    src = os.path.join(sys.argv[1], "Meshtastic Powered Logo", "M-Powered_Landscape.png")
    im = Image.open(src).convert("RGBA")
    out = ["// mpowered_logo.h — gerado por tools/mklogo.py; não editar à mão.",
           "// Logótipo \"M-Powered\" oficial (github.com/meshtastic/design), só reduzido.",
           "// Indica compatibilidade; não implica aprovação nem patrocínio do projeto.",
           "#pragma once", "#include <stdint.h>", ""]
    for name, h in SIZES:
        w = round(im.width * h / im.height)
        sm = im.resize((w, h), Image.LANCZOS)
        raw = sm.tobytes()
        px = [tuple(raw[i:i + 4]) for i in range(0, len(raw), 4)]
        rgb = [rgb565(r, g, b) for r, g, b, a in px]
        al = [min(15, (a + 8) // 17) for r, g, b, a in px]
        if len(al) % 2:
            al.append(0)
        packed = [al[i] | (al[i + 1] << 4) for i in range(0, len(al), 2)]
        out.append(f"static constexpr int {name}_W = {w}, {name}_H = {h};")
        out.append(f"static const uint16_t {name}_RGB[] = {{")
        for i in range(0, len(rgb), 12):
            out.append("  " + ", ".join(f"0x{v:04x}" for v in rgb[i:i + 12]) + ",")
        out.append("};")
        out.append(f"static const uint8_t {name}_ALPHA[] = {{")
        for i in range(0, len(packed), 16):
            out.append("  " + ", ".join(f"0x{v:02x}" for v in packed[i:i + 16]) + ",")
        out.append("};")
        out.append("")
    dst = os.path.join(os.path.dirname(__file__), "..", "src", "ui", "mpowered_logo.h")
    with open(dst, "w") as f:
        f.write("\n".join(out))
    print("escrito", os.path.normpath(dst))


if __name__ == "__main__":
    main()
