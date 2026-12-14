"""Generate full-scale (55 x 30 in) shark balloon sticker parts.

All coordinates are in inches. x: 0 (tail tip side, left) -> 55 (nose, right)
y: 0 (top) -> 30 (bottom). Each part is its own die-cut sticker.

Outputs (next to this script):
  parts/NN_name.svg          one sticker per file, true size, with CutContour
  shark_stickers_parts.pdf   every sticker on its own page, true size
  placement_guide_55x30in.svg / .pdf   full-size layout over the balloon outline
  preview.png                small preview of the layout
"""
import math
import os

import fitz  # PyMuPDF
from shapely import affinity
from shapely.geometry import LineString, Point, Polygon
from shapely.ops import unary_union

HERE = os.path.dirname(os.path.abspath(__file__))
PARTS_DIR = os.path.join(HERE, "parts")
os.makedirs(PARTS_DIR, exist_ok=True)

W, H = 55.0, 30.0
CUT_OFFSET = 0.12      # bleed / border around each sticker (in)
SAFE_MARGIN = 0.4      # keep stickers this far inside the balloon seam (in)


# ---------- geometry helpers ----------
def cubic(p0, p1, p2, p3, n=60):
    pts = []
    for i in range(n + 1):
        t = i / n
        a, b, c, d = (1 - t) ** 3, 3 * (1 - t) ** 2 * t, 3 * (1 - t) * t ** 2, t ** 3
        pts.append((a * p0[0] + b * p1[0] + c * p2[0] + d * p3[0],
                    a * p0[1] + b * p1[1] + c * p2[1] + d * p3[1]))
    return pts


def path_pts(start, segs, n=60):
    """segs: list of ('C', c1, c2, end) or ('L', end)."""
    pts = [start]
    cur = start
    for s in segs:
        if s[0] == "C":
            pts += cubic(cur, s[1], s[2], s[3], n)[1:]
            cur = s[3]
        else:
            pts.append(s[1])
            cur = s[1]
    return pts


def ellipse(cx, cy, rx, ry, rot=0):
    e = affinity.scale(Point(cx, cy).buffer(1, 64), rx, ry)
    return affinity.rotate(e, rot) if rot else e


def tapered_stroke(pts, w_max, w_min=0.03):
    """Polygon along a polyline whose half-width swells in the middle."""
    left, right = [], []
    n = len(pts)
    for i, (x, y) in enumerate(pts):
        a = pts[max(i - 1, 0)]
        b = pts[min(i + 1, n - 1)]
        tx, ty = b[0] - a[0], b[1] - a[1]
        L = math.hypot(tx, ty) or 1
        nx, ny = -ty / L, tx / L
        t = i / (n - 1)
        w = w_min + (w_max - w_min) * math.sin(math.pi * t)
        left.append((x + nx * w, y + ny * w))
        right.append((x - nx * w, y - ny * w))
    return Polygon(left + right[::-1]).buffer(0)


def geom_to_d(g):
    polys = [g] if g.geom_type == "Polygon" else list(getattr(g, "geoms", []))
    out = []
    for p in polys:
        if p.is_empty or p.geom_type != "Polygon":
            continue
        for ring in [p.exterior] + list(p.interiors):
            c = list(ring.coords)
            out.append("M" + " L".join(f"{x:.3f},{y:.3f}" for x, y in c) + " Z")
    return " ".join(out)


# ---------- balloon outline (reference only, never printed on a sticker) ----------
BALLOON = Polygon(path_pts((1.0, 16.5), [
    ("C", (10, 4), (30, 0.5), (42, 1.5)),
    ("C", (52, 2.5), (55, 10), (54.5, 15)),
    ("C", (54, 21), (50, 28), (40, 29)),
    ("C", (25, 30), (8, 24), (1.0, 16.5)),
]))
SAFE = BALLOON.buffer(-SAFE_MARGIN)

def lerp_color(c0, c1, t):
    a = [int(c0[i:i + 2], 16) for i in (1, 3, 5)]
    b = [int(c1[i:i + 2], 16) for i in (1, 3, 5)]
    return "#" + "".join(f"{round(x + (y - x) * t):02x}" for x, y in zip(a, b))


