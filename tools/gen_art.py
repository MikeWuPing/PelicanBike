#!/usr/bin/env python3
"""Compile the SVG scene (docs/reference/index.html) into C display lists.

Outputs ArtData.h / ArtData.c into PelicanBikePkg/Application/PelicanBike.
The C runtime (Gfx.c + Scene.c) executes these display lists with its own
anti-aliased software rasterizer; animation transforms are applied per frame.

Pure ASCII output (EDK2 BaseTools / MSVC friendly).
"""
import argparse
import math
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

TOL = 0.14  # Bezier flatten tolerance in scene units

# XF slots (must match ArtData.h enum)
XF = {
    "STATIC": 0, "BODY": 1, "FAR_WING": 2, "THIGH_FAR": 3, "SHIN_FAR": 4,
    "CRANK_FAR": 5, "PEDAL_FAR": 6, "WHEEL_REAR": 7, "WHEEL_FRONT": 8,
    "SPROCKET": 9, "CHAINRING": 10, "THIGH_NEAR": 11, "SHIN_NEAR": 12,
    "CRANK_NEAR": 13, "PEDAL_NEAR": 14, "SCARF_B": 15, "SCARF_A": 16,
    "WING_NEAR": 17, "HEAD": 18, "SUN_RAYS": 19, "SUN_CORE": 20,
}
XF_NAMES = ["XF_" + k for k in XF]

CLASS_XF = {
    "wing-far": "FAR_WING", "thigh-far": "THIGH_FAR", "shin-far": "SHIN_FAR",
    "crank-far": "CRANK_FAR", "pedal-far": "PEDAL_FAR", "sprocket": "SPROCKET",
    "chainring": "CHAINRING", "thigh-near": "THIGH_NEAR", "shin-near": "SHIN_NEAR",
    "crank-near": "CRANK_NEAR", "pedal-near": "PEDAL_NEAR", "body-bob": "BODY",
    "scarf-tail-b": "SCARF_B", "scarf-tail-a": "SCARF_A", "wing-near": "WING_NEAR",
    "head-nod": "HEAD",
}

# Output list names (order = LIST_* enum)
LISTS = [
    "LIST_BASE", "LIST_ROAD_BASE", "LIST_SUN_RAYS", "LIST_SUN_CORE",
    "LIST_TILE_CLOUDS", "LIST_TILE_HILLS_FAR", "LIST_TILE_HILLS_NEAR",
    "LIST_TILE_MID", "LIST_TILE_NEAR", "LIST_TILE_ROAD", "LIST_TILE_FG",
    "LIST_WHEEL",
    "LIST_R_FAR_WING", "LIST_R_FAR_LEG", "LIST_R_FAR_CRANK", "LIST_R_FAR_PEDAL",
    "LIST_R_BIKE", "LIST_R_CHAINRING", "LIST_R_NEAR_LEG", "LIST_R_NEAR_CRANK",
    "LIST_R_NEAR_PEDAL", "LIST_R_BODY", "LIST_R_SCARF", "LIST_R_NEAR_WING",
    "LIST_R_HEAD",
]

# (symbol id, list name, expected tile width, speed)
TILE_DEFS = [
    ("tile-clouds", "LIST_TILE_CLOUDS", 1400.0, 17.5),
    ("tile-hills-far", "LIST_TILE_HILLS_FAR", 1200.0, 30.0),
    ("tile-hills-near", "LIST_TILE_HILLS_NEAR", 1200.0, 1200.0 / 26.0),
    ("tile-mid", "LIST_TILE_MID", 1200.0, 130.0),
    ("tile-near", "LIST_TILE_NEAR", 600.0, 300.0),
    ("tile-road", "LIST_TILE_ROAD", 2.0 * math.pi * 88.0, 2.0 * math.pi * 88.0),
    ("tile-fg", "LIST_TILE_FG", 700.0, 700.0),
]


def lname(tag):
    return tag.split("}")[-1]


def parse_color(s):
    s = s.strip()
    if s.startswith("#"):
        h = s[1:]
        if len(h) == 3:
            h = "".join(c * 2 for c in h)
        return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16))
    named = {"white": (255, 255, 255), "black": (0, 0, 0)}
    return named.get(s.lower(), (0, 0, 0))


def argb(rgb, alpha=1.0):
    a = max(0, min(255, int(round(alpha * 255.0))))
    return (a << 24) | (rgb[0] << 16) | (rgb[1] << 8) | rgb[2]


# ---------------- affine transforms ----------------
IDENT = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)


def mat_mul(A, B):
    """A after B."""
    return (
        A[0] * B[0] + A[2] * B[1],
        A[1] * B[0] + A[3] * B[1],
        A[0] * B[2] + A[2] * B[3],
        A[1] * B[2] + A[3] * B[3],
        A[0] * B[4] + A[2] * B[5] + A[4],
        A[1] * B[4] + A[3] * B[5] + A[5],
    )


