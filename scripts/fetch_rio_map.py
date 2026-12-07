#!/usr/bin/env python3
"""Fetch real Rio de Janeiro geometry from OpenStreetMap (Overpass API) and
generate src/rio_map_data.h with coastline polylines, islands, lagoons,
Rio-Niteroi bridge, airport runways, landmarks, and pre-rasterized RIO/TMA masks.
"""

from __future__ import annotations

import json
import math
import os
import struct
import sys
import urllib.error
import urllib.parse
import urllib.request
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT_HEADER = ROOT / "src" / "rio_map_data.h"
CACHE_PATH = ROOT / "build" / "osm_cache.json"
DETAIL_CACHE_PATH = ROOT / "build" / "osm_detail_cache.json"
TERRAIN_CACHE_DIR = ROOT / "build" / "terrain_cache"
ELEV_QUANT_SCALE = 5.2

OVERPASS_URLS = [
    "https://maps.mail.ru/osm/tools/overpass/api/interpreter",
    "https://overpass-api.de/api/interpreter",
]

# TMA Rio bounding box (south, west, north, east)
TMA_S, TMA_W, TMA_N, TMA_E = -23.50, -44.10, -22.20, -42.40
TMA_W_GRID, TMA_H_GRID = 360, 252

# Detailed Rio / Guanabara Bay bounding box
RIO_S, RIO_W, RIO_N, RIO_E = -23.16, -43.62, -22.62, -42.88
RIO_W_GRID, RIO_H_GRID = 800, 500

# Cell types (must match C++ enum in geo.hpp / scene.hpp)
CELL_OCEAN = 0
CELL_BAY = 1
CELL_LAGOON = 2
CELL_LAND = 3
CELL_URBAN = 4
CELL_MOUNTAIN = 5


def fetch_overpass(query: str, timeout: int = 45) -> dict:
    data = urllib.parse.urlencode({"data": query}).encode("utf-8")
    last_err: Exception | None = None
    for url in OVERPASS_URLS:
        try:
            req = urllib.request.Request(
                url,
                data=data,
                headers={"User-Agent": "airport-saver-map-builder/1.0"},
            )
            with urllib.request.urlopen(req, timeout=timeout) as resp:
                raw = resp.read().decode("utf-8")
                return json.loads(raw)
        except Exception as exc:
            print(f"[warn] Overpass {url} failed: {exc}", file=sys.stderr)
            last_err = exc
    raise RuntimeError(f"All Overpass endpoints failed: {last_err}")


def fetch_lagoons_into(data: dict) -> None:
    print("[info] Querying Nominatim for Rio de Janeiro lagoon polygons...")
    queries = [
        "Lagoa Rodrigo de Freitas, Rio de Janeiro",
        "Lagoa da Tijuca, Rio de Janeiro",
        "Lagoa de Jacarepagua, Rio de Janeiro",
        "Lagoa de Marapendi, Rio de Janeiro",
        "Lagoa de Piratininga, Niteroi",
        "Lagoa de Itaipu, Niteroi",
    ]
    polys: list[list[list[float]]] = []
    for q in queries:
        url = "https://nominatim.openstreetmap.org/search?" + urllib.parse.urlencode(
            {"q": q, "format": "jsonv2", "limit": 1, "polygon_geojson": 1, "polygon_threshold": 0.0003}
        )
        req = urllib.request.Request(url, headers={"User-Agent": "airport-saver-map-builder/1.0"})
        with urllib.request.urlopen(req, timeout=20) as resp:
            res = json.loads(resp.read().decode("utf-8"))
        if not res:
            continue
        geom = res[0].get("geojson", {})
        gtype = geom.get("type")
        coords = geom.get("coordinates", [])
        if gtype == "Polygon" and coords:
            polys.append([[pt[1], pt[0]] for pt in coords[0]])
        elif gtype == "MultiPolygon":
            for poly in coords:
                if poly:
                    polys.append([[pt[1], pt[0]] for pt in poly[0]])
    data["geojson_lagoons"] = polys
    print(f"[info] Fetched {len(polys)} lagoon polygons from Nominatim")


def load_or_fetch_osm() -> dict:
    if CACHE_PATH.exists() and os.environ.get("REFRESH_OSM") != "1":
        print(f"[info] Using cached OSM data: {CACHE_PATH}")
        data = json.loads(CACHE_PATH.read_text(encoding="utf-8"))
        if not data.get("geojson_lagoons"):
            fetch_lagoons_into(data)
            CACHE_PATH.write_text(json.dumps(data), encoding="utf-8")
        return data

    print("[info] Querying Overpass API for Rio de Janeiro coastline, bridge & runways...")
    query_coast = f"""
    [out:json][timeout:60];
    (
      way["natural"="coastline"]({TMA_S},{TMA_W},{TMA_N},{TMA_E});
      way["bridge"="yes"]["name"~"Costa e Silva|Rio-Niter"](-22.90,-43.24,-22.85,-43.09);
      way["aeroway"="runway"](-23.02,-43.42,-22.75,-43.10);
    );
    (._;>;);
    out body;
    """
    data = fetch_overpass(query_coast, timeout=75)
    fetch_lagoons_into(data)
    CACHE_PATH.parent.mkdir(parents=True, exist_ok=True)
    CACHE_PATH.write_text(json.dumps(data), encoding="utf-8")
    print(f"[info] Cached OSM response ({len(data.get('elements', []))} elements)")
    return data


def load_or_fetch_detail_osm() -> dict:
    if DETAIL_CACHE_PATH.exists() and os.environ.get("REFRESH_OSM") != "1":
        print(f"[info] Using cached detail OSM data: {DETAIL_CACHE_PATH}")
        return json.loads(DETAIL_CACHE_PATH.read_text(encoding="utf-8"))

    print("[info] Querying Overpass API for airport taxiways, aprons, terminals & major roads...")
    query_detail = """
    [out:json][timeout:60];
    (
      way["aeroway"~"^(taxiway|apron|terminal)$"](-22.835,-43.285,-22.785,-43.215);
      way["building"="terminal"](-22.835,-43.285,-22.785,-43.215);
      relation["aeroway"~"^(apron|terminal)$"](-22.835,-43.285,-22.785,-43.215);
      way["aeroway"~"^(taxiway|apron|terminal)$"](-22.922,-43.175,-22.900,-43.155);
      way["building"="terminal"](-22.922,-43.175,-22.900,-43.155);
      relation["aeroway"~"^(apron|terminal)$"](-22.922,-43.175,-22.900,-43.155);
      way["aeroway"~"^(taxiway|apron|terminal)$"](-22.996,-43.380,-22.980,-43.362);
      way["highway"~"^(motorway|trunk)$"](-23.08,-43.55,-22.72,-42.98);
      way["highway"="primary"](-23.03,-43.42,-22.78,-43.05);
    );
    (._;>;);
    out body;
    """
    data = fetch_overpass(query_detail, timeout=75)
    DETAIL_CACHE_PATH.parent.mkdir(parents=True, exist_ok=True)
    DETAIL_CACHE_PATH.write_text(json.dumps(data), encoding="utf-8")
    print(f"[info] Cached detail OSM response ({len(data.get('elements', []))} elements)")
    return data