def bands(geom, c0, c1, n=14, angle=0):
    """Fake a linear gradient with overlapping colour bands (prints reliably)."""
    g = affinity.rotate(geom, -angle, origin=geom.centroid) if angle else geom
    minx, miny, maxx, maxy = g.bounds
    h = (maxy - miny) / n
    out = []
    for k in range(n):
        strip = Polygon([(minx - 1, miny + k * h), (maxx + 1, miny + k * h),
                         (maxx + 1, maxy + 1), (minx - 1, maxy + 1)])
        piece = g.intersection(strip)
        if angle:
            piece = affinity.rotate(piece, angle, origin=geom.centroid)
        out.append((piece, lerp_color(c0, c1, k / (n - 1)), None, 0))
    return out


FIN_EDGE = "#0a1426"


def fin_layers(fin, sw, angle=0):
    hl = fin.difference(affinity.translate(fin, 0.18, 0.2))
    return ([(fin, "#0c1a30", FIN_EDGE, sw)] + bands(fin, "#3f86cc", "#0b1830", 14, angle)
            + [(hl, "#8cc4f2", None, 0)])


parts = []  # dict(name, layers=[(geom, fill, stroke, stroke_w)], bleed)


def add(name, layers, bleed, grads=None):
    parts.append(dict(name=name, layers=layers, bleed=bleed, grads=grads or {}))


# 1. Mouth: pink gums, dark throat, two rows of serrated white teeth,
#    dark lip fold under the lower jaw (all one sticker)
corner = (37.8, 18.4)
U = cubic(corner, (41.5, 16.4), (47.5, 15.2), (52.6, 15.6), 120)        # upper jaw
Lw = cubic((52.8, 16.8), (51.5, 21.8), (44.5, 23.2), corner, 120)       # lower jaw
mouth = Polygon(U + Lw).buffer(0)
jowl = tapered_stroke([(x - 0.1, y + 0.4) for x, y in Lw[25:115]], 0.38, 0.05)
lip = unary_union([mouth.buffer(0.3), jowl])


def zigzag(p, q, n=7, amp=0.025, out=(0, 0)):
    pts = []
    for i in range(n + 1):
        t = i / n
        x, y = p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t
        if 0 < i < n and i % 2:
            x, y = x + out[0] * amp, y + out[1] * amp
        pts.append((x, y))
    return pts


def teeth_along(curve, t0, t1, count, len0, len1, width, inset=0.1, curl=0.12):
    """Triangular serrated teeth standing on `curve`, pointing into the mouth.
    Returns (tooth, shade) polygon pairs."""
    out = []
    for k in range(count):
        t = t0 + (t1 - t0) * (k + 0.5) / count
        i = int(t * (len(curve) - 1))
        x, y = curve[i]
        a, b = curve[max(i - 2, 0)], curve[min(i + 2, len(curve) - 1)]
        tx, ty = b[0] - a[0], b[1] - a[1]
        L = math.hypot(tx, ty)
        tx, ty = tx / L, ty / L
        nx, ny = -ty, tx
        if not mouth.contains(Point(x + nx * 0.3, y + ny * 0.3)):
            nx, ny = -nx, -ny
        bx, by = x + nx * inset, y + ny * inset
        ln = len0 + (len1 - len0) * (k / max(count - 1, 1))
        hw = width / 2
        p1 = (bx - tx * hw, by - ty * hw)
        p2 = (bx + tx * hw, by + ty * hw)
        apex = (bx + nx * ln + tx * curl, by + ny * ln + ty * curl)
        e1 = zigzag(p2, apex, 9, 0.03, (tx, ty))
        e2 = zigzag(apex, p1, 9, 0.03, (-tx, -ty))
        tooth = Polygon(e1 + e2[1:]).buffer(0).intersection(mouth)
        shade = Polygon([(bx, by), p2] + e1[1:]).buffer(0).intersection(tooth)
        out.append((tooth, shade))
    return out