def mat_apply(m, x, y):
    return (m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5])


def parse_transform(s):
    m = IDENT
    if not s:
        return m
    for name, argstr in re.findall(r"([A-Za-z]+)\s*\(([^)]*)\)", s):
        vals = [float(v) for v in re.findall(r"[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?", argstr)]
        if name == "translate":
            tx = vals[0]
            ty = vals[1] if len(vals) > 1 else 0.0
            t = (1.0, 0.0, 0.0, 1.0, tx, ty)
        elif name == "scale":
            sx = vals[0]
            sy = vals[1] if len(vals) > 1 else sx
            t = (sx, 0.0, 0.0, sy, 0.0, 0.0)
        elif name == "rotate":
            a = math.radians(vals[0])
            ca, sa = math.cos(a), math.sin(a)
            t = (ca, sa, -sa, ca, 0.0, 0.0)
            if len(vals) >= 3:
                cx, cy = vals[1], vals[2]
                t = mat_mul(mat_mul((1.0, 0.0, 0.0, 1.0, cx, cy), t), (1.0, 0.0, 0.0, 1.0, -cx, -cy))
        elif name == "matrix":
            t = tuple(vals[:6])
        else:
            raise ValueError("unsupported transform: " + name)
        m = mat_mul(m, t)
    return m


# ---------------- path flattening ----------------
def flatten_cubic(p0, p1, p2, p3, out, depth=0):
    # flatness: max distance of control points from chord
    dx, dy = p3[0] - p0[0], p3[1] - p0[1]
    d2 = dx * dx + dy * dy
    if d2 < 1e-12:
        flat = max(math.hypot(p1[0] - p0[0], p1[1] - p0[1]), math.hypot(p2[0] - p0[0], p2[1] - p0[1]))
    else:
        inv = 1.0 / math.sqrt(d2)
        flat = max(abs((p1[0] - p0[0]) * dy - (p1[1] - p0[1]) * dx) * inv,
                   abs((p2[0] - p0[0]) * dy - (p2[1] - p0[1]) * dx) * inv)
    if flat <= TOL or depth >= 7:
        out.append(p3)
        return
    p01 = ((p0[0] + p1[0]) * 0.5, (p0[1] + p1[1]) * 0.5)
    p12 = ((p1[0] + p2[0]) * 0.5, (p1[1] + p2[1]) * 0.5)
    p23 = ((p2[0] + p3[0]) * 0.5, (p2[1] + p3[1]) * 0.5)
    p012 = ((p01[0] + p12[0]) * 0.5, (p01[1] + p12[1]) * 0.5)
    p123 = ((p12[0] + p23[0]) * 0.5, (p12[1] + p23[1]) * 0.5)
    mid = ((p012[0] + p123[0]) * 0.5, (p012[1] + p123[1]) * 0.5)
    flatten_cubic(p0, p01, p012, mid, out, depth + 1)
    flatten_cubic(mid, p123, p23, p3, out, depth + 1)