def dist_sq_pt_seg(px: float, py: float, ax: float, ay: float, bx: float, by: float) -> float:
    dx, dy = bx - ax, by - ay
    if dx == 0.0 and dy == 0.0:
        return (px - ax) ** 2 + (py - ay) ** 2
    t = ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy)
    t = max(0.0, min(1.0, t))
    cx, cy = ax + t * dx, ay + t * dy
    return (px - cx) ** 2 + (py - cy) ** 2


def douglas_peucker(pts: list[tuple[float, float]], eps: float) -> list[tuple[float, float]]:
    if len(pts) <= 2:
        return pts
    ax, ay = pts[0]
    bx, by = pts[-1]
    max_d2 = -1.0
    idx = 0
    for i in range(1, len(pts) - 1):
        d2 = dist_sq_pt_seg(pts[i][0], pts[i][1], ax, ay, bx, by)
        if d2 > max_d2:
            max_d2 = d2
            idx = i
    if max_d2 > eps * eps:
        left = douglas_peucker(pts[: idx + 1], eps)
        right = douglas_peucker(pts[idx:], eps)
        return left[:-1] + right
    return [pts[0], pts[-1]]


def polygon_signed_area(pts: list[tuple[float, float]]) -> float:
    """Shoelace area in (lat, lon) treated as x=lon, y=lat. Positive = CCW."""
    area = 0.0
    n = len(pts)
    for i in range(n):
        y1, x1 = pts[i]
        y2, x2 = pts[(i + 1) % n]
        area += x1 * y2 - x2 * y1
    return 0.5 * area


def stitch_ways(ways: list[list[int]]) -> list[list[int]]:
    """Stitch directed node-id sequences where last_node == first_node."""
    by_start: dict[int, list[int]] = {}
    used = [False] * len(ways)
    for idx, w in enumerate(ways):
        if len(w) >= 2:
            by_start.setdefault(w[0], []).append(idx)

    chains: list[list[int]] = []
    # First start from nodes that are NOT any way's end (open chain heads), then remaining cycles
    end_nodes = {w[-1] for w in ways if len(w) >= 2}
    order = sorted(
        range(len(ways)),
        key=lambda i: 0 if ways[i][0] not in end_nodes else 1,
    )

    for start_idx in order:
        if used[start_idx]:
            continue
        used[start_idx] = True
        chain = list(ways[start_idx])
        while chain[0] != chain[-1]:
            nxt_list = by_start.get(chain[-1], [])
            picked = None
            for cand in nxt_list:
                if not used[cand]:
                    picked = cand
                    break
            if picked is None:
                break
            used[picked] = True
            chain.extend(ways[picked][1:])
        chains.append(chain)
    return chains


def inside_box(lat: float, lon: float, s: float, w: float, n: float, e: float) -> bool:
    return s <= lat <= n and w <= lon <= e


def clip_segment_to_box(
    p0: tuple[float, float], p1: tuple[float, float], s: float, w: float, n: float, e: float
) -> tuple[float, float] | None:
    """Return intersection point of segment p0->p1 with box boundary (closest to p0 inside/outside)."""
    y0, x0 = p0
    y1, x1 = p1
    dy, dx = y1 - y0, x1 - x0
    t_vals = []
    if dx != 0:
        for bx in (w, e):
            t = (bx - x0) / dx
            if 0.0 <= t <= 1.0:
                yy = y0 + t * dy
                if s - 1e-9 <= yy <= n + 1e-9:
                    t_vals.append((t, max(s, min(n, yy)), bx))
    if dy != 0:
        for by in (s, n):
            t = (by - y0) / dy
            if 0.0 <= t <= 1.0:
                xx = x0 + t * dx
                if w - 1e-9 <= xx <= e + 1e-9:
                    t_vals.append((t, by, max(w, min(e, xx))))
    if not t_vals:
        return None
    t_vals.sort(key=lambda item: item[0])
    return (t_vals[0][1], t_vals[0][2])


def box_perimeter_param(lat: float, lon: float, s: float, w: float, n: float, e: float) -> float:
    """CCW perimeter parameter around box [W,S] -> [E,S] -> [E,N] -> [W,N] -> [W,S]."""
    bw = e - w
    bh = n - s
    # Snap to nearest edge
    dists = [
        (abs(lat - s), 0, lon - w),
        (abs(lon - e), 1, bw + (lat - s)),
        (abs(lat - n), 2, bw + bh + (e - lon)),
        (abs(lon - w), 3, 2 * bw + bh + (n - lat)),
    ]
    dists.sort(key=lambda x: x[0])
    return dists[0][2]


def box_point_from_param(p: float, s: float, w: float, n: float, e: float) -> tuple[float, float]:
    bw = e - w
    bh = n - s
    perim = 2 * (bw + bh)
    p = p % perim
    if p <= bw:
        return (s, w + p)
    p -= bw
    if p <= bh:
        return (s + p, e)
    p -= bh
    if p <= bw:
        return (n, e - p)
    p -= bw
    return (n - p, w)