back_teeth = teeth_along(U, 0.15, 0.93, 13, 0.3, 0.6, 0.45, inset=0.6)
front_teeth = teeth_along(U, 0.06, 0.98, 14, 0.55, 1.35, 0.78) + \
    teeth_along(Lw, 0.03, 0.88, 12, 1.15, 0.45, 0.7)
mouth_layers = [
    (lip, "#0f2140", None, 0),
    (mouth, "#d86b7c", None, 0),
    (mouth.buffer(-0.3), "#b83d55", None, 0),
    (mouth.buffer(-0.95), "#6e1424", None, 0),
    (mouth.buffer(-1.5), "#2c040b", None, 0),
]
for tooth, shade in back_teeth:
    mouth_layers += [(tooth, "#d8cfc4", "#8a6e6e", 0.02), (shade, "#a99d92", None, 0)]
for tooth, shade in front_teeth:
    mouth_layers += [(tooth, "#fbf8f2", "#9a8f86", 0.025), (shade, "#d2cabf", None, 0)]
add("mouth", mouth_layers, bleed="#0f2140")

# 2. Eye: dark socket, glowing blue rim, black eye with blue inner ring
ecx, ecy, rot = 46.0, 10.0, -10
socket = ellipse(ecx, ecy, 2.25, 1.55, rot)
ring = ellipse(ecx, ecy, 1.12, 0.82, rot).difference(ellipse(ecx + 0.07, ecy - 0.07, 1.06, 0.77, rot))
add("eye", [
    (socket, "#0b1a30", None, 0),
    (ellipse(ecx, ecy, 1.75, 1.32, rot), "#1f5f9e", None, 0),
    (ellipse(ecx, ecy, 1.58, 1.18, rot), "#3d97e6", None, 0),
    (ellipse(ecx, ecy, 1.38, 1.02, rot), "#03060b", None, 0),
    (ring, "#1e5592", None, 0),
    (Point(ecx - 0.6, ecy - 0.45).buffer(0.15, 32), "#e8f4ff", None, 0),
], bleed="#0b1a30")

# 3. Nostril: curved dark slit with a blue lit edge
nline = cubic((50.3, 12.0), (51.3, 11.8), (51.7, 12.6), (51.3, 13.4), 40)
nslit = tapered_stroke(nline, 0.2, 0.04)
nhl = tapered_stroke([(x + 0.14, y - 0.06) for x, y in nline], 0.06, 0.0).difference(nslit)
add("nostril", [(nslit, "#040912", None, 0), (nhl, "#4a8fd6", None, 0)], bleed="#0b1a30")

# 4-8. Gill slits (five separate stickers, front -> back)
for i in range(5):
    x0 = 35.2 - 1.05 * i
    top = 8.6 + 0.35 * i
    bot = 19.2 - 0.45 * i
    mid = (top + bot) / 2
    line = cubic((x0 + 0.35, top), (x0 - 0.55, mid - 2.5), (x0 - 0.55, mid + 2.5), (x0 + 0.35, bot), 60)
    slit = tapered_stroke(line, 0.24)
    hl = tapered_stroke([(x + 0.2, y) for x, y in line], 0.06, 0.0).difference(slit)
    add(f"gill_{i + 1}", [(slit, "#040912", None, 0), (hl, "#4a8fd6", None, 0)], bleed="#0b1a30")

# 9. Pectoral fin
pect = Polygon(path_pts((36.0, 20.2), [
    ("C", (34.5, 23.6), (31.0, 26.0), (27.8, 26.9)),   # leading edge to tip
    ("C", (29.5, 25.0), (30.8, 23.2), (31.6, 22.0)),   # trailing edge back up
    ("C", (33.2, 21.7), (34.8, 21.0), (36.0, 20.2)),   # base
])).buffer(0)
add("pectoral_fin", fin_layers(pect, 0.06), bleed="#0b1626")

