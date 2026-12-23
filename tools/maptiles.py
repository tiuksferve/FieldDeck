#!/usr/bin/env python3
"""maptiles.py — prepara mosaicos de mapa ({z}/{x}/{y}.png) para o cartão SD do T-Deck.

Converte para o estilo escuro do FieldDeck (inverte a luminância mantendo os tons:
a água continua azul, os parques verdes) e grava em JPEG, que o ESP32 descodifica
mais depressa do que PNG.

Uso: maptiles.py ORIGEM DESTINO [--light] [--png]
     DESTINO fica com DESTINO/{z}/{x}/{y}.jpg — copia-o para /maps no cartão.

Os mosaicos têm de vir de uma fonte que permita uso offline (por exemplo gerados
por ti a partir de dados OSM, ou de um serviço com licença para isso). Respeita a
política de uso de tile.openstreetmap.org: não é para downloads em massa.
"""
import argparse
import colorsys
import os
import sys

from PIL import Image

BG = (13, 16, 21)


def dark(img):
    img = img.convert("RGB")
    px = img.load()
    w, h = img.size
    cache = {}
    for y in range(h):
        for x in range(w):
            c = px[x, y]
            out = cache.get(c)
            if out is None:
                r, g, b = (v / 255 for v in c)
                hh, ll, ss = colorsys.rgb_to_hls(r, g, b)
                ll = 1.0 - ll                    # claro ↔ escuro
                ll = 0.06 + ll * 0.62            # sem pretos nem brancos puros
                ss *= 0.55                       # cores mais calmas
                r, g, b = colorsys.hls_to_rgb(hh, ll, ss)
                out = tuple(int(v * 255 * 0.85 + bg * 0.15) for v, bg in zip((r, g, b), BG))
                cache[c] = out
            px[x, y] = out
    return img


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("src")
    ap.add_argument("dst")
    ap.add_argument("--light", action="store_true", help="manter as cores originais")
    ap.add_argument("--png", action="store_true", help="gravar PNG em vez de JPEG")
    a = ap.parse_args()
    n = 0
    for root, _, files in os.walk(a.src):
        for f in files:
            if not f.lower().endswith((".png", ".jpg", ".jpeg")):
                continue
            rel = os.path.relpath(os.path.join(root, f), a.src)
            img = Image.open(os.path.join(root, f))
            if not a.light:
                img = dark(img)
            out = os.path.join(a.dst, os.path.splitext(rel)[0] + (".png" if a.png else ".jpg"))
            os.makedirs(os.path.dirname(out), exist_ok=True)
            if a.png:
                img.convert("RGB").save(out, optimize=True)
            else:
                img.convert("RGB").save(out, quality=82, optimize=True)
            n += 1
    print(f"{n} mosaicos em {a.dst}", file=sys.stderr)


if __name__ == "__main__":
    main()