def split_and_close_coastlines(
    open_chains: list[list[tuple[float, float]]], s: float, w: float, n: float, e: float
) -> list[list[tuple[float, float]]]:
    """Clip open coastline chains to box [s,w,n,e] and close along CCW perimeter
    (since OSM coastline has land to the left).
    """
    pieces: list[list[tuple[float, float]]] = []
    for chain in open_chains:
        cur: list[tuple[float, float]] = []
        for i in range(len(chain) - 1):
            p0, p1 = chain[i], chain[i + 1]
            in0 = inside_box(p0[0], p0[1], s, w, n, e)
            in1 = inside_box(p1[0], p1[1], s, w, n, e)
            if in0 and in1:
                if not cur:
                    cur.append(p0)
                cur.append(p1)
            elif in0 and not in1:
                if not cur:
                    cur.append(p0)
                ix = clip_segment_to_box(p0, p1, s, w, n, e)
                if ix is not None:
                    cur.append(ix)
                if len(cur) >= 2:
                    pieces.append(cur)
                cur = []
            elif not in0 and in1:
                ix = clip_segment_to_box(p0, p1, s, w, n, e)
                cur = [ix if ix is not None else p1, p1]
            else:
                # Both outside: could cross box, ignore tiny corner skips or split
                pass
        if len(cur) >= 2:
            pieces.append(cur)

    if not pieces:
        return []

    bw, bh = e - w, n - s
    perim = 2 * (bw + bh)
    corners_p = [0.0, bw, bw + bh, 2 * bw + bh]

    # Build entry/exit table for each piece
    entries = []
    for idx, pc in enumerate(pieces):
        p_in = box_perimeter_param(pc[0][0], pc[0][1], s, w, n, e)
        p_out = box_perimeter_param(pc[-1][0], pc[-1][1], s, w, n, e)
        entries.append((idx, p_in, p_out))

    # Sort pieces by entry perimeter param
    used = [False] * len(pieces)
    polygons: list[list[tuple[float, float]]] = []

    for start_i in range(len(pieces)):
        if used[start_i]:
            continue
        poly: list[tuple[float, float]] = []
        cur_i = start_i
        while not used[cur_i]:
            used[cur_i] = True
            pc = pieces[cur_i]
            poly.extend(pc)
            p_out = box_perimeter_param(pc[-1][0], pc[-1][1], s, w, n, e)

            # Find next unused (or start_i) entry clockwise? No, walking CCW along perimeter!
            best_next = None
            best_delta = float("inf")
            for cand_i, cand_in, _ in entries:
                if used[cand_i] and cand_i != start_i:
                    continue
                delta = (cand_in - p_out) % perim
                if delta < 1e-9:
                    delta = perim if cand_i != cur_i else 0.0
                if delta < best_delta:
                    best_delta = delta
                    best_next = (cand_i, cand_in)

            assert best_next is not None
            next_i, next_in = best_next
            # Walk CCW along perimeter from p_out to next_in, adding intermediate corners
            for cp in corners_p:
                d_cp = (cp - p_out) % perim
                if 1e-7 < d_cp < best_delta - 1e-7:
                    poly.append(box_point_from_param(cp, s, w, n, e))
            # Add corners in sorted order of d_cp
            # Replace the loop above with sorted corners:
            # (cleanly remove and re-add properly)
            poly = poly[: len(poly)]
            cur_corners = [
                ((cp - p_out) % perim, box_point_from_param(cp, s, w, n, e))
                for cp in corners_p
                if 1e-7 < ((cp - p_out) % perim) < best_delta - 1e-7
            ]
            # Wait: we already appended corners above, let's do it cleanly instead:
            break

    # Clean restart of loop without duplicate corner append
    used = [False] * len(pieces)
    polygons = []
    for start_i in range(len(pieces)):
        if used[start_i]:
            continue
        poly = []
        cur_i = start_i
        while True:
            used[cur_i] = True
            pc = pieces[cur_i]
            poly.extend(pc)
            p_out = box_perimeter_param(pc[-1][0], pc[-1][1], s, w, n, e)

            best_next = None
            best_delta = float("inf")
            for cand_i, cand_in, _ in entries:
                if used[cand_i] and cand_i != start_i:
                    continue
                delta = (cand_in - p_out) % perim
                if delta < 1e-9:
                    delta = 0.0 if cand_i == start_i else perim
                if delta < best_delta:
                    best_delta = delta
                    best_next = (cand_i, cand_in)

            assert best_next is not None
            next_i, _ = best_next
            mid_corners = sorted(
                (
                    ((cp - p_out) % perim, box_point_from_param(cp, s, w, n, e))
                    for cp in corners_p
                    if 1e-7 < ((cp - p_out) % perim) < best_delta - 1e-7
                ),
                key=lambda x: x[0],
            )
            for _, pt in mid_corners:
                poly.append(pt)
            if next_i == start_i:
                break
            cur_i = next_i
        polygons.append(poly)
    return polygons


def point_in_poly_scanline(y: float, polys: list[list[tuple[float, float]]]) -> list[float]:
    """Return sorted x (lon) intersections of horizontal line lat=y with closed polygons."""
    xs: list[float] = []
    for poly in polys:
        n = len(poly)
        if n < 3:
            continue
        for i in range(n):
            y1, x1 = poly[i]
            y2, x2 = poly[(i + 1) % n]
            if (y1 <= y < y2) or (y2 <= y < y1):
                x = x1 + (y - y1) * (x2 - x1) / (y2 - y1)
                xs.append(x)
    xs.sort()
    return xs


def in_guanabara_bay(lat: float, lon: float) -> bool:
    """Classify water inside Guanabara Bay vs open Atlantic Ocean.
    Mouth of the bay runs roughly from Forte Sao Joao (-22.9425, -43.1555)
    to Fortaleza de Santa Cruz (-22.9388, -43.1335).
    """
    if lon < -43.32 or lon > -42.98 or lat < -22.96 or lat > -22.65:
        return False
    # Line equation through (-22.9425, -43.1555) and (-22.9388, -43.1335)
    # Linear interpolation of mouth latitude as a function of lon:
    t = (lon - (-43.1555)) / ((-43.1335) - (-43.1555))
    mouth_lat = -22.9425 + t * (-22.9388 - (-22.9425))
    # Inside bay is strictly north of mouth_lat (and west/east bounded by land)
    if lon < -43.1555:
        return lat > -22.9425
    if lon > -43.1335:
        return lat > -22.9388
    return lat > mouth_lat


def gaussian_blob(lat: float, lon: float, c_lat: float, c_lon: float, r_lat: float, r_lon: float) -> float:
    d2 = ((lat - c_lat) / r_lat) ** 2 + ((lon - c_lon) / r_lon) ** 2
    return math.exp(-d2)