def parse_path(d):
    """Return list of (points, closed). Supports M,L,H,V,C,S,Q,T,Z (absolute/relative)."""
    tokens = re.findall(r"[MmLlHhVvCcSsQqTtZz]|[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?", d)
    i = 0
    cmd = None
    cur = (0.0, 0.0)
    start = (0.0, 0.0)
    last_c2 = None
    last_q = None
    subpaths = []
    pts = None
    closed = False

    def flush():
        nonlocal pts, closed
        if pts is not None and len(pts) >= 2:
            subpaths.append((pts, closed))
        pts = None
        closed = False

    def num():
        nonlocal i
        v = float(tokens[i])
        i += 1
        return v

    while i < len(tokens):
        if tokens[i].isalpha():
            cmd = tokens[i]
            i += 1
            if cmd in "Zz":
                if pts is not None:
                    closed = True
                    flush()
                    cur = start
                last_c2 = None
                last_q = None
                continue
        c = cmd
        rel = c.islower()
        cu = c.upper()
        if cu == "M":
            x, y = num(), num()
            if rel:
                x += cur[0]; y += cur[1]
            flush()
            cur = (x, y)
            start = cur
            pts = [cur]
            cmd = "l" if rel else "L"
            last_c2 = None
            last_q = None
        elif cu == "L":
            x, y = num(), num()
            if rel:
                x += cur[0]; y += cur[1]
            cur = (x, y)
            pts.append(cur)
            last_c2 = None
            last_q = None
        elif cu == "H":
            x = num()
            if rel:
                x += cur[0]
            cur = (x, cur[1])
            pts.append(cur)
            last_c2 = None
            last_q = None
        elif cu == "V":
            y = num()
            if rel:
                y += cur[1]
            cur = (cur[0], y)
            pts.append(cur)
            last_c2 = None
            last_q = None
        elif cu == "C":
            x1, y1, x2, y2, x, y = num(), num(), num(), num(), num(), num()
            if rel:
                x1 += cur[0]; y1 += cur[1]; x2 += cur[0]; y2 += cur[1]; x += cur[0]; y += cur[1]
            p1, p2, p3 = (x1, y1), (x2, y2), (x, y)
            flatten_cubic(cur, p1, p2, p3, pts)
            cur = p3
            last_c2 = p2
            last_q = None
        elif cu == "S":
            x2, y2, x, y = num(), num(), num(), num()
            if rel:
                x2 += cur[0]; y2 += cur[1]; x += cur[0]; y += cur[1]
            p1 = (2 * cur[0] - last_c2[0], 2 * cur[1] - last_c2[1]) if last_c2 else cur
            p2, p3 = (x2, y2), (x, y)
            flatten_cubic(cur, p1, p2, p3, pts)
            cur = p3
            last_c2 = p2
            last_q = None
        elif cu == "Q":
            qx, qy, x, y = num(), num(), num(), num()
            if rel:
                qx += cur[0]; qy += cur[1]; x += cur[0]; y += cur[1]
            p0, q, p2 = cur, (qx, qy), (x, y)
            c1 = (p0[0] + 2.0 / 3.0 * (q[0] - p0[0]), p0[1] + 2.0 / 3.0 * (q[1] - p0[1]))
            c2 = (p2[0] + 2.0 / 3.0 * (q[0] - p2[0]), p2[1] + 2.0 / 3.0 * (q[1] - p2[1]))
            flatten_cubic(p0, c1, c2, p2, pts)
            cur = p2
            last_q = q
            last_c2 = None
        elif cu == "T":
            x, y = num(), num()
            if rel:
                x += cur[0]; y += cur[1]
            q = (2 * cur[0] - last_q[0], 2 * cur[1] - last_q[1]) if last_q else cur
            p0, p2 = cur, (x, y)
            c1 = (p0[0] + 2.0 / 3.0 * (q[0] - p0[0]), p0[1] + 2.0 / 3.0 * (q[1] - p0[1]))
            c2 = (p2[0] + 2.0 / 3.0 * (q[0] - p2[0]), p2[1] + 2.0 / 3.0 * (q[1] - p2[1]))
            flatten_cubic(p0, c1, c2, p2, pts)
            cur = p2
            last_q = q
            last_c2 = None
        else:
            raise ValueError("unsupported path command: " + c)
    flush()
    return subpaths


# ---------------- shape builders ----------------
def circle_pts(cx, cy, r, n):
    return [(cx + r * math.cos(2 * math.pi * k / n), cy + r * math.sin(2 * math.pi * k / n)) for k in range(n)]


def ellipse_pts(cx, cy, rx, ry, n):
    return [(cx + rx * math.cos(2 * math.pi * k / n), cy + ry * math.sin(2 * math.pi * k / n)) for k in range(n)]


def rrect_pts(x, y, w, h, rx, ry):
    rx = min(rx, w * 0.5)
    ry = min(ry, h * 0.5)
    pts = []
    corners = [
        (x + w - rx, y + ry, -90, 0),
        (x + w - rx, y + h - ry, 0, 90),
        (x + rx, y + h - ry, 90, 180),
        (x + rx, y + ry, 180, 270),
    ]
    for cx, cy, a0, a1 in corners:
        for k in range(6):
            a = math.radians(a0 + (a1 - a0) * k / 5.0)
            pts.append((cx + rx * math.cos(a), cy + ry * math.sin(a)))
    return pts


def poly_bbox(pts):
    xs = [p[0] for p in pts]
    ys = [p[1] for p in pts]
    return min(xs), min(ys), max(xs), max(ys)


def signed_area(pts):
    s = 0.0
    n = len(pts)
    for i in range(n):
        x0, y0 = pts[i]
        x1, y1 = pts[(i + 1) % n]
        s += x0 * y1 - x1 * y0
    return 0.5 * s


def clip_polygon(subject, clip):
    """Sutherland-Hodgman, clip polygon must be convex (normalized positive area)."""
    if len(subject) < 3 or len(clip) < 3:
        return []
    if signed_area(clip) < 0:
        clip = list(reversed(clip))
    out = subject
    for i in range(len(clip)):
        a = clip[i]
        b = clip[(i + 1) % len(clip)]
        ex, ey = b[0] - a[0], b[1] - a[1]
        inp = out
        out = []
        if not inp:
            break
        for j in range(len(inp)):
            s = inp[j]
            e = inp[(j + 1) % len(inp)]
            cs = ex * (s[1] - a[1]) - ey * (s[0] - a[0])
            ce = ex * (e[1] - a[1]) - ey * (e[0] - a[0])
            ins_s = cs >= -1e-9
            ins_e = ce >= -1e-9
            if ins_e:
                if not ins_s:
                    t = cs / (cs - ce)
                    out.append((s[0] + t * (e[0] - s[0]), s[1] + t * (e[1] - s[1])))
                out.append(e)
            elif ins_s:
                t = cs / (cs - ce)
                out.append((s[0] + t * (e[0] - s[0]), s[1] + t * (e[1] - s[1])))
    return out


