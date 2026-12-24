#!/usr/bin/env python3
"""vecmap.py — desenha mosaicos raster para o cartão SD a partir de mosaicos
vectoriais Protomaps (.pmtiles, dados OpenStreetMap, licença ODbL).

Os mosaicos saem já no estilo escuro do FieldDeck, em JPEG 256×256
(DESTINO/{z}/{x}/{y}.jpg): copie DESTINO para /maps no cartão.

    pmtiles extract https://build.protomaps.com/AAAAMMDD.pmtiles pt.pmtiles \\
        --bbox=-9.6,36.9,-6.1,42.2 --maxzoom=14
    vecmap.py pt.pmtiles maps/ --minzoom 8 --maxzoom 14

Precisa de: pip install pmtiles mapbox-vector-tile pillow
Atribuição obrigatória dos dados: © OpenStreetMap contributors.
"""
import argparse
import gzip
import os
import sys
from multiprocessing import Pool

import mapbox_vector_tile as mvt
from PIL import Image, ImageDraw, ImageFont
from pmtiles.reader import MmapSource, Reader, all_tiles

SS = 2            # super-amostragem (anti-aliasing)
S = 256 * SS
EXT = 4096

# ── paleta (escura, a combinar com a interface) ──
C_WATER = (20, 40, 60)
C_EARTH = (25, 29, 35)
C_FOREST = (24, 40, 31)
C_PARK = (27, 45, 33)
C_FARM = (30, 33, 33)
C_URBAN = (36, 38, 45)
C_INDUSTRY = (40, 37, 43)
C_SAND = (44, 41, 33)
C_BUILDING = (46, 48, 57)
C_HIGHWAY = (196, 126, 58)
C_MAJOR = (150, 150, 160)
C_MINOR = (82, 86, 95)
C_PATH = (66, 70, 78)
C_RAIL = (105, 100, 115)
C_FERRY = (60, 95, 125)
C_COUNTRY = (150, 120, 170)
C_REGION = (90, 80, 105)
C_LABEL = (225, 228, 234)
C_LABEL_DIM = (165, 170, 180)
C_LABEL_WATER = (110, 150, 190)
C_HALO = (13, 16, 21)

LANDUSE = {
    "forest": C_FOREST, "wood": C_FOREST, "nature_reserve": None, "national_park": None,
    "park": C_PARK, "grass": C_PARK, "garden": C_PARK, "golf_course": C_PARK, "cemetery": C_PARK,
    "recreation_ground": C_PARK, "pitch": C_PARK, "allotments": C_PARK, "meadow": C_FARM,
    "scrub": C_FARM, "grassland": C_FARM, "farmland": C_FARM, "orchard": C_FARM, "vineyard": C_FARM,
    "residential": C_URBAN, "commercial": C_URBAN, "retail": C_URBAN, "school": C_URBAN,
    "university": C_URBAN, "hospital": C_URBAN, "pedestrian": C_URBAN, "military": C_INDUSTRY,
    "industrial": C_INDUSTRY, "railway": C_INDUSTRY, "aerodrome": C_INDUSTRY, "quarry": C_INDUSTRY,
    "beach": C_SAND, "sand": C_SAND, "bare_rock": C_SAND, "wetland": C_FOREST,
}

FONTS = "/usr/share/fonts/truetype/dejavu/"
_font_cache = {}


def font(px, bold=False):
    key = (px, bold)
    if key not in _font_cache:
        name = "DejaVuSans-Bold.ttf" if bold else "DejaVuSans.ttf"
        _font_cache[key] = ImageFont.truetype(os.path.join(FONTS, name), px * SS)
    return _font_cache[key]


def scale(pt):
    return (pt[0] * S / EXT, pt[1] * S / EXT)


def polygons(geom):
    t = geom["type"]
    if t == "Polygon":
        return [geom["coordinates"]]
    if t == "MultiPolygon":
        return geom["coordinates"]
    return []


def lines(geom):
    t = geom["type"]
    if t == "LineString":
        return [geom["coordinates"]]
    if t == "MultiLineString":
        return geom["coordinates"]
    if t in ("Polygon", "MultiPolygon"):  # contornos
        return [ring for poly in polygons(geom) for ring in poly]
    return []