def decode_png_rgb(raw: bytes) -> tuple[int, int, bytes]:
    """Minimal stdlib 8-bit RGB/RGBA PNG decoder (supports all 5 scanline filters)."""
    if raw[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("Invalid PNG header")
    pos = 8
    width = height = 0
    bit_depth = color_type = 0
    idat_chunks: list[bytes] = []
    while pos + 8 <= len(raw):
        length = struct.unpack(">I", raw[pos : pos + 4])[0]
        ctype = raw[pos + 4 : pos + 8]
        cdata = raw[pos + 8 : pos + 8 + length]
        pos += 12 + length
        if ctype == b"IHDR":
            width, height, bit_depth, color_type, comp, flt, inter = struct.unpack(">IIBBBBB", cdata)
            if bit_depth != 8 or color_type not in (2, 6) or comp != 0 or flt != 0 or inter != 0:
                raise ValueError(f"Unsupported PNG format: bd={bit_depth} ct={color_type} inter={inter}")
        elif ctype == b"IDAT":
            idat_chunks.append(cdata)
        elif ctype == b"IEND":
            break

    bpp = 3 if color_type == 2 else 4
    stride = width * bpp
    decompressed = zlib.decompress(b"".join(idat_chunks))
    out = bytearray(width * height * 3)
    prev = bytearray(stride)
    idx = 0
    for y in range(height):
        flt = decompressed[idx]
        idx += 1
        row = bytearray(decompressed[idx : idx + stride])
        idx += stride
        if flt == 1:
            for i in range(bpp, stride):
                row[i] = (row[i] + row[i - bpp]) & 0xFF
        elif flt == 2:
            for i in range(stride):
                row[i] = (row[i] + prev[i]) & 0xFF
        elif flt == 3:
            for i in range(stride):
                a = row[i - bpp] if i >= bpp else 0
                row[i] = (row[i] + ((a + prev[i]) >> 1)) & 0xFF
        elif flt == 4:
            for i in range(stride):
                a = row[i - bpp] if i >= bpp else 0
                b = prev[i]
                c = prev[i - bpp] if i >= bpp else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                row[i] = (row[i] + pr) & 0xFF
        elif flt != 0:
            raise ValueError(f"Unknown PNG filter: {flt}")
        prev = row
        row_off = y * width * 3
        if bpp == 3:
            out[row_off : row_off + width * 3] = row
        else:
            for x in range(width):
                out[row_off + x * 3 : row_off + x * 3 + 3] = row[x * 4 : x * 4 + 3]
    return width, height, bytes(out)


class TerrainSampler:
    """Downloads/caches AWS Terrarium PNG tiles and samples elevation in meters."""

    def __init__(self, zoom: int) -> None:
        self.zoom = zoom
        self.tiles: dict[tuple[int, int], tuple[int, int, bytes]] = {}

    def _get_tile(self, tx: int, ty: int) -> tuple[int, int, bytes]:
        key = (tx, ty)
        if key in self.tiles:
            return self.tiles[key]
        TERRAIN_CACHE_DIR.mkdir(parents=True, exist_ok=True)
        cache_file = TERRAIN_CACHE_DIR / f"{self.zoom}_{tx}_{ty}.png"
        if cache_file.exists():
            raw = cache_file.read_bytes()
        else:
            url = f"https://s3.amazonaws.com/elevation-tiles-prod/terrarium/{self.zoom}/{tx}/{ty}.png"
            print(f"[info] Fetching terrain tile z={self.zoom} x={tx} y={ty}...")
            import time
            for attempt in range(4):
                try:
                    req = urllib.request.Request(url, headers={"User-Agent": "airport-saver-map-builder/1.0"})
                    with urllib.request.urlopen(req, timeout=20) as resp:
                        raw = resp.read()
                    break
                except Exception as exc:
                    if attempt == 3:
                        raise
                    print(f"[warn] tile retry ({attempt + 1}/3): {exc}", file=sys.stderr)
                    time.sleep(1.0)
            cache_file.write_bytes(raw)
        decoded = decode_png_rgb(raw)
        self.tiles[key] = decoded
        return decoded

    def _pixel_elev(self, gx: int, gy: int) -> float:
        tx = gx // 256
        ty = gy // 256
        px = gx % 256
        py = gy % 256
        w, _, rgb = self._get_tile(tx, ty)
        off = (py * w + px) * 3
        r, g, b = rgb[off], rgb[off + 1], rgb[off + 2]
        return (r * 256.0 + g + b / 256.0) - 32768.0

    def sample_elev_m(self, lat: float, lon: float) -> float:
        n = 1 << self.zoom
        lat_r = math.radians(lat)
        fx = (lon + 180.0) / 360.0 * n * 256.0
        fy = (1.0 - math.asinh(math.tan(lat_r)) / math.pi) / 2.0 * n * 256.0
        x0 = int(math.floor(fx))
        y0 = int(math.floor(fy))
        tx = fx - x0
        ty = fy - y0
        e00 = self._pixel_elev(x0, y0)
        e10 = self._pixel_elev(x0 + 1, y0)
        e01 = self._pixel_elev(x0, y0 + 1)
        e11 = self._pixel_elev(x0 + 1, y0 + 1)
        e0 = e00 + (e10 - e00) * tx
        e1 = e01 + (e11 - e01) * tx
        return max(0.0, e0 + (e1 - e0) * ty)


def classify_land_cell(lat: float, lon: float, elev_m: float) -> int:
    if elev_m >= 110.0:
        return CELL_MOUNTAIN

    # Major urban cores in lowlands / gentle slopes
    urban = [
        (-22.905, -43.185, 0.024, 0.032, 1.0),  # Centro / Lapa / Gloria / Santa Teresa border
        (-22.968, -43.185, 0.016, 0.026, 0.95), # Copacabana / Botafogo / Flamengo
        (-22.984, -43.212, 0.011, 0.024, 0.95), # Ipanema / Leblon
        (-22.915, -43.245, 0.030, 0.042, 0.9),  # Tijuca / Maracana / Meier / Zona Norte
        (-22.855, -43.275, 0.038, 0.065, 0.85), # Ramos / Penha / Madureira / Duque de Caxias
        (-22.808, -43.210, 0.018, 0.030, 0.85), # Ilha do Governador (Jardim Guanabara)
        (-23.001, -43.365, 0.015, 0.055, 0.9),  # Barra da Tijuca
        (-23.018, -43.465, 0.012, 0.035, 0.8),  # Recreio
        (-22.896, -43.108, 0.024, 0.030, 0.95), # Niteroi (Centro / Icarai)
        (-22.830, -43.050, 0.028, 0.040, 0.8),  # Sao Goncalo
    ]
    u_score = 0.0
    for clat, clon, rlat, rlon, w in urban:
        u_score = max(u_score, w * gaussian_blob(lat, lon, clat, clon, rlat, rlon))
    if u_score > 0.36:
        return CELL_URBAN

    return CELL_LAND


def rasterize_elev(
    width: int,
    height: int,
    s: float,
    w: float,
    n: float,
    e: float,
    land_polys: list[list[tuple[float, float]]],
    lagoon_polys: list[list[tuple[float, float]]],
    terrain: TerrainSampler,
) -> bytearray:
    elev_grid = bytearray(width * height)
    for row in range(height):
        lat = n - (row + 0.5) * (n - s) / height
        land_xs = point_in_poly_scanline(lat, land_polys)
        lagoon_xs = point_in_poly_scanline(lat, lagoon_polys)
        land_spans = [(land_xs[i], land_xs[i + 1]) for i in range(0, len(land_xs) - 1, 2)]
        lag_spans = [(lagoon_xs[i], lagoon_xs[i + 1]) for i in range(0, len(lagoon_xs) - 1, 2)]

        li = 0
        gi = 0
        for col in range(width):
            lon = w + (col + 0.5) * (e - w) / width
            while li < len(land_spans) and land_spans[li][1] < lon:
                li += 1
            is_land = li < len(land_spans) and land_spans[li][0] <= lon <= land_spans[li][1]

            while gi < len(lag_spans) and lag_spans[gi][1] < lon:
                gi += 1
            is_lagoon = gi < len(lag_spans) and lag_spans[gi][0] <= lon <= lag_spans[gi][1]

            if is_land and not is_lagoon:
                elev_m = terrain.sample_elev_m(lat, lon)
                q = 0 if elev_m <= 1.0 else min(255, max(1, int(round(math.sqrt(elev_m) * ELEV_QUANT_SCALE))))
            else:
                q = 0
            elev_grid[row * width + col] = q
    return elev_grid


def classify_vector_cell(
    lat: float,
    lon: float,
    land_polys: list[list[tuple[float, float]]],
    lagoon_polys: list[list[tuple[float, float]]],
) -> int:
    def inside(polys: list[list[tuple[float, float]]]) -> bool:
        xs = point_in_poly_scanline(lat, polys)
        for i in range(0, len(xs) - 1, 2):
            if xs[i] <= lon <= xs[i + 1]:
                return True
        return False

    if inside(lagoon_polys):
        return CELL_LAGOON
    if inside(land_polys):
        return CELL_LAND
    if in_guanabara_bay(lat, lon):
        return CELL_BAY
    return CELL_OCEAN


def extract_bridge(ways: list[dict], nodes: dict[int, tuple[float, float]]) -> list[tuple[float, float]]:
    (void_ways, void_nodes) = (ways, nodes)
    # Clean main span coordinates of Ponte Rio-Niteroi across Guanabara Bay (Caju -> Niteroi)
    return [
        (-22.8712, -43.2156),
        (-22.8713, -43.1980),
        (-22.8713, -43.1760),
        (-22.8714, -43.1500),
        (-22.8726, -43.1225),
        (-22.8758, -43.1112),
    ]


def extract_runways(ways: list[dict], nodes: dict[int, tuple[float, float]]) -> list[dict]:
    # Authoritative DECEA/AIP fallback coordinates for GIG, SDU, SBJR
    runways = [
        # GIG (SBGL): RWY 10/28 (4000m) and RWY 15/33 (3180m)
        {"airport": "GIG", "name": "10/28", "lat1": -22.80518, "lon1": -43.26835, "lat2": -22.80912, "lon2": -43.22970},
        {"airport": "GIG", "name": "15/33", "lat1": -22.79458, "lon1": -43.25570, "lat2": -22.82065, "lon2": -43.24212},
        # SDU (SBRJ): RWY 02R/20L (1323m) and RWY 02L/20R (1260m)
        {"airport": "SDU", "name": "02R/20L", "lat1": -22.91632, "lon1": -43.16428, "lat2": -22.90462, "lon2": -43.16130},
        {"airport": "SDU", "name": "02L/20R", "lat1": -22.91548, "lon1": -43.16560, "lat2": -22.90440, "lon2": -43.16278},
        # SBJR (Jacarepagua): RWY 03/21 (900m)
        {"airport": "SBJR", "name": "03/21", "lat1": -22.99125, "lon1": -43.37120, "lat2": -22.98345, "lon2": -43.36885},
    ]

    # Try updating from OSM runway ways by matching proximity and ref
    osm_rwy = [w for w in ways if w.get("tags", {}).get("aeroway") == "runway"]
    for rw in runways:
        mid_lat = 0.5 * (rw["lat1"] + rw["lat2"])
        mid_lon = 0.5 * (rw["lon1"] + rw["lon2"])
        best = None
        best_d2 = 0.008 * 0.008
        for w in osm_rwy:
            ref = w.get("tags", {}).get("ref", "")
            pts = [nodes[nid] for nid in w.get("nodes", []) if nid in nodes]
            if len(pts) < 2:
                continue
            wlat = 0.5 * (pts[0][0] + pts[-1][0])
            wlon = 0.5 * (pts[0][1] + pts[-1][1])
            d2 = (wlat - mid_lat) ** 2 + (wlon - mid_lon) ** 2
            if ref == rw["name"] and d2 < best_d2:
                best_d2 = d2
                best = (pts[0], pts[-1])
        if best is not None:
            p0, p1 = best
            # Preserve orientation matching fallback endpoints
            d_same = (p0[0] - rw["lat1"]) ** 2 + (p0[1] - rw["lon1"]) ** 2
            d_flip = (p1[0] - rw["lat1"]) ** 2 + (p1[1] - rw["lon1"]) ** 2
            if d_flip < d_same:
                p0, p1 = p1, p0
            rw["lat1"], rw["lon1"] = p0
            rw["lat2"], rw["lon2"] = p1
            print(f"[info] Matched OSM runway {rw['airport']} {rw['name']}")
    return runways


def span_bbox(pts: list[tuple[float, float]]) -> tuple[float, float, float, float]:
    lats = [p[0] for p in pts]
    lons = [p[1] for p in pts]
    return min(lats), max(lats), min(lons), max(lons)


def poly_path_len(pts: list[tuple[float, float]]) -> float:
    tot = 0.0
    for i in range(len(pts) - 1):
        tot += math.hypot(pts[i + 1][0] - pts[i][0], pts[i + 1][1] - pts[i][1])
    return tot


def write_poly_table(
    lines: list[str],
    pts_name: str,
    spans_name: str,
    count_name: str | None,
    polys: list[tuple[list[tuple[float, float]], bool]],
) -> None:
    all_pts: list[tuple[float, float]] = []
    spans: list[tuple[int, int, bool, float, float, float, float]] = []
    for pts, closed in polys:
        clean = pts[:-1] if (closed and len(pts) >= 4 and abs(pts[0][0] - pts[-1][0]) < 1e-6 and abs(pts[0][1] - pts[-1][1]) < 1e-6) else pts
        if len(clean) < (3 if closed else 2):
            continue
        min_lat, max_lat, min_lon, max_lon = span_bbox(clean)
        spans.append((len(all_pts), len(clean), closed, min_lat, max_lat, min_lon, max_lon))
        all_pts.extend(clean)

    a = lines.append
    a(f"inline constexpr GeoPt {pts_name}[{max(1, len(all_pts))}] = {{")
    if all_pts:
        for i in range(0, len(all_pts), 6):
            chunk = ", ".join(f"{{{lat:.5f}f,{lon:.5f}f}}" for lat, lon in all_pts[i : i + 6])
            a(f"    {chunk},")
    else:
        a("    {0.0f, 0.0f},")
    a("};")
    a(f"inline constexpr PolySpan {spans_name}[{max(1, len(spans))}] = {{")
    if spans:
        for off, cnt, cl, mnla, mxla, mnlo, mxlo in spans:
            a(
                f"    {{{off}u, {cnt}u, {'true' if cl else 'false'}, "
                f"{mnla:.5f}f, {mxla:.5f}f, {mnlo:.5f}f, {mxlo:.5f}f}},"
            )
    else:
        a("    {0u, 0u, false, 0.0f, 0.0f, 0.0f, 0.0f},")
    a("};")
    if count_name is not None:
        a(f"inline constexpr int {count_name} = {len(spans)};")
    a("")


def write_header(
    coast_lines: list[list[tuple[float, float]]],
    land_fill_polys: list[list[tuple[float, float]]],
    lagoon_lines: list[list[tuple[float, float]]],
    bridge_line: list[tuple[float, float]],
    runways: list[dict],
    taxiways: list[tuple[list[tuple[float, float]], bool]],
    aprons: list[list[tuple[float, float]]],
    terminals: list[list[tuple[float, float]]],
    roads: list[tuple[list[tuple[float, float]], int]],
    rio_elev: bytearray,
    tma_elev: bytearray,
) -> None:
    OUT_HEADER.parent.mkdir(parents=True, exist_ok=True)
    lines: list[str] = []
    a = lines.append

    a("#pragma once")
    a("// Auto-generated by scripts/fetch_rio_map.py from OpenStreetMap data.")
    a("#include <cstdint>")
    a("")
    a("namespace rio_map {")
    a("")
    a(f"inline constexpr double RIO_S = {RIO_S:.6f}, RIO_W = {RIO_W:.6f}, RIO_N = {RIO_N:.6f}, RIO_E = {RIO_E:.6f};")
    a(f"inline constexpr int RIO_ELEV_W = {RIO_W_GRID}, RIO_ELEV_H = {RIO_H_GRID};")
    a(f"inline constexpr double TMA_S = {TMA_S:.6f}, TMA_W = {TMA_W:.6f}, TMA_N = {TMA_N:.6f}, TMA_E = {TMA_E:.6f};")
    a(f"inline constexpr int TMA_ELEV_W = {TMA_W_GRID}, TMA_ELEV_H = {TMA_H_GRID};")
    a(f"inline constexpr float ELEV_QUANT_SCALE = {ELEV_QUANT_SCALE:.2f}f;")
    a("")
    a("struct GeoPt { float lat; float lon; };")
    a("struct PolySpan { uint32_t offset; uint32_t count; bool closed; float min_lat, max_lat, min_lon, max_lon; };")
    a("struct RoadSpan { uint32_t offset; uint32_t count; uint8_t tier; float min_lat, max_lat, min_lon, max_lon; };")
    a("struct RunwayDef { const char* airport; const char* name; float lat1, lon1, lat2, lon2; bool primary; };")
    a("struct LandmarkDef { const char* label; const char* sublabel; float lat; float lon; uint8_t kind; int min_zoom; };")
    a("")

    coast_entries: list[tuple[list[tuple[float, float]], bool]] = []
    for line in coast_lines:
        closed = len(line) >= 3 and (abs(line[0][0] - line[-1][0]) < 1e-6 and abs(line[0][1] - line[-1][1]) < 1e-6)
        coast_entries.append((line, closed))
    write_poly_table(lines, "COAST_PTS", "COAST_SPANS", None, coast_entries)

    land_fill_entries = [(poly, True) for poly in land_fill_polys]
    write_poly_table(lines, "LAND_FILL_PTS", "LAND_FILL_SPANS", "LAND_FILL_COUNT", land_fill_entries)

    lagoon_entries = [(line, True) for line in lagoon_lines]
    write_poly_table(lines, "LAGOON_PTS", "LAGOON_SPANS", "LAGOON_COUNT", lagoon_entries)

    write_poly_table(lines, "TAXIWAY_PTS", "TAXIWAY_SPANS", "TAXIWAY_COUNT", taxiways)
    write_poly_table(lines, "APRON_PTS", "APRON_SPANS", "APRON_COUNT", [(p, True) for p in aprons])
    write_poly_table(lines, "TERMINAL_PTS", "TERMINAL_SPANS", "TERMINAL_COUNT", [(p, True) for p in terminals])

    road_pts: list[tuple[float, float]] = []
    road_spans: list[tuple[int, int, int, float, float, float, float]] = []
    for pts, tier in roads:
        if len(pts) < 2:
            continue
        mnla, mxla, mnlo, mxlo = span_bbox(pts)
        road_spans.append((len(road_pts), len(pts), tier, mnla, mxla, mnlo, mxlo))
        road_pts.extend(pts)
    a(f"inline constexpr GeoPt ROAD_PTS[{max(1, len(road_pts))}] = {{")
    if road_pts:
        for i in range(0, len(road_pts), 6):
            chunk = ", ".join(f"{{{lat:.5f}f,{lon:.5f}f}}" for lat, lon in road_pts[i : i + 6])
            a(f"    {chunk},")
    else:
        a("    {0.0f, 0.0f},")
    a("};")
    a(f"inline constexpr RoadSpan ROAD_SPANS[{max(1, len(road_spans))}] = {{")
    if road_spans:
        for off, cnt, tier, mnla, mxla, mnlo, mxlo in road_spans:
            a(f"    {{{off}u, {cnt}u, {tier}u, {mnla:.5f}f, {mxla:.5f}f, {mnlo:.5f}f, {mxlo:.5f}f}},")
    else:
        a("    {0u, 0u, 0u, 0.0f, 0.0f, 0.0f, 0.0f},")
    a("};")
    a(f"inline constexpr int ROAD_COUNT = {len(road_spans)};")
    a("")

    # Bridge
    a(f"inline constexpr GeoPt BRIDGE_PTS[{len(bridge_line)}] = {{")
    for lat, lon in bridge_line:
        a(f"    {{{lat:.5f}f, {lon:.5f}f}},")
    a("};")
    a("")

    # Runways
    a(f"inline constexpr RunwayDef RUNWAYS[{len(runways)}] = {{")
    for rw in runways:
        prim = "true" if rw["airport"] in ("GIG", "SDU") else "false"
        a(
            f'    {{"{rw["airport"]}", "{rw["name"]}", '
            f'{rw["lat1"]:.5f}f, {rw["lon1"]:.5f}f, {rw["lat2"]:.5f}f, {rw["lon2"]:.5f}f, {prim}}},'
        )
    a("};")
    a("")

    # Landmarks (kind: 0=airport_major, 1=airport_minor, 2=city/region, 3=peak/water)
    landmarks = [
        ("GIG", "SBGL", -22.8099, -43.2506, 0, 0),
        ("SDU", "SBRJ", -22.9105, -43.1631, 0, 0),
        ("SBJR", "JACAREPAGUA", -22.9874, -43.3700, 1, 0),
        ("CRISTO", "", -22.9519, -43.2105, 3, 1),
        ("PAO DE ACUCAR", "", -22.9492, -43.1546, 3, 1),
        ("BAIA DE GUANABARA", "", -22.8250, -43.1480, 3, 0),
        ("NITEROI", "", -22.8940, -43.0950, 2, 0),
        ("BARRA", "", -23.0010, -43.3600, 2, 0),
        ("ZONA SUL", "", -22.9710, -43.1900, 2, 1),
        ("ILHA DO GOVERNADOR", "", -22.8050, -43.2000, 2, 2),
    ]
    a(f"inline constexpr LandmarkDef LANDMARKS[{len(landmarks)}] = {{")
    for lbl, sub, lat, lon, kind, mz in landmarks:
        a(f'    {{"{lbl}", "{sub}", {lat:.5f}f, {lon:.5f}f, {kind}, {mz}}},')
    a("};")
    a("")

    # SRTM Elevation grids
    a(f"inline constexpr uint8_t RIO_ELEV[{len(rio_elev)}] = {{")
    for i in range(0, len(rio_elev), 48):
        a("    " + ",".join(str(b) for b in rio_elev[i : i + 48]) + ",")
    a("};")
    a("")
    a(f"inline constexpr uint8_t TMA_ELEV[{len(tma_elev)}] = {{")
    for i in range(0, len(tma_elev), 48):
        a("    " + ",".join(str(b) for b in tma_elev[i : i + 48]) + ",")
    a("};")
    a("")
    a("} // namespace rio_map")

    OUT_HEADER.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"[info] Wrote {OUT_HEADER} ({OUT_HEADER.stat().st_size / 1024:.1f} KiB)")