def split_dashes(pts, closed, pattern):
    """Split polyline into dash sub-polylines. pattern = [dash, gap, ...]."""
    if not pattern or len(pattern) < 2:
        return [(pts, closed)]
    segs = []
    n = len(pts)
    total = 0.0
    rng = range(n) if closed else range(n - 1)
    for i in rng:
        a = pts[i]
        b = pts[(i + 1) % n]
        l = math.hypot(b[0] - a[0], b[1] - a[1])
        if l > 1e-9:
            segs.append((total, total + l, a, b))
            total += l
    if total <= 1e-6:
        return []
    # dash intervals along [0,total]
    intervals = []
    s = 0.0
    idx = 0
    while s < total:
        dash = pattern[idx % len(pattern)]
        if idx % 2 == 0 and dash > 1e-6:
            intervals.append((s, min(total, s + dash)))
        s += dash
        idx += 1
    if closed and len(pattern) % 2 == 1:
        pass
    result = []
    for a0, a1 in intervals:
        if a1 - a0 < 0.05:
            continue
        sub = []
        for (s0, s1, pa, pb) in segs:
            if s1 <= a0 or s0 >= a1:
                continue
            if s0 >= a0 and s1 <= a1:
                if not sub:
                    sub.append(pa)
                sub.append(pb)
            else:
                ta = max(a0, s0)
                tb = min(a1, s1)
                def at(t):
                    f = (t - s0) / (s1 - s0)
                    return (pa[0] + f * (pb[0] - pa[0]), pa[1] + f * (pb[1] - pa[1]))
                if not sub:
                    sub.append(at(ta))
                else:
                    # avoid duplicate when contiguous
                    if abs(sub[-1][0] - at(ta)[0]) > 1e-6 or abs(sub[-1][1] - at(ta)[1]) > 1e-6:
                        sub.append(at(ta))
                sub.append(at(tb))
        if len(sub) >= 2:
            result.append((sub, False))
    return result