# 10. First dorsal fin (drawn on the upper body, since the balloon is flat)
dors = Polygon(path_pts((29.0, 7.4), [
    ("C", (26.5, 5.3), (23.5, 4.2), (20.6, 4.2)),      # leading edge to tip
    ("C", (21.9, 5.4), (21.9, 6.8), (20.9, 8.1)),      # concave trailing edge
    ("C", (23.6, 7.5), (26.4, 7.3), (29.0, 7.4)),      # base
])).buffer(0)
dors = affinity.translate(dors, 0.4, 0.8)
add("dorsal_fin", fin_layers(dors, 0.06), bleed="#0b1626")

# 11. Second (small) dorsal fin
dors2 = Polygon(path_pts((13.8, 10.6), [
    ("C", (12.8, 9.9), (11.6, 9.4), (10.7, 9.4)),
    ("C", (11.2, 9.9), (11.2, 10.5), (10.9, 11.1)),
    ("C", (11.9, 10.8), (12.9, 10.6), (13.8, 10.6)),
])).buffer(0)
add("dorsal_fin_2", fin_layers(dors2, 0.05), bleed="#0b1626")

# 12. Pelvic fin
pelv = Polygon(path_pts((22.3, 23.0), [
    ("C", (20.8, 23.6), (19.2, 24.3), (17.8, 24.8)),
    ("C", (18.6, 24.1), (19.1, 23.6), (19.4, 23.2)),
    ("C", (20.4, 23.1), (21.3, 23.0), (22.3, 23.0)),
])).buffer(0)
add("pelvic_fin", fin_layers(pelv, 0.05), bleed="#0b1626")

# 13. Anal fin
anal = Polygon(path_pts((13.6, 20.6), [
    ("C", (12.8, 21.1), (11.9, 21.5), (11.0, 21.7)),
    ("C", (11.5, 21.2), (11.7, 20.8), (11.8, 20.4)),
    ("C", (12.4, 20.5), (13.0, 20.6), (13.6, 20.6)),
])).buffer(0)
add("anal_fin", fin_layers(anal, 0.05), bleed="#0b1626")

# 14. Tail (caudal) fin at the pointed end
tail = Polygon(path_pts((10.0, 15.2), [
    ("C", (8.2, 14.7), (6.6, 14.0), (5.4, 13.2)),      # up to upper lobe tip
    ("C", (5.6, 14.5), (6.0, 15.6), (6.6, 16.4)),      # down to the fork notch
    ("C", (6.2, 17.2), (5.9, 18.0), (5.8, 18.9)),      # down to lower lobe tip
    ("C", (7.0, 18.3), (8.5, 17.9), (10.0, 17.6)),     # back to the peduncle
    ("C", (10.3, 16.8), (10.3, 16.0), (10.0, 15.2)),
])).buffer(0)
add("tail_fin", fin_layers(tail, 0.06), bleed="#0b1626")


# ---------- writers ----------
def grad_defs(grads):
    s = []
    for gid, (kind, c0, c1) in grads.items():
        if kind == "lin":
            s.append(f'<linearGradient id="{gid}" x1="0" y1="0" x2="0" y2="1">'
                     f'<stop offset="0" stop-color="{c0}"/><stop offset="1" stop-color="{c1}"/></linearGradient>')
        else:
            s.append(f'<radialGradient id="{gid}" cx="0.4" cy="0.35" r="0.75">'
                     f'<stop offset="0" stop-color="{c0}"/><stop offset="1" stop-color="{c1}"/></radialGradient>')
    return "".join(s)


def part_body(p, cut):
    s = [f'<g id="print_{p["name"]}">',
         f'<path d="{geom_to_d(cut)}" fill="{p["bleed"]}"/>']
    for g, fill, stroke, sw in p["layers"]:
        st = f' stroke="{stroke}" stroke-width="{sw}" stroke-linejoin="round"' if stroke else ""
        s.append(f'<path d="{geom_to_d(g)}" fill="{fill}" fill-rule="evenodd"{st}/>')
    s.append("</g>")
    return "".join(s)


def cut_path(cut):
    # Spot-colour "CutContour" line used by most sticker / vinyl cutters.
    return f'<path id="CutContour" d="{geom_to_d(cut)}" fill="none" stroke="#ff00ff" stroke-width="0.01"/>'