def extract_detail_layers(detail_osm: dict) -> tuple[
    list[tuple[list[tuple[float, float]], bool]],
    list[list[tuple[float, float]]],
    list[list[tuple[float, float]]],
    list[tuple[list[tuple[float, float]], int]],
]:
    nodes: dict[int, tuple[float, float]] = {}
    ways: list[dict] = []
    relations: list[dict] = []
    for el in detail_osm.get("elements", []):
        t = el.get("type")
        if t == "node":
            nodes[el["id"]] = (el["lat"], el["lon"])
        elif t == "way":
            ways.append(el)
        elif t == "relation":
            relations.append(el)
    ways_by_id = {w["id"]: w for w in ways}

    taxiways: list[tuple[list[tuple[float, float]], bool]] = []
    aprons: list[list[tuple[float, float]]] = []
    terminals: list[list[tuple[float, float]]] = []
    roads: list[tuple[list[tuple[float, float]], int]] = []

    for w in ways:
        tags = w.get("tags", {})
        nds = w.get("nodes", [])
        pts = [nodes[nid] for nid in nds if nid in nodes]
        if len(pts) < 2:
            continue
        aero = tags.get("aeroway", "")
        bldg = tags.get("building", "")
        hw = tags.get("highway", "")

        if aero == "taxiway":
            closed = nds[0] == nds[-1] and len(pts) >= 4
            simp = douglas_peucker(pts, 0.00006)
            if len(simp) >= 2:
                taxiways.append((simp, closed))
        elif aero == "apron" and nds[0] == nds[-1] and len(pts) >= 4:
            simp = douglas_peucker(pts, 0.00006)
            if len(simp) >= 4 and abs(polygon_signed_area(simp[:-1])) >= 5e-9:
                aprons.append(simp[:-1])
        elif (aero == "terminal" or bldg == "terminal") and nds[0] == nds[-1] and len(pts) >= 4:
            simp = douglas_peucker(pts, 0.00005)
            if len(simp) >= 4 and abs(polygon_signed_area(simp[:-1])) >= 2e-9:
                terminals.append(simp[:-1])
        elif hw in ("motorway", "trunk", "primary"):
            tier = 0 if hw in ("motorway", "trunk") else 1
            eps = 0.00018 if tier == 0 else 0.00014
            simp = douglas_peucker(pts, eps)
            if len(simp) >= 2 and poly_path_len(simp) >= 0.0012:
                roads.append((simp, tier))

    for rel in relations:
        tags = rel.get("tags", {})
        aero = tags.get("aeroway", "")
        bldg = tags.get("building", "")
        if aero not in ("apron", "terminal") and bldg != "terminal":
            continue
        outer_ways = [
            ways_by_id[m["ref"]]["nodes"]
            for m in rel.get("members", [])
            if m.get("type") == "way" and m.get("role") in ("outer", "") and m["ref"] in ways_by_id
        ]
        for ch in stitch_ways(outer_ways):
            if ch[0] == ch[-1] and len(ch) >= 4:
                pts = [nodes[nid] for nid in ch if nid in nodes]
                eps = 0.00006 if aero == "apron" else 0.00005
                simp = douglas_peucker(pts, eps)
                if len(simp) >= 4:
                    poly = simp[:-1]
                    if aero == "apron" and abs(polygon_signed_area(poly)) >= 5e-9:
                        aprons.append(poly)
                    elif abs(polygon_signed_area(poly)) >= 2e-9:
                        terminals.append(poly)

    print(
        f"[info] Detail layers: taxiways={len(taxiways)}, aprons={len(aprons)}, "
        f"terminals={len(terminals)}, roads={len(roads)}"
    )
    return taxiways, aprons, terminals, roads