# ---------------- compiler ----------------
class Compiler:
    def __init__(self, svg_root):
        self.root = svg_root
        self.ids = {}
        for el in self.root.iter():
            i = el.get("id")
            if i:
                self.ids[i] = el
        self.grads = {}
        for el in self.root.iter():
            t = lname(el.tag)
            if t in ("linearGradient", "radialGradient"):
                self._parse_grad(el, t)
        self.clips = {}
        self.paints = []
        self.paint_map = {}
        self.cmds = []
        self.pts = []
        self.pt_map = {}
        self.lists = {n: [0, 0] for n in LISTS}
        self.tiles = []

    def _parse_grad(self, el, t):
        gid = el.get("id")
        stops = []
        for ch in el:
            if lname(ch.tag) != "stop":
                continue
            off = ch.get("offset", "0").strip()
            offv = float(off[:-1]) / 100.0 if off.endswith("%") else float(off)
            col = parse_color(ch.get("stop-color", "#000000"))
            op = float(ch.get("stop-opacity", "1"))
            stops.append((offv, col, op))
        if t == "linearGradient":
            self.grads[gid] = {
                "type": 1, "stops": stops,
                "x1": float(el.get("x1", "0")), "y1": float(el.get("y1", "0")),
                "x2": float(el.get("x2", "1")), "y2": float(el.get("y2", "0")),
            }
        else:
            self.grads[gid] = {
                "type": 2, "stops": stops,
                "cx": float(el.get("cx", "0.5")), "cy": float(el.get("cy", "0.5")),
                "r": float(el.get("r", "0.5")),
            }

    def get_clip(self, cid):
        if cid in self.clips:
            return self.clips[cid]
        el = self.ids.get(cid)
        poly = None
        if el is not None:
            for ch in el:
                if lname(ch.tag) == "path":
                    sp = parse_path(ch.get("d", ""))
                    if sp:
                        poly = sp[0][0]
                        break
        self.clips[cid] = poly
        return poly

    def add_paint(self, key, data):
        if key in self.paint_map:
            return self.paint_map[key]
        idx = len(self.paints)
        self.paints.append(data)
        self.paint_map[key] = idx
        return idx

    def resolve_paint(self, value, bbox, alpha_mul):
        if value is None or value == "none" or value == "":
            return None
        value = value.strip()
        if value.startswith("url(#"):
            gid = value[5:value.index(")")]
            g = self.grads[gid]
            x0, y0, x1, y1 = bbox
            w = max(1e-6, x1 - x0)
            h = max(1e-6, y1 - y0)
            stops = []
            for off, col, op in g["stops"]:
                stops.append((off, argb(col, op * alpha_mul)))
            if g["type"] == 1:
                p0 = (x0 + g["x1"] * w, y0 + g["y1"] * h)
                p1 = (x0 + g["x2"] * w, y0 + g["y2"] * h)
                geom = (p0[0], p0[1], p1[0], p1[1])
            else:
                geom = (x0 + g["cx"] * w, y0 + g["cy"] * h, g["r"] * w, g["r"] * h)
            data = {"type": g["type"], "stops": stops, "geom": geom, "color": 0}
            key = (g["type"], tuple((round(s[0], 4), s[1]) for s in stops), tuple(round(v, 3) for v in geom))
            return self.add_paint(key, data)
        col = parse_color(value)
        data = {"type": 0, "stops": [], "geom": (0, 0, 0, 0), "color": argb(col, alpha_mul)}
        key = (0, data["color"])
        return self.add_paint(key, data)

    def intern_points(self, pts):
        key = tuple((round(x, 2), round(y, 2)) for x, y in pts)
        if key in self.pt_map:
            return self.pt_map[key]
        start = len(self.pts)
        for x, y in pts:
            self.pts.append(round(x, 2))
            self.pts.append(round(y, 2))
        self.pt_map[key] = start
        return start

    def add_cmd(self, op, xf, paint, pts, closed, width):
        if paint is None or len(pts) < 2:
            return
        start = self.intern_points(pts)
        self.cmds.append({
            "op": op, "xf": xf, "paint": paint, "pts": start, "count": len(pts),
            "closed": 1 if closed else 0, "width": width,
        })

    def emit_shape(self, pts, closed, style, opacity, xf, clip_poly=None):
        if len(pts) < 2:
            return
        bbox = poly_bbox(pts)
        fill = style.get("fill", "#000000")
        stroke = style.get("stroke", "none")
        width = float(style.get("stroke-width", "1"))
        fill_op = float(style.get("fill-opacity", "1"))
        stroke_op = float(style.get("stroke-opacity", "1"))
        dash = style.get("stroke-dasharray", None)

        if fill not in ("none", "", None) and len(pts) >= 3:
            fpts = pts
            if clip_poly:
                fpts = clip_polygon(pts, clip_poly)
            if len(fpts) >= 3:
                paint = self.resolve_paint(fill, bbox, opacity * fill_op)
                self.add_cmd(0, xf, paint, fpts, True, 0.0)

        if stroke not in ("none", "", None) and width > 0:
            paint = self.resolve_paint(stroke, bbox, opacity * stroke_op)
            pattern = None
            if dash:
                pattern = [float(v) for v in re.findall(r"[-+]?(?:\d*\.\d+|\d+\.?)", dash)]
            if pattern:
                for sub, sub_closed in split_dashes(pts, closed, pattern):
                    self.add_cmd(1, xf, paint, sub, sub_closed, width)
            else:
                self.add_cmd(1, xf, paint, pts, closed, width)

    def compile_element(self, el, xf, transform, style, opacity, clip_poly=None):
        t = lname(el.tag)
        st = dict(style)
        for k in ("fill", "stroke", "stroke-width", "stroke-linecap", "stroke-linejoin",
                  "fill-opacity", "stroke-opacity", "stroke-dasharray"):
            if el.get(k) is not None:
                st[k] = el.get(k)
        op = opacity * float(el.get("opacity", "1"))
        cls = (el.get("class") or "").split()
        for c in cls:
            if c in CLASS_XF:
                xf = XF[CLASS_XF[c]]
        tf = mat_mul(transform, parse_transform(el.get("transform", "")))
        cp = clip_poly
        cp_attr = el.get("clip-path")
        if cp_attr and cp_attr.startswith("url(#"):
            cid = cp_attr[5:cp_attr.index(")")]
            cp = self.get_clip(cid)

        if t in ("g", "svg"):
            for ch in el:
                self.compile_element(ch, xf, tf, st, op, cp)
            return
        if t == "use":
            href = el.get("href") or el.get("{http://www.w3.org/1999/xlink}href")
            if not href or not href.startswith("#"):
                return
            ref = self.ids.get(href[1:])
            if ref is None:
                print("WARN missing use target", href, file=sys.stderr)
                return
            ux = float(el.get("x", "0"))
            uy = float(el.get("y", "0"))
            ut = mat_mul(tf, (1.0, 0.0, 0.0, 1.0, ux, uy))
            # style on use overrides referenced element's inherited style
            self.compile_element(ref, xf, ut, st, op, cp)
            return

        if t == "path":
            d = el.get("d", "")
            for pts, closed in parse_path(d):
                tp = [mat_apply(tf, x, y) for x, y in pts]
                self.emit_shape(tp, closed, st, op, xf, cp)
            return
        if t in ("circle", "ellipse"):
            cx = float(el.get("cx", "0"))
            cy = float(el.get("cy", "0"))
            if t == "circle":
                rx = ry = float(el.get("r", "0"))
            else:
                rx = float(el.get("rx", "0"))
                ry = float(el.get("ry", "0"))
            rmax = max(rx, ry)
            nf = max(12, min(56, int(rmax * 0.8) + 12))
            ns = max(16, min(72, int(rmax * 0.9) + 16))
            n = max(nf, ns) if st.get("stroke", "none") not in ("none", "", None) else nf
            pts = [mat_apply(tf, x, y) for x, y in ellipse_pts(cx, cy, rx, ry, n)]
            self.emit_shape(pts, True, st, op, xf, cp)
            return
        if t == "rect":
            x = float(el.get("x", "0"))
            y = float(el.get("y", "0"))
            w = float(el.get("width", "0"))
            h = float(el.get("height", "0"))
            rx = el.get("rx")
            ry = el.get("ry")
            if rx is not None or ry is not None:
                rxv = float(rx if rx is not None else ry)
                ryv = float(ry if ry is not None else rxv)
                pts = rrect_pts(x, y, w, h, rxv, ryv)
            else:
                pts = [(x, y), (x + w, y), (x + w, y + h), (x, y + h)]
            tp = [mat_apply(tf, px, py) for px, py in pts]
            self.emit_shape(tp, True, st, op, xf, cp)
            return
        if t == "line":
            x1 = float(el.get("x1", "0")); y1 = float(el.get("y1", "0"))
            x2 = float(el.get("x2", "0")); y2 = float(el.get("y2", "0"))
            tp = [mat_apply(tf, x1, y1), mat_apply(tf, x2, y2)]
            st2 = dict(st)
            st2["fill"] = "none"
            self.emit_shape(tp, False, st2, op, xf, cp)
            return
        # ignore title/desc/defs etc.
        return

    def begin(self, name):
        self.lists[name][0] = len(self.cmds)

    def end(self, name):
        s = self.lists[name][0]
        self.lists[name][1] = len(self.cmds) - s

    def compile_group_by_class(self, cls, xf, name=None, skip_classes=(), skip_arcs=False):
        if name:
            self.begin(name)
        # find element with class containing cls (search in svg tree, outside defs is fine)
        for el in self.root.iter():
            c = (el.get("class") or "").split()
            if cls in c and lname(el.tag) == "g":
                for ch in el:
                    cc = (ch.get("class") or "").split()
                    if any(s in cc for s in skip_classes):
                        continue
                    if skip_arcs and lname(ch.tag) == "path" and re.search(r"[Aa]", ch.get("d", "")):
                        continue
                    self.compile_element(ch, xf, IDENT, {"fill": "#000000", "stroke": "none", "stroke-width": "1"}, 1.0)
                break
        if name:
            self.end(name)

    def compile_symbol(self, sid, xf, name, tile_meta=None, skip_classes=(), skip_arcs=False, pre_filter=None):
        self.begin(name)
        el = self.ids[sid]
        if tile_meta is not None:
            # compile children of tile group directly
            for ch in el:
                cc = (ch.get("class") or "").split()
                if any(s in cc for s in skip_classes):
                    continue
                if skip_arcs and lname(ch.tag) == "path" and re.search(r"[Aa]", ch.get("d", "")):
                    continue
                if pre_filter and not pre_filter(ch):
                    continue
                self.compile_element(ch, xf, IDENT, {"fill": "#000000", "stroke": "none", "stroke-width": "1"}, 1.0)
        else:
            self.compile_element(el, xf, IDENT, {"fill": "#000000", "stroke": "none", "stroke-width": "1"}, 1.0)
        self.end(name)

    def compile_list_children(self, layer_id, name, xf=0, skip_classes=(), skip_arcs=False):
        self.begin(name)
        el = self.ids[layer_id]
        for ch in el:
            cc = (ch.get("class") or "").split()
            if any(s in cc for s in skip_classes):
                continue
            if skip_arcs and lname(ch.tag) == "path" and re.search(r"[Aa]", ch.get("d", "")):
                continue
            self.compile_element(ch, xf, IDENT, {"fill": "#000000", "stroke": "none", "stroke-width": "1"}, 1.0)
        self.end(name)

    def compute_band(self, name):
        s, c = self.lists[name]
        ymin, ymax = 1e9, -1e9
        for cmd in self.cmds[s:s + c]:
            pad = (cmd["width"] * 0.5) if cmd["op"] == 1 else 0.0
            n = cmd["count"]
            for k in range(n):
                y = self.pts[cmd["pts"] + 2 * k + 1]
                ymin = min(ymin, y - pad)
                ymax = max(ymax, y + pad)
        return ymin, ymax

    def build(self):
        # base frame: sky rect, sun glow, road base
        self.begin("LIST_BASE")
        sky = self.ids["layer-sky"]
        first_rect = next(ch for ch in sky if lname(ch.tag) == "rect")
        self.compile_element(first_rect, 0, IDENT, {"fill": "#000000", "stroke": "none", "stroke-width": "1"}, 1.0)
        sun = self.ids["sun"]
        for ch in sun:
            cc = (ch.get("class") or "").split()
            if lname(ch.tag) == "circle" and "sun-core" not in cc:
                self.compile_element(ch, 0, IDENT, {"fill": "#000000", "stroke": "none", "stroke-width": "1"}, 1.0)
                break
        self.end("LIST_BASE")
        self.begin("LIST_ROAD_BASE")
        self.compile_element(self.ids["layer-road-base"], 0, IDENT, {"fill": "#000000", "stroke": "none", "stroke-width": "1"}, 1.0)
        self.end("LIST_ROAD_BASE")

        # sun rays + core (only the matching class groups, not the whole sun)
        for cls, xfn, lname_ in (("sun-rays", "SUN_RAYS", "LIST_SUN_RAYS"), ("sun-core", "SUN_CORE", "LIST_SUN_CORE")):
            self.begin(lname_)
            for ch in self.ids["sun"]:
                if cls in (ch.get("class") or "").split():
                    self.compile_element(ch, XF[xfn], IDENT, {"fill": "#000000", "stroke": "none", "stroke-width": "1"}, 1.0)
            self.end(lname_)

        # tiles
        for sid, list_name, tw, speed in TILE_DEFS:
            self.compile_symbol(sid, 0, list_name, tile_meta=True)
            y0, y1 = self.compute_band(list_name)
            y0 = max(0.0, math.floor(y0 - 2.0))
            y1 = min(675.0, math.ceil(y1 + 2.0))
            self.tiles.append({"name": list_name, "w": tw, "y0": y0, "y1": y1, "speed": speed})

        # wheel art (local coords around 0,0)
        self.compile_symbol("wheel-art", XF["WHEEL_REAR"], "LIST_WHEEL")

        # rider layers in draw order
        self.compile_list_children("layer-far-wing", "LIST_R_FAR_WING")
        self.compile_list_children("layer-far-leg", "LIST_R_FAR_LEG")
        self.compile_list_children("layer-far-crank", "LIST_R_FAR_CRANK")
        self.compile_list_children("layer-far-pedal", "LIST_R_FAR_PEDAL")
        # layer-bike: skip chainring group (separate) and chain paths (contain arc)
        self.compile_list_children("layer-bike", "LIST_R_BIKE", skip_classes=("chainring",), skip_arcs=True)
        self.compile_group_by_class("chainring", XF["CHAINRING"], "LIST_R_CHAINRING")
        self.compile_list_children("layer-near-leg", "LIST_R_NEAR_LEG")
        self.compile_list_children("layer-near-crank", "LIST_R_NEAR_CRANK")
        self.compile_list_children("layer-near-pedal", "LIST_R_NEAR_PEDAL")
        self.compile_list_children("layer-body", "LIST_R_BODY")
        self.compile_list_children("layer-scarf", "LIST_R_SCARF")
        self.compile_list_children("layer-near-wing", "LIST_R_NEAR_WING")
        self.compile_list_children("layer-head", "LIST_R_HEAD")

    def write(self, out_dir):
        out_dir = Path(out_dir)
        h = []
        c = []
        h.append("/* Auto-generated by tools/gen_art.py from docs/reference/index.html. Do not edit. */")
        h.append("#ifndef PELICAN_ART_DATA_H")
        h.append("#define PELICAN_ART_DATA_H")
        h.append("")
        h.append("#include <Uefi.h>")
        h.append("")
        h.append("#define ART_OP_FILL    0")
        h.append("#define ART_OP_STROKE  1")
        h.append("")
        h.append("enum {")
        h.append("  " + ", ".join(f"{n} = {i}" for i, n in enumerate(XF_NAMES)) + ",")
        h.append(f"  XF_COUNT")
        h.append("};")
        h.append("")
        h.append("enum {")
        for i, n in enumerate(LISTS):
            h.append(f"  {n} = {i},")
        h.append(f"  LIST_COUNT")
        h.append("};")
        h.append("")
        h.append(f"#define ART_TILE_COUNT {len(self.tiles)}")
        h.append("enum { ART_TILE_CLOUDS = 0, ART_TILE_HILLS_FAR, ART_TILE_HILLS_NEAR, ART_TILE_MID, ART_TILE_NEAR, ART_TILE_ROAD, ART_TILE_FG };")
        h.append("")
        h.append("typedef struct {")
        h.append("  UINT8  Type;      /* 0 solid, 1 linear, 2 radial */")
        h.append("  UINT8  Stops;")
        h.append("  UINT16 Pad;")
        h.append("  UINT32 Color;     /* 0xAARRGGBB */")
        h.append("  float  X0, Y0, X1, Y1; /* linear p0,p1 or radial cx,cy,rx,ry */")
        h.append("  UINT32 StopCol[4];")
        h.append("  float  StopPos[4];")
        h.append("} ART_PAINT;")
        h.append("")
        h.append("typedef struct {")
        h.append("  UINT8  Op;        /* ART_OP_FILL / ART_OP_STROKE */")
        h.append("  UINT8  Xf;")
        h.append("  UINT8  Closed;")
        h.append("  UINT8  Pad;")
        h.append("  UINT16 Paint;")
        h.append("  UINT32 Pts;       /* float index into gArtPts */")
        h.append("  UINT32 Count;")
        h.append("  float  Width;")
        h.append("} ART_CMD;")
        h.append("")
        h.append("typedef struct {")
        h.append("  UINT16 CmdStart;")
        h.append("  UINT16 CmdCount;")
        h.append("  float  W;         /* tile width in scene units */")
        h.append("  float  Y0, Y1;    /* tile band in scene units */")
        h.append("  float  Speed;     /* scene units per second, leftwards */")
        h.append("} ART_TILE_META;")
        h.append("")
        h.append("extern const ART_PAINT gArtPaints[];")
        h.append("extern const ART_CMD gArtCmds[];")
        h.append("extern const float gArtPts[];")
        h.append("extern const ART_TILE_META gArtTiles[ART_TILE_COUNT];")
        h.append("extern const UINT16 gArtListStart[LIST_COUNT];")
        h.append("extern const UINT16 gArtListCount[LIST_COUNT];")
        h.append("")
        h.append("#endif")
        (out_dir / "ArtData.h").write_text("\n".join(h) + "\n", encoding="ascii")

        c.append("/* Auto-generated by tools/gen_art.py. Do not edit. */")
        c.append('#include "ArtData.h"')
        c.append("")
        c.append(f"const ART_PAINT gArtPaints[{len(self.paints)}] = {{")
        for p in self.paints:
            if p["type"] == 0:
                c.append(f"  {{ 0, 0, 0, 0x{p['color']:08X}u, 0.0f, 0.0f, 0.0f, 0.0f, {{0,0,0,0}}, {{0,0,0,0}} }},")
            else:
                geom = ", ".join(f"{v:.3f}f" for v in p["geom"])
                sc = [0, 0, 0, 0]
                sp = [0.0, 0.0, 0.0, 0.0]
                for i, (off, col) in enumerate(p["stops"][:4]):
                    sp[i] = off
                    sc[i] = col
                c.append(f"  {{ {p['type']}, {min(4, len(p['stops']))}, 0, 0u, {geom}, {{" +
                         ", ".join(f"0x{v:08X}u" for v in sc) + "}, {" + ", ".join(f"{v:.4f}f" for v in sp) + "} },")
        c.append("};")
        c.append("")
        c.append(f"const float gArtPts[{len(self.pts)}] = {{")
        for i in range(0, len(self.pts), 12):
            c.append("  " + ", ".join(f"{v:.2f}f" for v in self.pts[i:i + 12]) + ",")
        c.append("};")
        c.append("")
        c.append(f"const ART_CMD gArtCmds[{len(self.cmds)}] = {{")
        for cmd in self.cmds:
            c.append(f"  {{ {cmd['op']}, {cmd['xf']}, {cmd['closed']}, 0, {cmd['paint']}, {cmd['pts']}u, {cmd['count']}u, {cmd['width']:.2f}f }},")
        c.append("};")
        c.append("")
        c.append(f"const ART_TILE_META gArtTiles[ART_TILE_COUNT] = {{")
        for t in self.tiles:
            s, n = self.lists[t["name"]]
            c.append(f"  {{ {s}, {n}, {t['w']:.4f}f, {t['y0']:.1f}f, {t['y1']:.1f}f, {t['speed']:.4f}f }},")
        c.append("};")
        c.append("")
        c.append(f"const UINT16 gArtListStart[LIST_COUNT] = {{")
        c.append("  " + ", ".join(str(self.lists[n][0]) for n in LISTS))
        c.append("};")
        c.append(f"const UINT16 gArtListCount[LIST_COUNT] = {{")
        c.append("  " + ", ".join(str(self.lists[n][1]) for n in LISTS))
        c.append("};")
        (out_dir / "ArtData.c").write_text("\n".join(c) + "\n", encoding="ascii")
        print(f"paints={len(self.paints)} cmds={len(self.cmds)} pts={len(self.pts)//2} lists={len(LISTS)}")
        for n in LISTS:
            s, k = self.lists[n]
            print(f"  {n:24s} cmds={k:4d} start={s}")
        for t in self.tiles:
            print(f"  tile {t['name']:22s} W={t['w']:.2f} Y=[{t['y0']:.0f},{t['y1']:.0f}] speed={t['speed']:.2f}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--html", default=str(Path(__file__).resolve().parents[1] / "docs" / "reference" / "index.html"))
    ap.add_argument("--out", default=str(Path(__file__).resolve().parents[1] / "PelicanBikePkg" / "Application" / "PelicanBike"))
    args = ap.parse_args()
    html = Path(args.html).read_text(encoding="utf-8")
    svg_txt = html[html.index("<svg"):html.index("</svg>") + 6]
    root = ET.fromstring(svg_txt)
    comp = Compiler(root)
    comp.build()
    comp.write(args.out)


if __name__ == "__main__":
    main()