def fill(img, geom, color):
    polys = polygons(geom)
    if not polys:
        return
    simple = all(len(p) == 1 for p in polys)
    if simple:
        d = ImageDraw.Draw(img)
        for p in polys:
            if len(p[0]) >= 3:
                d.polygon([scale(q) for q in p[0]], fill=color)
        return
    mask = Image.new("L", img.size, 0)
    d = ImageDraw.Draw(mask)
    for p in polys:
        if len(p[0]) >= 3:
            d.polygon([scale(q) for q in p[0]], fill=255)
        for hole in p[1:]:
            if len(hole) >= 3:
                d.polygon([scale(q) for q in hole], fill=0)
    img.paste(color, (0, 0), mask)


def stroke(d, geom, color, width, dash=None):
    w = max(1, int(round(width * SS)))
    for ln in lines(geom):
        pts = [scale(q) for q in ln]
        if len(pts) < 2:
            continue
        if not dash:
            d.line(pts, fill=color, width=w, joint="curve")
            continue
        on, off = dash[0] * SS, dash[1] * SS
        acc, drawing = 0.0, True
        for a, b in zip(pts, pts[1:]):
            seg = ((b[0] - a[0]) ** 2 + (b[1] - a[1]) ** 2) ** 0.5
            pos = 0.0
            while pos < seg:
                left = (on if drawing else off) - acc
                step = min(left, seg - pos)
                if drawing:
                    t0, t1 = pos / seg, (pos + step) / seg
                    d.line([(a[0] + (b[0] - a[0]) * t0, a[1] + (b[1] - a[1]) * t0),
                            (a[0] + (b[0] - a[0]) * t1, a[1] + (b[1] - a[1]) * t1)], fill=color, width=w)
                pos += step
                acc += step
                if acc >= (on if drawing else off) - 1e-6:
                    acc, drawing = 0.0, not drawing


def road_style(kind, detail, z):
    if kind == "highway":
        return C_HIGHWAY, 0.8 if z <= 7 else 1.2 if z <= 10 else 2.2 if z <= 12 else 3.2
    if kind == "major_road":
        if z <= 8 and detail not in ("trunk", "primary"):
            return None
        return C_MAJOR, 0.6 if z <= 9 else 1.0 if z <= 11 else 1.8 if z <= 13 else 2.6
    if kind == "minor_road":
        if z < 12:
            return None
        return C_MINOR, 0.8 if z <= 13 else 1.6
    if kind == "path":
        return (C_PATH, 0.8) if z >= 14 else None
    if kind == "rail":
        return (C_RAIL, 0.8) if z >= 9 else None
    if kind == "ferry":
        return (C_FERRY, 0.8) if z >= 8 else None
    return None


def visible(props, z):
    mz = props.get("min_zoom")
    return mz is None or mz <= z + 0.5


def render(z, data):
    if data[:2] == b"\x1f\x8b":
        data = gzip.decompress(data)
    t = mvt.decode(data, default_options={"y_coord_down": True})
    img = Image.new("RGB", (S, S), C_WATER)
    feats = lambda name: t.get(name, {}).get("features", [])

    for f in feats("earth"):
        if f["properties"].get("kind", "earth") == "earth":
            fill(img, f["geometry"], C_EARTH)
    for f in feats("landcover"):
        c = LANDUSE.get(f["properties"].get("kind"))
        if c:
            fill(img, f["geometry"], c)
    for f in sorted(feats("landuse"), key=lambda f: f["properties"].get("sort_rank", 0)):
        if not visible(f["properties"], z):
            continue
        c = LANDUSE.get(f["properties"].get("kind"))
        if c:
            fill(img, f["geometry"], c)
    for f in feats("water"):
        if f["geometry"]["type"] in ("Polygon", "MultiPolygon"):
            fill(img, f["geometry"], C_WATER)
    d = ImageDraw.Draw(img)
    for f in feats("water"):
        p = f["properties"]
        if f["geometry"]["type"] in ("LineString", "MultiLineString") and z >= 10 and visible(p, z):
            stroke(d, f["geometry"], C_WATER, 1.0 if p.get("kind") == "river" else 0.6)
    if z >= 14:
        for f in feats("buildings"):
            fill(img, f["geometry"], C_BUILDING)
        d = ImageDraw.Draw(img)
    roads = []
    for f in feats("roads"):
        p = f["properties"]
        if not visible(p, z):
            continue
        st = road_style(p.get("kind"), p.get("kind_detail"), z)
        if st:
            roads.append((p.get("sort_rank", 0), f, st))
    for _, f, (c, w) in sorted(roads, key=lambda r: r[0]):
        if f["properties"].get("kind") in ("rail", "ferry"):
            stroke(d, f["geometry"], c, w, dash=(4, 3))
        else:
            stroke(d, f["geometry"], c, w)
    for f in feats("boundaries"):
        p = f["properties"]
        lvl = p.get("kind")
        if lvl == "country":
            stroke(d, f["geometry"], C_COUNTRY, 1.2 if z >= 6 else 0.8, dash=(6, 3))
        elif lvl == "region" and z >= 6:
            stroke(d, f["geometry"], C_REGION, 0.8, dash=(3, 3))

    img = img.resize((256, 256), Image.LANCZOS)
    labels(img, t, z)
    return img