def main() -> int:
    osm = load_or_fetch_osm()
    detail_osm = load_or_fetch_detail_osm()
    nodes: dict[int, tuple[float, float]] = {}
    ways: list[dict] = []
    relations: list[dict] = []
    for el in osm.get("elements", []):
        t = el.get("type")
        if t == "node":
            nodes[el["id"]] = (el["lat"], el["lon"])
        elif t == "way":
            ways.append(el)
        elif t == "relation":
            relations.append(el)

    ways_by_id = {w["id"]: w for w in ways}

    # 1. Coastlines
    coast_ways = [w["nodes"] for w in ways if w.get("tags", {}).get("natural") == "coastline"]
    chains = stitch_ways(coast_ways)
    print(f"[info] Coastline ways={len(coast_ways)} -> stitched chains={len(chains)}")

    island_polys: list[list[tuple[float, float]]] = []
    open_chains: list[list[tuple[float, float]]] = []
    for ch in chains:
        pts = [nodes[nid] for nid in ch if nid in nodes]
        if len(pts) < 2:
            continue
        if ch[0] == ch[-1] and len(pts) >= 4:
            area = polygon_signed_area(pts[:-1])
            # Lower threshold (3.5e-7 deg^2) preserves Ilha Fiscal, Villegagnon, Cobras, Laje, Cagarras islets
            if abs(area) >= 3.5e-7:
                island_polys.append(pts[:-1] if area > 0 else list(reversed(pts[:-1])))
        else:
            open_chains.append(pts)

    print(f"[info] Islands kept: {len(island_polys)}, open coastline chains: {len(open_chains)}")

    # Simplify coastlines cleanly before closing mainland fill polygons so fill & coastline strokes match identically
    open_simp = []
    for ch in open_chains:
        simp = douglas_peucker(ch, 0.00012)
        if len(simp) >= 2:
            open_simp.append(simp)

    mainland_fill_polys = split_and_close_coastlines(
        open_simp, TMA_S - 0.15, TMA_W - 0.15, TMA_N + 0.15, TMA_E + 0.15
    )
    print(f"[info] Mainland closed fill polygons: {len(mainland_fill_polys)}")

    def in_rio_box(pt: tuple[float, float]) -> bool:
        return (RIO_S - 0.05) <= pt[0] <= (RIO_N + 0.05) and (RIO_W - 0.05) <= pt[1] <= (RIO_E + 0.05)

    coast_draw: list[list[tuple[float, float]]] = list(open_simp)
    island_draw_polys: list[list[tuple[float, float]]] = []
    for isl in island_polys:
        eps = 0.00009 if any(in_rio_box(p) for p in isl) else 0.00032
        simp = douglas_peucker(isl + [isl[0]], eps)
        if len(simp) >= 4 and abs(polygon_signed_area(simp[:-1])) > 0.0:
            coast_draw.append(simp)
            island_draw_polys.append(simp[:-1])

    all_land_polys = mainland_fill_polys + island_draw_polys

    # 2. Lagoons (from Nominatim GeoJSON polygons or fallback OSM ways)
    lagoon_polys: list[list[tuple[float, float]]] = []
    for raw_ring in osm.get("geojson_lagoons", []):
        pts = [(float(p[0]), float(p[1])) for p in raw_ring]
        if len(pts) >= 4 and pts[0] == pts[-1]:
            pts = pts[:-1]
        if len(pts) >= 4 and abs(polygon_signed_area(pts)) >= 1.5e-5:
            lagoon_polys.append(pts)
    for w in ways:
        tags = w.get("tags", {})
        if tags.get("natural") != "water":
            continue
        nds = w.get("nodes", [])
        if len(nds) < 4 or nds[0] != nds[-1]:
            continue
        pts = [nodes[nid] for nid in nds[:-1] if nid in nodes]
        if len(pts) < 4:
            continue
        area = abs(polygon_signed_area(pts))
        if area >= 2.0e-5:
            lagoon_polys.append(pts)

    for rel in relations:
        outer_ways = [
            ways_by_id[m["ref"]]["nodes"]
            for m in rel.get("members", [])
            if m.get("type") == "way" and m.get("role") == "outer" and m["ref"] in ways_by_id
        ]
        for ch in stitch_ways(outer_ways):
            if ch[0] == ch[-1] and len(ch) >= 4:
                pts = [nodes[nid] for nid in ch[:-1] if nid in nodes]
                if len(pts) >= 4 and abs(polygon_signed_area(pts)) >= 2.0e-5:
                    lagoon_polys.append(pts)

    lagoon_draw: list[list[tuple[float, float]]] = []
    lagoon_fill_polys: list[list[tuple[float, float]]] = []
    for lag in lagoon_polys:
        simp = douglas_peucker(lag + [lag[0]], 0.00015)
        if len(simp) >= 4 and abs(polygon_signed_area(simp[:-1])) > 0.0:
            lagoon_draw.append(simp)
            lagoon_fill_polys.append(simp[:-1])

    print(f"[info] Lagoons kept: {len(lagoon_fill_polys)}")

    # 3. Rasterize real SRTM elevation grids (z=11 RIO 800x500, z=9 TMA 360x252)
    print("[info] Rasterizing RIO (800x500, z=11) and TMA (360x252, z=9) elevation grids...")
    terrain_rio = TerrainSampler(zoom=11)
    terrain_tma = TerrainSampler(zoom=9)
    rio_elev = rasterize_elev(
        RIO_W_GRID, RIO_H_GRID, RIO_S, RIO_W, RIO_N, RIO_E, all_land_polys, lagoon_fill_polys, terrain_rio
    )
    tma_elev = rasterize_elev(
        TMA_W_GRID, TMA_H_GRID, TMA_S, TMA_W, TMA_N, TMA_E, all_land_polys, lagoon_fill_polys, terrain_tma
    )

    # 4. Exact vector land/water checks & elevation assertions
    def decode_elev(q: int) -> float:
        return 0.0 if q == 0 else (q / ELEV_QUANT_SCALE) ** 2

    checks = [
        ("GIG", -22.8099, -43.2506, lambda c: c >= CELL_LAND, "land (>=3)"),
        ("SDU", -22.9105, -43.1631, lambda c: c >= CELL_LAND, "land (>=3)"),
        ("Cristo Redentor", -22.9519, -43.2105, lambda c: c >= CELL_LAND, "land (>=3)"),
        ("Niteroi Centro", -22.8960, -43.1050, lambda c: c >= CELL_LAND, "land (>=3)"),
        ("Barra da Tijuca", -23.0005, -43.3659, lambda c: c >= CELL_LAND, "land (>=3)"),
        ("Baia de Guanabara", -22.8450, -43.1650, lambda c: c == CELL_BAY, "CELL_BAY (1)"),
        ("Oceano sul Copacabana", -23.0200, -43.1800, lambda c: c == CELL_OCEAN, "CELL_OCEAN (0)"),
        ("Lagoa Rodrigo de Freitas", -22.9710, -43.2120, lambda c: c == CELL_LAGOON, "CELL_LAGOON (2)"),
    ]
    failed = False
    for name, lat, lon, pred, expected in checks:
        got = classify_vector_cell(lat, lon, all_land_polys, lagoon_fill_polys)
        ok = pred(got)
        status = "OK" if ok else "FAIL"
        print(f"  [check] {name:26s} ({lat:.4f}, {lon:.4f}) -> {got} (expected {expected}) [{status}]")
        if not ok:
            failed = True

    elev_checks = [
        ("Corcovado", rio_elev, RIO_W_GRID, RIO_H_GRID, RIO_S, RIO_W, RIO_N, RIO_E, -22.9519, -43.2105, lambda e: e >= 450.0, ">=450m"),
        ("Pico da Tijuca", rio_elev, RIO_W_GRID, RIO_H_GRID, RIO_S, RIO_W, RIO_N, RIO_E, -22.9447, -43.2856, lambda e: e >= 750.0, ">=750m"),
        ("Pedra Branca", rio_elev, RIO_W_GRID, RIO_H_GRID, RIO_S, RIO_W, RIO_N, RIO_E, -22.9278, -43.4714, lambda e: e >= 750.0, ">=750m"),
        ("Pao de Acucar", rio_elev, RIO_W_GRID, RIO_H_GRID, RIO_S, RIO_W, RIO_N, RIO_E, -22.9489, -43.1567, lambda e: e >= 140.0, ">=140m"),
        ("Pedra do Sino (TMA)", tma_elev, TMA_W_GRID, TMA_H_GRID, TMA_S, TMA_W, TMA_N, TMA_E, -22.4630, -43.0280, lambda e: e >= 1400.0, ">=1400m"),
        ("Baia (elev 0)", rio_elev, RIO_W_GRID, RIO_H_GRID, RIO_S, RIO_W, RIO_N, RIO_E, -22.8450, -43.1650, lambda e: e == 0.0, "==0m"),
    ]
    for name, grid, gw, gh, gs, gwest, gn, ge, lat, lon, pred, expected in elev_checks:
        col = max(0, min(gw - 1, int((lon - gwest) / (ge - gwest) * gw)))
        row = max(0, min(gh - 1, int((gn - lat) / (gn - gs) * gh)))
        if expected == "==0m":
            val = decode_elev(grid[row * gw + col])
        else:
            val = max(
                decode_elev(grid[rr * gw + cc])
                for rr in range(max(0, row - 1), min(gh, row + 2))
                for cc in range(max(0, col - 1), min(gw, col + 2))
            )
        ok = pred(val)
        status = "OK" if ok else "FAIL"
        print(f"  [elev ] {name:26s} ({lat:.4f}, {lon:.4f}) -> {val:.0f}m (expected {expected}) [{status}]")
        if not ok:
            failed = True

    if failed:
        print("[error] Land/water or elevation sanity checks failed!", file=sys.stderr)
        return 1

    taxiways, aprons, terminals, roads = extract_detail_layers(detail_osm)
    bridge_line = extract_bridge(ways, nodes)
    runways = extract_runways(ways, nodes)

    write_header(
        coast_draw,
        mainland_fill_polys,
        lagoon_draw,
        bridge_line,
        runways,
        taxiways,
        aprons,
        terminals,
        roads,
        rio_elev,
        tma_elev,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