all_grads = {}
report = []
part_files = []
for idx, p in enumerate(parts, 1):
    all_grads.update(p["grads"])
    shape = unary_union([g for g, *_ in p["layers"]])
    cut = shape.buffer(CUT_OFFSET, 32)
    p["cut"] = cut
    minx, miny, maxx, maxy = cut.bounds
    inside = SAFE.contains(cut)
    report.append((idx, p["name"], maxx - minx, maxy - miny, minx, miny, inside))
    pad = 0.25
    vx, vy, vw, vh = minx - pad, miny - pad, maxx - minx + 2 * pad, maxy - miny + 2 * pad
    svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{vw:.3f}in" height="{vh:.3f}in" '
           f'viewBox="{vx:.3f} {vy:.3f} {vw:.3f} {vh:.3f}">'
           f'<defs>{grad_defs(p["grads"])}</defs>{part_body(p, cut)}{cut_path(cut)}</svg>')
    fn = os.path.join(PARTS_DIR, f"{idx:02d}_{p['name']}.svg")
    with open(fn, "w", encoding="utf-8") as f:
        f.write(svg)
    part_files.append(fn)

# Placement guide, full size
g = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}in" height="{H}in" viewBox="0 0 {W} {H}">',
     f'<defs>{grad_defs(all_grads)}</defs>',
     '<rect width="55" height="30" fill="#ffffff"/>',
     f'<path d="{geom_to_d(BALLOON)}" fill="#e9eef4" stroke="#555" stroke-width="0.06" stroke-dasharray="0.4 0.25"/>',
     f'<path d="{geom_to_d(SAFE)}" fill="none" stroke="#9ab" stroke-width="0.03" stroke-dasharray="0.15 0.15"/>']
for idx, p in enumerate(parts, 1):
    g.append(part_body(p, p["cut"]))
    g.append(cut_path(p["cut"]))
for idx, p in enumerate(parts, 1):
    c = p["cut"].centroid
    lx, ly = c.x, p["cut"].bounds[1] - 0.25
    if p["name"].startswith("gill"):
        ly = p["cut"].bounds[1] - 0.25 - 0.0
    g.append(f'<text x="{lx:.2f}" y="{ly:.2f}" font-family="Arial" font-size="0.55" '
             f'text-anchor="middle" fill="#c00">{idx}</text>')
legend_y = 1.0
for idx, name, w, h, x, y, ok in report:
    g.append(f'<text x="0.6" y="{legend_y:.2f}" font-family="Arial" font-size="0.42" fill="#333">'
             f'{idx}. {name}  {w:.1f}x{h:.1f} in  @ x={x:.1f} y={y:.1f}</text>')
    legend_y += 0.55
g.append('<text x="0.6" y="29.4" font-family="Arial" font-size="0.42" fill="#333">'
         'Balloon 55 x 30 in. Positions = top-left of each sticker, measured from balloon\'s left (tail) end and top edge. '
         'Dashed = seam / safe margin. Magenta = cut line.</text>')
g.append("</svg>")
guide_svg = os.path.join(HERE, "placement_guide_55x30in.svg")
with open(guide_svg, "w", encoding="utf-8") as f:
    f.write("".join(g))


# PDFs + preview via MuPDF
def svg_to_pdf_doc(path):
    src = fitz.open(path)
    return fitz.open("pdf", src.convert_to_pdf())


guide = svg_to_pdf_doc(guide_svg)
guide.save(os.path.join(HERE, "placement_guide_55x30in.pdf"))
guide[0].get_pixmap(dpi=20).save(os.path.join(HERE, "preview.png"))

book = fitz.open()
for fn in part_files:
    book.insert_pdf(svg_to_pdf_doc(fn))
book.save(os.path.join(HERE, "shark_stickers_parts.pdf"))

for idx, name, w, h, x, y, ok in report:
    print(f"{idx:2d} {name:14s} {w:5.2f} x {h:5.2f} in  at ({x:5.2f},{y:5.2f})  inside={ok}")
print("guide page (pt):", guide[0].rect, " parts pages:", len(book))