def labels(img, t, z):
    """Nomes das terras, só os que cabem inteiros no mosaico e sem se sobreporem."""
    d = ImageDraw.Draw(img)
    cand = []
    for f in t.get("places", {}).get("features", []):
        p = f["properties"]
        name = p.get("name")
        if not name or f["geometry"]["type"] != "Point" or not visible(p, z):
            continue
        kind = p.get("kind")
        rank = p.get("population_rank", 0) or 0
        if kind == "country":
            if z > 7:
                continue
            size, bold, col, pri = (11 if z <= 4 else 12), True, C_LABEL_DIM, 100
        elif kind == "region":
            if z < 6 or z > 9:
                continue
            size, bold, col, pri = 10, False, C_LABEL_DIM, 50
        elif kind == "locality":
            big = rank >= 10
            size = 12 if big and z >= 8 else 11 if rank >= 8 else 10
            bold, col, pri = big, C_LABEL, 60 + rank
        elif kind in ("neighbourhood", "macrohood"):
            if z < 13:
                continue
            size, bold, col, pri = 10, False, C_LABEL_DIM, 10 + rank
        else:
            continue
        x, y = f["geometry"]["coordinates"]
        cand.append((pri, name, x * 256 / EXT, y * 256 / EXT, size, bold, col, kind))
    cand.sort(key=lambda c: -c[0])
    boxes = []
    for pri, name, x, y, size, bold, col, kind in cand[:24]:
        fnt = ImageFont.truetype(os.path.join(FONTS, "DejaVuSans-Bold.ttf" if bold else "DejaVuSans.ttf"), size)
        w = d.textlength(name, font=fnt)
        h = size + 2
        dot = kind == "locality"
        bx = (x - w / 2, y - h - (3 if dot else -h / 2), x + w / 2, y - (3 if dot else -h / 2))
        if bx[0] < 2 or bx[1] < 2 or bx[2] > 254 or bx[3] > 254:
            continue
        if any(not (bx[2] + 3 < o[0] or bx[0] - 3 > o[2] or bx[3] + 2 < o[1] or bx[1] - 2 > o[3]) for o in boxes):
            continue
        boxes.append(bx)
        if dot:
            r = 2 if pri >= 70 else 1.5
            d.ellipse((x - r, y - r, x + r, y + r), fill=col, outline=C_HALO)
        d.text((x, bx[3]), name, font=fnt, fill=col, anchor="ms", stroke_width=2, stroke_fill=C_HALO)


def work(args):
    (z, x, y), data, dst, quality = args
    out = os.path.join(dst, str(z), str(x), f"{y}.jpg")
    if os.path.exists(out):
        return 0
    os.makedirs(os.path.dirname(out), exist_ok=True)
    try:
        render(z, data).save(out, "JPEG", quality=quality, optimize=True)
    except Exception as e:  # um mosaico estragado não pára o resto
        print(f"\n{z}/{x}/{y}: {e}", file=sys.stderr)
        return 0
    return 1


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("src")
    ap.add_argument("dst")
    ap.add_argument("--minzoom", type=int, default=1)
    ap.add_argument("--maxzoom", type=int, default=14)
    ap.add_argument("--quality", type=int, default=82)
    ap.add_argument("--jobs", type=int, default=os.cpu_count())
    a = ap.parse_args()
    with open(a.src, "rb") as f:
        src = MmapSource(f)

        def gen():
            for zxy, data in all_tiles(src):
                if a.minzoom <= zxy[0] <= a.maxzoom:
                    yield zxy, data, a.dst, a.quality

        n = 0
        with Pool(a.jobs) as pool:
            for i, k in enumerate(pool.imap_unordered(work, gen(), chunksize=16)):
                n += k
                if i % 500 == 0:
                    print(f"\r{a.src}: {i} mosaicos", end="", flush=True)
        print(f"\r{a.src}: {n} mosaicos novos em {a.dst}")


if __name__ == "__main__":
    main()
