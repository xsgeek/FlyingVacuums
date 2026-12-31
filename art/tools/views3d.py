"""Angled views of the vacuums, built from the flat part art.

    python art/tools/views3d.py

Matthew chose the isometric view (2026-12-15); the three-quarter camera stays here for reference.

Each part's side drawing becomes a slab with a thickness: the drawing goes on the near face, and the edge band between
the near and far outlines is shaded by how it faces the light. Tubes are drawn as round strokes along their centre
line, the wheels as discs, and the wings as flat sheets turned out from the body. Two cameras look at the same
layout:

- isometric: parallel projection with fixed 30-degree axes;
- three-quarter: mild perspective from the front left, close to a photo.

Writes art/sheets/isometric.svg. Standard library only.
"""

import math
import random
import re

from compose import ART, CATALOGUE, SHEETS, TITLE, Part, Sheet, text

# ---------------------------------------------------------------------------------------------------------------
# Vectors and cameras. Model space: x forward (the nozzle), y up, z toward the viewer's side of the vacuum, in art
# units. The art's own y runs down with the floor at 600, so a point (x, y) on a drawing is (x, 600 - y) here.


def add(a, b): return (a[0] + b[0], a[1] + b[1], a[2] + b[2])
def sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def mul(a, k): return (a[0] * k, a[1] * k, a[2] * k)
def dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def norm(a):
    n = math.sqrt(dot(a, a))
    return (a[0] / n, a[1] / n, a[2] / n)


class Camera:
    """Looks at `target` from direction (yaw, pitch). distance=None is a parallel (orthographic) projection."""

    def __init__(self, yaw, pitch, distance=None):
        t, p = math.radians(yaw), math.radians(pitch)
        self.back = (math.cos(p) * math.sin(t), math.sin(p), math.cos(p) * math.cos(t))
        self.right = norm((self.back[2], 0.0, -self.back[0]))
        self.up = cross(self.back, self.right)
        self.distance = distance

    def project(self, w):
        """World point to screen (x right, y down), and its depth (larger is nearer the camera)."""
        if self.distance is None:
            return (dot(w, self.right), -dot(w, self.up)), dot(w, self.back)
        v = sub(w, mul(self.back, self.distance))
        forward = -dot(v, self.back)
        f = self.distance / forward
        return (dot(v, self.right) * f, -dot(v, self.up) * f), -forward

    def to_camera(self, w):
        return self.back if self.distance is None else norm(sub(mul(self.back, self.distance), w))


ISOMETRIC = Camera(45, math.degrees(math.atan(1 / math.sqrt(2))))  # the classic 35.26-degree pitch
THREE_QUARTER = Camera(40, 17, distance=1500)
LIGHT = norm((0.25, 1.0, 0.55))


class Pose:
    """Places the vacuum: tilt back about the hood pivot, then a camera, then onto the sheet at (ox, oy) scale k."""

    PIVOT = (150, 40, 0)  # the hood pivot (art 150, 560)

    def __init__(self, camera, ox, oy, k, tilt=0.0):
        self.camera, self.ox, self.oy, self.k = camera, ox, oy, k
        self.tilt = math.radians(tilt)
        self.centre, _ = camera.project((0, 0, 0))

    def world(self, m):
        x, y, z = sub(m, self.PIVOT)
        c, s = math.cos(self.tilt), math.sin(self.tilt)
        return (x * c - y * s, x * s + y * c, z)  # positive tilt leans the handle back (+y toward -x)

    def direction(self, d):
        c, s = math.cos(self.tilt), math.sin(self.tilt)
        return (d[0] * c - d[1] * s, d[0] * s + d[1] * c, d[2])

    def screen_world(self, w):
        (sx, sy), depth = self.camera.project(w)
        return (self.ox + self.k * sx, self.oy + self.k * sy), depth

    def screen(self, m):
        return self.screen_world(self.world(m))[0]

    def scale_at(self, m):
        """Sheet pixels per model unit near point m (for stroke widths under perspective)."""
        a, b = self.screen(m), self.screen(add(m, (0, 0, 1)))
        c = self.screen(add(m, (1, 0, 0)))
        return max(math.dist(a, c), math.dist(a, b) * 0.5, 0.01) if self.camera.distance else self.k * 0.8165

    def plane_matrix(self, origin, eu, ev, at=(0.0, 0.0)):
        """SVG matrix mapping 2D (u, v) to the screen through the model plane origin + u*eu + v*ev.

        Exact for the parallel camera; for perspective it is the tangent at (u, v) = at, which is close enough for
        parts this size.
        """
        def s(u, v):
            return self.screen(add(origin, add(mul(eu, u), mul(ev, v))))
        u0, v0 = at
        p0, pu, pv = s(u0, v0), s(u0 + 1, v0), s(u0, v0 + 1)
        a, b = pu[0] - p0[0], pu[1] - p0[1]
        c, d = pv[0] - p0[0], pv[1] - p0[1]
        e, f = p0[0] - a * u0 - c * v0, p0[1] - b * u0 - d * v0
        return f"matrix({a:.5f},{b:.5f},{c:.5f},{d:.5f},{e:.2f},{f:.2f})"

    def plane_matrix_world(self, origin, eu, ev, at=(0.0, 0.0)):
        """As plane_matrix, but the plane is given in world space (after the tilt), for things that stay level."""
        def s(u, v):
            return self.screen_world(add(origin, add(mul(eu, u), mul(ev, v))))[0]
        u0, v0 = at
        p0, pu, pv = s(u0, v0), s(u0 + 1, v0), s(u0, v0 + 1)
        a, b = pu[0] - p0[0], pu[1] - p0[1]
        c, d = pv[0] - p0[0], pv[1] - p0[1]
        e, f = p0[0] - a * u0 - c * v0, p0[1] - b * u0 - d * v0
        return f"matrix({a:.5f},{b:.5f},{c:.5f},{d:.5f},{e:.2f},{f:.2f})"

    def art_face(self, z, at):
        """Matrix that draws flat art (art coordinates, y down) on the model plane at depth z."""
        return self.plane_matrix((0, 600, z), (1, 0, 0), (0, -1, 0), at)


# ---------------------------------------------------------------------------------------------------------------
# Outlines: flatten an SVG path (absolute M, L, C, Q, Z) into points.

def flatten(d, steps=10):
    tokens = re.findall(r"[MLCQZ]|-?\d+(?:\.\d+)?", d)
    pts, i, cur, cmd = [], 0, (0.0, 0.0), None
    while i < len(tokens):
        if tokens[i] in "MLCQZ":
            cmd = tokens[i]
            i += 1
            if cmd == "Z":
                continue
        n = {"M": 2, "L": 2, "C": 6, "Q": 4}[cmd]
        v = [float(t) for t in tokens[i:i + n]]
        i += n
        if cmd in "ML":
            cur = (v[0], v[1])
            pts.append(cur)
        elif cmd == "C":
            p0, p1, p2, p3 = cur, (v[0], v[1]), (v[2], v[3]), (v[4], v[5])
            for k in range(1, steps + 1):
                t = k / steps
                mt = 1 - t
                pts.append(tuple(mt ** 3 * p0[j] + 3 * mt * mt * t * p1[j] + 3 * mt * t * t * p2[j] + t ** 3 * p3[j] for j in range(2)))
            cur = p3
        elif cmd == "Q":
            p0, p1, p2 = cur, (v[0], v[1]), (v[2], v[3])
            for k in range(1, steps + 1):
                t = k / steps
                mt = 1 - t
                pts.append(tuple(mt * mt * p0[j] + 2 * mt * t * p1[j] + t * t * p2[j] for j in range(2)))
            cur = p2
    return pts


def circle(cx, cy, r, n=28):
    return [(cx + r * math.cos(2 * math.pi * k / n), cy + r * math.sin(2 * math.pi * k / n)) for k in range(n)]


def group(part_id, group_id=None):
    p = Part(part_id)
    if group_id is None:
        return p.body
    return re.search(rf'<g id="{group_id}"[^>]*>(.*?)</g>', p.body, flags=re.S).group(1)


def first_path(svg):
    return re.search(r'<path[^>]* d="([^"]+)"', svg).group(1)


def shade(hex_colour, f):
    r, g, b = (int(hex_colour[i:i + 2], 16) for i in (1, 3, 5))
    return "#{:02x}{:02x}{:02x}".format(*(max(0, min(255, int(c * f))) for c in (r, g, b)))


# ---------------------------------------------------------------------------------------------------------------
# Drawing primitives in a pose.

def slab(pose, outline, z_near, z_far, colour, art=""):
    """An extruded outline: the shaded edge band, then the flat art on the near face."""
    area = sum(outline[i][0] * outline[(i + 1) % len(outline)][1] - outline[(i + 1) % len(outline)][0] * outline[i][1]
               for i in range(len(outline)))
    sign = 1 if area > 0 else -1  # art coordinates (y down): positive area is clockwise on screen
    quads = []
    for i in range(len(outline)):
        (x0, y0), (x1, y1) = outline[i], outline[(i + 1) % len(outline)]
        if (x0, y0) == (x1, y1):
            continue
        # Outward normal in model space (y up).
        ex, ey = x1 - x0, -(y1 - y0)
        n = norm((ey * sign, -ex * sign, 0.0)) if (ex or ey) else (0, 0, 1)
        n = pose.direction(n)
        mid = pose.world(((x0 + x1) / 2, 600 - (y0 + y1) / 2, (z_near + z_far) / 2))
        if dot(n, pose.camera.to_camera(mid)) <= 0:
            continue
        corners = [(x0, y0, z_near), (x1, y1, z_near), (x1, y1, z_far), (x0, y0, z_far)]
        pts = [pose.screen((x, 600 - y, z)) for x, y, z in corners]
        depth = pose.screen_world(mid)[1]
        f = 0.42 + 0.58 * max(0.0, dot(n, LIGHT))
        c = shade(colour, f)
        d = "M" + " L".join(f"{p[0]:.1f},{p[1]:.1f}" for p in pts) + " Z"
        quads.append((depth, f"<path d='{d}' fill='{c}' stroke='{c}' stroke-width='0.8'/>"))
    quads.sort(key=lambda q: q[0])
    xs, ys = [p[0] for p in outline], [p[1] for p in outline]
    at = ((min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2)
    face = f"<g transform='{pose.art_face(z_near, at)}'>{art}</g>" if art else ""
    return "".join(q[1] for q in quads) + face


def pillow(pose, outline, depth, cx, colour, art="", pattern=None, front_width=0.86, rings=7):
    """A soft, rounded extrusion, like a stuffed cloth bag: rings of the outline, narrowed in x about cx toward the
    front and back, joined by shaded bands. The art goes on the front ring, narrowed to match.

    depth is the half-thickness at the fullest ring (z = 0). pattern, if given, fills the bands under the shading.
    """
    ring = []
    for i in range(rings):
        t = -math.pi / 2 + math.pi * i / (rings - 1)  # back (-90 degrees) to front (+90 degrees)
        sx = front_width + (1 - front_width) * math.cos(t)
        ring.append((sx, depth * math.sin(t)))
    pts = [[((x - cx) * sx + cx, 600 - y, z) for x, y in outline] for sx, z in ring]
    centre = (cx, 600 - sum(y for _, y in outline) / len(outline), 0.0)
    quads, cloth = [], []
    n_out = len(outline)
    for r in range(rings - 1):
        a, b = pts[r], pts[r + 1]
        for i in range(n_out):
            j = (i + 1) % n_out
            c4 = [a[i], a[j], b[j], b[i]]
            n = cross(sub(c4[1], c4[0]), sub(c4[3], c4[0]))
            if dot(n, n) < 1e-9:
                continue
            mid = mul(add(add(c4[0], c4[1]), add(c4[2], c4[3])), 0.25)
            n = norm(n)
            if dot(n, sub(mid, centre)) < 0:
                n = mul(n, -1)
            n = pose.direction(n)
            w = pose.world(mid)
            if dot(n, pose.camera.to_camera(w)) <= 0:
                continue
            scr = [pose.screen(c) for c in c4]
            d = "M" + " L".join(f"{q[0]:.1f},{q[1]:.1f}" for q in scr) + " Z"
            f = 0.42 + 0.58 * max(0.0, dot(n, LIGHT))
            if pattern:  # the cloth is one patterned sheet clipped to the visible bands; only the shading is per band
                cloth.append(d)
                body = f"<path d='{d}' fill='#000' opacity='{(1 - f) * 0.85:.2f}'/>"
            else:
                c = shade(colour, f)
                body = f"<path d='{d}' fill='{c}' stroke='{c}' stroke-width='0.8'/>"
            quads.append((pose.screen_world(w)[1], body))
    quads.sort(key=lambda q: q[0])
    sheet = ""
    if cloth:
        global CLIP_ID
        CLIP_ID += 1
        pts = [tuple(map(float, xy.split(","))) for d in cloth for xy in re.findall(r"-?[\d.]+,-?[\d.]+", d)]
        x0, y0 = min(p[0] for p in pts), min(p[1] for p in pts)
        x1, y1 = max(p[0] for p in pts), max(p[1] for p in pts)
        sheet = (f"<defs><clipPath id='cloth{CLIP_ID}'>" + "".join(f"<path d='{d}'/>" for d in cloth) + "</clipPath></defs>"
                 f"<rect x='{x0:.1f}' y='{y0:.1f}' width='{x1 - x0:.1f}' height='{y1 - y0:.1f}' fill='{pattern}' "
                 f"clip-path='url(#cloth{CLIP_ID})'/>")
    sx, z = ring[-1]
    xs, ys = [p[0] for p in outline], [p[1] for p in outline]
    at = ((min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2)
    face = (f"<g transform='{pose.art_face(z, at)} translate({cx},0) scale({sx:.3f},1) translate({-cx},0)'>{art}</g>"
            if art else "")
    return sheet + "".join(q[1] for q in quads) + face


CLIP_ID = 0


# ---------------------------------------------------------------------------------------------------------------
# Solid meshes: lists of faces, each a polygon in model space with a finish. Used for the cast-chrome head.

def chrome_colour(n):
    """Polished metal: bright where a face looks up at the sky or catches the key light, dark where it looks down."""
    up = max(0.0, n[1])
    key = max(0.0, dot(n, LIGHT)) ** 8
    side = max(0.0, n[0])  # faces looking forward reflect the dark floor ahead
    b = max(0.0, min(1.0, 0.16 + 0.55 * up ** 1.4 + 0.12 * (1 - abs(n[1])) - 0.1 * side + 0.55 * key))
    lo, hi = (34, 40, 48), (238, 243, 248)
    return "#{:02x}{:02x}{:02x}".format(*(int(lo[i] + (hi[i] - lo[i]) * b) for i in range(3)))


def finish_colour(finish, n):
    if finish == "chrome":
        return chrome_colour(n)
    return shade(finish, 0.45 + 0.6 * max(0.0, dot(n, LIGHT)))


def loft(slices, finish):
    """Faces joining same-length rings (lists of model points), plus end caps. Rings run back to front."""
    faces = []
    cents = [mul(tuple(map(sum, zip(*r))), 1 / len(r)) for r in slices]
    for i in range(len(slices) - 1):
        a, b = slices[i], slices[i + 1]
        inside = mul(add(cents[i], cents[i + 1]), 0.5)
        for j in range(len(a)):
            k = (j + 1) % len(a)
            faces.append(([a[j], a[k], b[k], b[j]], inside, finish))
    faces.append((list(slices[0]), cents[1], finish))
    faces.append((list(slices[-1]), cents[-2], finish))
    return faces


def draw_faces(pose, faces):
    out = []
    for poly, inside, finish in faces:
        # Newell's normal, turned to point away from the inside point.
        n = [0.0, 0.0, 0.0]
        for i in range(len(poly)):
            a, b = poly[i], poly[(i + 1) % len(poly)]
            n[0] += (a[1] - b[1]) * (a[2] + b[2])
            n[1] += (a[2] - b[2]) * (a[0] + b[0])
            n[2] += (a[0] - b[0]) * (a[1] + b[1])
        if dot(n, n) < 1e-9:
            continue
        n = norm(tuple(n))
        c = mul(tuple(map(sum, zip(*poly))), 1 / len(poly))
        if dot(n, sub(c, inside)) < 0:
            n = mul(n, -1)
        n = pose.direction(n)
        w = pose.world(c)
        if dot(n, pose.camera.to_camera(w)) <= 0:
            continue
        col = finish_colour(finish, n)
        scr = [pose.screen(q) for q in poly]
        d = "M" + " L".join(f"{q[0]:.1f},{q[1]:.1f}" for q in scr) + " Z"
        out.append((pose.screen_world(w)[1], f"<path d='{d}' fill='{col}' stroke='{col}' stroke-width='0.7' stroke-linejoin='round'/>"))
    out.sort(key=lambda q: q[0])
    return "".join(q[1] for q in out)


def nozzle_ring(x, w, t, h, he, lift):
    """Cross-section of the head at x: a wide, low skirt rising in a concave flare to a narrow raised crown."""
    zs = [(-w, 0), (-w, he), (-(t + 0.55 * (w - t)), he + 0.12 * (h - he)), (-(t + 0.25 * (w - t)), he + 0.36 * (h - he)),
          (-(t + 0.07 * (w - t)), he + 0.75 * (h - he)), (-t, h)]
    for _ in range(2):  # Chaikin smoothing, keeping the skirt corner and the crown end fixed
        sm = [zs[0], zs[1]]
        for (z0, y0), (z1, y1) in zip(zs[1:-1], zs[2:]):
            sm += [(0.75 * z0 + 0.25 * z1, 0.75 * y0 + 0.25 * y1), (0.25 * z0 + 0.75 * z1, 0.25 * y0 + 0.75 * y1)]
        zs = sm + [zs[-1]]
    half = zs + [(-z, y) for z, y in reversed(zs)]
    return [(x, y + lift, z) for z, y in half]


def oval_ring(x, rz, ry, cy, n=32):
    return [(x, max(1.0, cy + ry * math.sin(2 * math.pi * k / n)), rz * math.cos(2 * math.pi * k / n)) for k in range(n)]


def head_1950s(pose):
    """The cast-chrome head shared by many 1950s uprights: a rounded motor housing behind, and in front a wide
    nozzle whose skirt flares up to a narrow crown, with a raised badge plate, all on a red rubber bumper."""
    # Red rubber bumper round the foot of the nozzle.
    foot = [(196, -118), (296, -118), (308, -110), (310, 0), (308, 110), (296, 118), (196, 118)]
    bottom = [(x, 0.0, z) for x, z in foot]
    top = [(x, 7.0, z) for x, z in foot]
    bump = []
    for i in range(len(foot)):
        j = (i + 1) % len(foot)
        bump.append(([bottom[i], bottom[j], top[j], top[i]], (250, 3.5, 0), "#a3202a"))
    bump.append((top, (250, 0, 0), "#a3202a"))
    housing = loft([oval_ring(32, 12, 14, 40), oval_ring(38, 30, 28, 42), oval_ring(48, 42, 37, 44),
                    oval_ring(62, 49, 41, 46), oval_ring(80, 52, 44, 46), oval_ring(150, 52, 44, 46),
                    oval_ring(176, 50, 42, 45), oval_ring(192, 44, 38, 43), oval_ring(202, 30, 30, 40)], "chrome")
    nozzle = loft([nozzle_ring(186, 46, 34, 64, 20, 6), nozzle_ring(200, 72, 36, 70, 14, 6),
                   nozzle_ring(214, 112, 36, 68, 10, 6), nozzle_ring(250, 114, 34, 58, 10, 6),
                   nozzle_ring(298, 114, 32, 46, 10, 6), nozzle_ring(306, 108, 30, 40, 8, 6)], "chrome")
    rect = lambda x: [(x, 10, -24), (x, 44, -24), (x, 44, 24), (x, 10, 24)]
    plate = loft([rect(296), rect(311)], "chrome")
    medal = pose.plane_matrix((311.5, 27, 0), (0, 0, -1), (0, -1, 0))
    return (draw_faces(pose, bump) + draw_faces(pose, housing) + draw_faces(pose, nozzle) + draw_faces(pose, plate)
            + f"<g transform='{medal}'><circle r='13' fill='#e8ecef' stroke='#3b4248' stroke-width='1.5'/>"
              f"<circle r='10' fill='url(#h40-medal)'/><circle cx='-3' cy='-3' r='2.5' fill='#ffd0c8' opacity='0.8'/></g>")


def pipe(points, r, finish, samples=14, n=16):
    """A round pipe along a Catmull-Rom curve through model points, as a loft of rings."""
    pts = [points[0]] + list(points) + [points[-1]]
    curve = []
    for i in range(1, len(pts) - 2):
        p0, p1, p2, p3 = pts[i - 1], pts[i], pts[i + 1], pts[i + 2]
        for k in range(samples):
            t = k / samples
            curve.append(tuple(0.5 * (2 * p1[j] + (-p0[j] + p2[j]) * t + (2 * p0[j] - 5 * p1[j] + 4 * p2[j] - p3[j]) * t * t
                                     + (-p0[j] + 3 * p1[j] - 3 * p2[j] + p3[j]) * t ** 3) for j in range(3)))
    curve.append(points[-1])
    rings = []
    for i, c in enumerate(curve):
        a, b = curve[max(0, i - 1)], curve[min(len(curve) - 1, i + 1)]
        t = norm(sub(b, a))
        ref = (0.0, 0.0, 1.0) if abs(t[2]) < 0.9 else (1.0, 0.0, 0.0)
        u = norm(cross(t, ref))
        v = cross(u, t)
        rings.append([add(c, add(mul(u, r * math.cos(2 * math.pi * k / n)), mul(v, r * math.sin(2 * math.pi * k / n))))
                      for k in range(n)])
    return loft(rings, finish)


def red_wheel(pose, z):
    m = pose.plane_matrix((206, 13, z), (1, 0, 0), (0, -1, 0))
    return (f"<g transform='{m}'><circle r='13' fill='#9b1c25' stroke='#4a0c10' stroke-width='2'/>"
            f"<circle r='5' fill='#d7dde2' stroke='#4b535a'/></g>")


def tube3d(pose, points, width, base, edge, light):
    """A round tube through model points (a smooth curve through them on screen)."""
    scr = [pose.screen(p) for p in points]
    k = pose.scale_at(points[0])
    d = f"M{scr[0][0]:.1f},{scr[0][1]:.1f}" + "".join(
        f" Q{scr[i][0]:.1f},{scr[i][1]:.1f} {(scr[i][0] + scr[i + 1][0]) / 2:.1f},{(scr[i][1] + scr[i + 1][1]) / 2:.1f}"
        for i in range(1, len(scr) - 1)) + f" L{scr[-1][0]:.1f},{scr[-1][1]:.1f}"
    hl = d  # highlight follows the same line, offset up and left
    return (f"<path d='{d}' fill='none' stroke='{edge}' stroke-width='{(width + 3) * k:.1f}' stroke-linecap='round'/>"
            f"<path d='{d}' fill='none' stroke='{base}' stroke-width='{width * k:.1f}' stroke-linecap='round'/>"
            f"<g transform='translate({-width * k * 0.2:.1f},{-width * k * 0.18:.1f})'><path d='{hl}' fill='none' stroke='{light}' "
            f"stroke-width='{width * k * 0.25:.1f}' stroke-linecap='round' opacity='0.85'/></g>")


def tube(pose, d, z, width, base, edge, light):
    """A round tube along a path at depth z: outline, body and a highlight toward the light."""
    pts = flatten(d, 12)
    scr = [pose.screen((x, 600 - y, z)) for x, y in pts]
    k = pose.scale_at((pts[0][0], 600 - pts[0][1], z))
    path = "M" + " L".join(f"{p[0]:.1f},{p[1]:.1f}" for p in scr)
    hl = "M" + " L".join(f"{p[0] - width * k * 0.22:.1f},{p[1] - width * k * 0.05:.1f}" for p in scr)
    return (f"<path d='{path}' fill='none' stroke='{edge}' stroke-width='{(width + 3) * k:.1f}' stroke-linecap='round' stroke-linejoin='round'/>"
            f"<path d='{path}' fill='none' stroke='{base}' stroke-width='{width * k:.1f}' stroke-linecap='round' stroke-linejoin='round'/>"
            f"<path d='{hl}' fill='none' stroke='{light}' stroke-width='{width * k * 0.28:.1f}' stroke-linecap='round' opacity='0.85'/>")


def handle_1950s(pose):
    return "".join([
        tube(pose, "M120,505 L120,400", 0, 20, "#a7afb6", "#3b4248", "#e3e8ec"),
        tube(pose, "M120,400 L120,112", 0, 12, "#c3cad0", "#3b4248", "#ffffff"),
        tube(pose, "M120,122 L120,98", 0, 19, "#9aa3ab", "#3b4248", "#dfe4e8"),
        tube(pose, "M120,104 C120,80 121,61 128,47 C134,35 145,26 158,22", 0, 16, "#7b3a1b", "#3a1a0b", "#c4773f"),
        tube(pose, "M124,134 L137,134 L143,141 L143,148", 0, 3.5, "#c9d0d6", "#4b535a", "#ffffff"),
        tube(pose, "M124,370 L137,370 L143,377 L143,384", 0, 3.5, "#c9d0d6", "#4b535a", "#ffffff"),
    ])


def wheel(pose, z_near, z_far):
    return slab(pose, circle(64, 582, 18), z_near, z_far, "#1b1c1e", group("wheel"))


def headlamp(pose, at=(266, 34)):
    """A round lamp on the front face of the nozzle, facing forward (+x)."""
    m = pose.plane_matrix((at[0], at[1], 0), (0, 0, -1), (0, -1, 0))
    return (f"<g transform='{m}'><circle r='12' fill='#d9dfe3' stroke='#3b4248' stroke-width='2'/>"
            f"<circle r='8' fill='url(#h50-lens)'/><path d='M-4,-5 C-2,-7 1,-8 4,-7' stroke='#fff' stroke-width='2' fill='none'/></g>")


def beam(pose, scale, at=(268, 34)):
    """The headlamp beam: level, pointing the way it flies (world +x), whatever the body's tilt."""
    m = pose.plane_matrix_world(pose.world((at[0], at[1], 0)), mul((1, 0, 0), scale), mul((0, 0, 1), scale))
    return f"<g style='mix-blend-mode:screen' transform='{m}'>{group('headlight-glow')}</g>"


def wing(pose, root, side, lift, scale, far):
    """A wing as a flat sheet: root along the line of flight, spread out from the body (side = +1 near, -1 far) and
    raised by lift. Wings stay level with the flight path rather than tilting with the body."""
    a = math.radians(lift)
    out = (0.0, math.sin(a), side * math.cos(a))
    m = pose.plane_matrix_world(pose.world(root), (scale, 0, 0), mul(out, -scale), at=(0, -90))
    f = " filter='url(#vc-far)'" if far else ""
    return f"<g transform='{m}'{f}>{group('wing-metal')}</g>"


JET_X, JET_Y, JET_Z = (150, 226), 570, 128  # parts.json "jets": art x span, art y, and +/- z


def jet_pod(pose, side):
    """A chrome jet pod on one back corner of the nozzle head, its nozzle facing backward (-x)."""
    z = side * JET_Z
    x0, x1 = JET_X
    return "".join([
        tube(pose, f"M{x1},{JET_Y} L{x0 + 12},{JET_Y}", z, 24, "#b9c1c8", "#3b4248", "#f2f5f7"),
        tube(pose, f"M{x0 + 12},{JET_Y} L{x0},{JET_Y}", z, 28, "#5d656c", "#23282c", "#9aa3ab"),
        tube(pose, f"M{x1 - 16},{JET_Y} L{x1 - 26},{JET_Y}", z, 26, "#8f2a24", "#3d0a10", "#d5675c"),
        # A short strut tying the pod to the nozzle's side.
        tube(pose, f"M{x1 - 40},{JET_Y + 6} L{x1 - 40},{JET_Y + 6}", z - side * 12, 10, "#7d868e", "#2c3237", "#c9d0d6"),
    ])


def jet_flame(pose, side, length):
    """The flame from one pod: level, firing straight back (world -x), stretched by `length` to flicker."""
    z = side * JET_Z
    m = pose.plane_matrix_world(pose.world((JET_X[0], 600 - JET_Y, z)), (-length, 0, 0), (0, 0, 1))
    return f"<g style='mix-blend-mode:screen' transform='{m}'>{group('jet-flame')}</g>"


def jet_smoke(pose, side, phase):
    """Puffs drifting back from one jet; `phase` (0..1) slides them along the trail."""
    z = side * JET_Z
    start = pose.world((JET_X[0], 600 - JET_Y, z))
    k = pose.scale_at((JET_X[0], 600 - JET_Y, z))
    out = []
    for i in range(4):
        f = (i + phase) / 4
        p, _ = pose.screen_world(add(start, (-150 - f * 260, 10 + f * 30, 0)))
        out.append(f"<g transform='translate({p[0]:.1f},{p[1]:.1f}) scale({(0.35 + f * 0.6) * k:.3f})' opacity='{0.8 - f * 0.65:.2f}'>"
                   f"{group('exhaust-puff')}</g>")
    return "".join(out)


def cord(pose, start, sway):
    """The cord trailing behind in world space (-x), ending in a plug."""
    w0 = pose.world(start)
    pts = [w0, add(w0, (-70, 18 + sway, 30)), add(w0, (-150, -10 + sway, 55)), add(w0, (-230, 24 - sway, 70))]
    s = [pose.screen_world(p)[0] for p in pts]
    k = pose.scale_at(start)
    d = (f"M{s[0][0]:.1f},{s[0][1]:.1f} C{s[1][0]:.1f},{s[1][1]:.1f} {s[1][0] - 20 * k:.1f},{s[2][1]:.1f} {s[2][0]:.1f},{s[2][1]:.1f} "
         f"S{s[3][0] + 25 * k:.1f},{s[3][1]:.1f} {s[3][0]:.1f},{s[3][1]:.1f}")
    return (f"<path d='{d}' fill='none' stroke='#5c4120' stroke-width='{7 * k:.1f}' stroke-linecap='round'/>"
            f"<path d='{d}' fill='none' stroke='#7b5a2b' stroke-width='{5 * k:.1f}' stroke-linecap='round'/>"
            f"<path d='{d}' fill='none' stroke='#c8a25a' stroke-width='{1.6 * k:.1f}' stroke-dasharray='{3 * k:.1f} {5 * k:.1f}'/>"
            f"<g transform='translate({s[3][0]:.1f},{s[3][1]:.1f}) scale({k:.3f})'>"
            f"<rect x='-22' y='-8' width='20' height='16' rx='4' fill='#2b2b2b' stroke='#111'/>"
            f"<path d='M-22,-4 L-31,-4 M-22,4 L-31,4' stroke='#d8c27a' stroke-width='2.5' stroke-linecap='round'/></g>")


def cord_wave(pose, start, phase, length=190, segments=28):
    """A short black cord streaming back in the wind (world -x), a wave running down it, ending in a plug.

    phase (0..1) moves the wave along; the swing grows toward the plug, as a cord flapping from one end does.
    """
    w0 = pose.world(start)
    pts = []
    for i in range(segments + 1):
        t = i / segments
        swing = t ** 1.3
        y = 20 * swing * math.sin(2 * math.pi * (1.4 * t - phase)) - 26 * t * t
        z = 14 * swing * math.sin(2 * math.pi * (1.4 * t - phase) + 1.3) + 22 * t
        pts.append(pose.screen_world(add(w0, (-length * t, y, z)))[0])
    k = pose.scale_at(start)
    d = "M" + " L".join(f"{p[0]:.1f},{p[1]:.1f}" for p in pts)
    (ax, ay), (bx, by) = pts[-2], pts[-1]
    ang = math.degrees(math.atan2(by - ay, bx - ax))
    return (f"<path d='{d}' fill='none' stroke='#050505' stroke-width='{6 * k:.1f}' stroke-linecap='round' stroke-linejoin='round'/>"
            f"<path d='{d}' fill='none' stroke='#2a2a2a' stroke-width='{4 * k:.1f}' stroke-linecap='round' stroke-linejoin='round'/>"
            f"<path d='{d}' fill='none' stroke='#6d6d6d' stroke-width='{1.2 * k:.1f}' stroke-linecap='round' opacity='0.8'/>"
            f"<g transform='translate({bx:.1f},{by:.1f}) rotate({ang:.1f}) scale({k:.3f})'>"
            f"<rect x='0' y='-8' width='20' height='16' rx='4' fill='#1d1d1d' stroke='#000'/>"
            f"<path d='M20,-4 L30,-4 M20,4 L30,4' stroke='#d8c27a' stroke-width='2.5' stroke-linecap='round'/></g>")


def handle_1940s(pose, coiled):
    """Chrome lower tube, black upper tube, bent back at the top to a black rubber grip; the chrome bag bar and the
    chain from the handle to the back of the bar. When parked, the black cord hangs in loops on the handle."""
    out = [
        tube(pose, "M120,512 L120,300", 0, 12, "#c3cad0", "#2f363c", "#ffffff"),
        tube(pose, "M120,300 L120,110", 0, 12, "#1c1c1c", "#000000", "#6a6a6a"),
        tube(pose, "M120,112 L120,96", 0, 15, "#d9dfe3", "#2f363c", "#ffffff"),
        tube(pose, "M120,98 C120,70 116,50 104,34", 0, 12, "#c3cad0", "#2f363c", "#ffffff"),
        tube(pose, "M104,34 L86,10", 0, 18, "#1a1a1a", "#000000", "#5a5a5a"),
        tube(pose, "M124,150 L134,150 L138,158", 0, 3.5, "#c9d0d6", "#4b535a", "#ffffff"),
    ]
    # The chain: sags from the handle to the back of the bag bar.
    a, b = pose.screen((114, 450, 0)), pose.screen((14, 360, 0))
    c = pose.screen((60, 380, 0))
    k = pose.scale_at((60, 380, 0))
    out.append(f"<path d='M{a[0]:.1f},{a[1]:.1f} Q{c[0]:.1f},{c[1]:.1f} {b[0]:.1f},{b[1]:.1f}' fill='none' stroke='#5b6066' "
               f"stroke-width='{3.4 * k:.1f}' stroke-dasharray='{3 * k:.1f} {1.6 * k:.1f}' stroke-linecap='round'/>"
               f"<path d='M{a[0]:.1f},{a[1]:.1f} Q{c[0]:.1f},{c[1]:.1f} {b[0]:.1f},{b[1]:.1f}' fill='none' stroke='#dfe3e6' "
               f"stroke-width='{1.6 * k:.1f}' stroke-dasharray='{3 * k:.1f} {1.6 * k:.1f}' stroke-linecap='round'/>")
    if coiled:
        for dx, z in ((0, 10), (5, 13), (10, 16)):
            out.append(tube(pose, f"M124,150 C{146 + dx},152 {150 + dx},420 {132 + dx},432 C{114 + dx},444 {108 + dx},170 124,150",
                            z, 4.5, "#1d1d1d", "#000000", "#5e5e5e"))
    return "".join(out)


def bag_bar(pose):
    return tube(pose, "M6,240 L130,240", 0, 9, "#c3cad0", "#2f363c", "#ffffff")


def nozzle_bumper(pose, x, y, half):
    """A black rubber strip along the nozzle's front edge, running across (z)."""
    a, b = pose.screen((x, y, -half)), pose.screen((x, y, half))
    k = pose.scale_at((x, y, 0))
    return f"<path d='M{a[0]:.1f},{a[1]:.1f} L{b[0]:.1f},{b[1]:.1f}' stroke='#111' stroke-width='{6 * k:.1f}' stroke-linecap='round'/>"


# The rig: where the moving parts attach (model units), shared by the sheet, the atlas export and the preview.
LAMP = (300, 58)                         # headlamp centre on the front of the crown
BEAM = {"at": (302, 58, 0), "scale": 1.2}
CORD = {"start": (34, 22, 20), "length": 230}  # leaves the back of the motor housing
WING_ROOT = (66, 300)                    # on the bag's side; z is the bag's half depth less 6
WINGS = {"near": {"side": 1, "lift": 18, "scale": 1.0}, "far": {"side": -1, "lift": 30, "scale": 0.95}, "beat_deg": 40}
TILT = {"standing": 0, "wings": 30, "jets": 38}


def bag_half_depth(puffed):
    return 74 if puffed else 64


def vacuum_1940s(pose, flying=False, wings=False, puffed=False, flap=0.0, jets=False, flame=1.0, wave=0.0,
                 moving=True):
    """The chrome-and-tartan machine, drawn back to front. wave is the cord's phase. moving=False leaves out the
    parts that animate (cord, wings, flames, beam), for the body sprite."""
    cloth_art = group("bag-1940s", "bag-1940s-cloth")
    bag_half = bag_half_depth(puffed)
    lamp = LAMP
    out = []
    if not flying:
        out.append(shadow(pose))
    if flying and moving:
        out.append(cord_wave(pose, CORD["start"], wave, length=CORD["length"]))
    if wings and moving:
        w = WINGS["far"]
        out.append(wing(pose, (*WING_ROOT, -bag_half + 6), -1, w["lift"] + flap, w["scale"], far=True))
    if jets:
        if moving:
            out.append(jet_flame(pose, -1, flame))
        out.append(jet_pod(pose, -1))
    out.append(red_wheel(pose, -122))
    out.append(bag_bar(pose))
    out.append(pillow(pose, flatten(first_path(cloth_art)),
                      bag_half, 68, "#7a1820", cloth_art, pattern="url(#b40-plaid)"))
    out.append(handle_1940s(pose, coiled=not flying))
    out.append(head_1950s(pose))
    # The fan elbow: a big chrome bend on the near side, from the foot of the bag down into the motor housing.
    out.append(draw_faces(pose, pipe([(76, 98, 12), (90, 96, 40), (110, 78, 56), (128, 50, 56)], 15, "chrome")))
    out.append(red_wheel(pose, 122))
    out.append(headlamp(pose, lamp))
    if flying and moving:
        out.append(beam(pose, BEAM["scale"], BEAM["at"][:2]))
    if jets:
        if moving:
            out.append(jet_flame(pose, 1, flame * 1.08))
        out.append(jet_pod(pose, 1))
    if wings and moving:
        w = WINGS["near"]
        out.append(wing(pose, (*WING_ROOT, bag_half - 6), 1, w["lift"] + flap, w["scale"], far=False))
    return "".join(out)


def shadow(pose):
    m = pose.plane_matrix((150, 0, 0), (1, 0, 0), (0, 0, 1))
    return f"<g transform='{m}'><ellipse rx='170' ry='120' fill='url(#vc-floor)'/></g>"


def vacuum_1950s(pose, flying=False, wings=False, puffed=False, flap=0.0, jets=False, flame=1.0):
    """Draws the 1950s machine back to front. The camera is always on the +x, +y, +z side.

    flap: wing-beat angle in degrees added to both wings' rest lift (+ up, - down). jets: twin pods with flames
    whose length is scaled by `flame`.
    """
    nozzle_art, housing_art = group("hood-1950s", "hood-1950s-nozzle"), group("hood-1950s", "hood-1950s-housing")
    cloth_art, board_art = group("bag-1950s", "bag-1950s-cloth"), group("bag-1950s", "bag-1950s-board")
    bag_half = 84 if puffed else 72  # the bag is nearly as deep as it is wide
    out = []
    if not flying:
        out.append(shadow(pose))
    if wings:
        out.append(wing(pose, (70, 280, -bag_half + 6), -1, 30 + flap, 1.1, far=True))
    if jets:
        out.append(jet_flame(pose, -1, flame))
        out.append(jet_pod(pose, -1))
    out.append(wheel(pose, -60, -72))
    out.append(pillow(pose, flatten(first_path(cloth_art.split("<!-- The cloth bag")[1])), bag_half, 72, "#7a1820",
                      cloth_art, pattern="url(#b50-plaid)"))
    out.append(slab(pose, flatten(first_path(board_art)), bag_half - 4, -(bag_half - 4), "#6a2c14", board_art))
    out.append(handle_1950s(pose))
    if not flying:
        out.append(f"<g transform='{pose.art_face(10, (145, 300))}'>{group('cord-coil-1950s')}</g>")
    out.append(slab(pose, flatten(first_path(housing_art)), 60, -60, "#9aa3ab", housing_art))
    out.append(wheel(pose, 72, 60))
    out.append(slab(pose, flatten(first_path(nozzle_art)), 92, -92, "#a3acb4", nozzle_art))
    if jets:
        out.append(jet_flame(pose, 1, flame * 1.08))
        out.append(jet_pod(pose, 1))
    out.append(headlamp(pose))
    if flying:
        out.append(beam(pose, 1.2))
    if wings:
        out.append(wing(pose, (70, 280, bag_half - 6), 1, 18 + flap, 1.2, far=False))
    return "".join(out)


def jet_trail(pose, phase=0.0):
    """Smoke from both jets, and speed streaks along the line of flight."""
    out = [jet_smoke(pose, -1, phase), jet_smoke(pose, 1, (phase + 0.5) % 1)]
    a0, _ = pose.screen_world((0, 0, 0))
    a1, _ = pose.screen_world((-100, 0, 0))
    ang = math.degrees(math.atan2(a1[1] - a0[1], a1[0] - a0[0])) + 180  # streaks point back along the flight line
    for dy, length, o in [(-120, 1.3, 0.5), (-30, 0.9, 0.4), (70, 1.4, 0.45), (150, 1.0, 0.3)]:
        p, _ = pose.screen_world((-140, dy, 0))
        out.append(f"<g transform='translate({p[0]:.1f},{p[1]:.1f}) rotate({ang:.1f}) scale({length})' opacity='{o}'>{group('speed-streak')}</g>")
    return "".join(out)


# ---------------------------------------------------------------------------------------------------------------

def isometric_sheet():
    s = Sheet(1800, 1240)
    for pid in ("hood-1950s", "hood-1940s", "bag-1940s", "wheel", "wing-metal", "exhaust-puff",
                "headlight-glow", "speed-streak", "jet-flame"):
        s.defs[pid] = Part(pid).defs
    s.extra_defs.append(
        "<linearGradient id='vc-sky' x1='0' y1='0' x2='0' y2='1'><stop offset='0' stop-color='#050816'/>"
        "<stop offset='0.6' stop-color='#141d42'/><stop offset='1' stop-color='#2a2a52'/></linearGradient>"
        "<radialGradient id='vc-floor'><stop offset='0' stop-color='#000' stop-opacity='0.5'/>"
        "<stop offset='1' stop-color='#000' stop-opacity='0'/></radialGradient>"
        "<filter id='vc-far'><feComponentTransfer><feFuncR type='linear' slope='0.55'/><feFuncG type='linear' slope='0.55'/>"
        "<feFuncB type='linear' slope='0.6'/></feComponentTransfer></filter>")
    s.add("<rect width='1800' height='1240' fill='url(#vc-sky)'/>")
    rng = random.Random(1950)
    s.add("".join(f"<circle cx='{rng.uniform(0, 1800):.0f}' cy='{rng.uniform(0, 1240):.0f}' r='{rng.choice([0.7, 1, 1.4])}' "
                  f"fill='#fff' opacity='{rng.uniform(0.25, 0.8):.2f}'/>" for _ in range(360)))
    s.add(text(48, 64, f"{TITLE}: isometric view", 32, weight="600"))
    s.add(text(48, 96, "The chrome-and-tartan machine in true isometric (parallel projection, fixed 30-degree axes), flying down to "
               "the lower right. The bag is a deep, rounded cloth body.", 16, "#9aa6c4"))

    rows = [
        ("Flight styles", "Every vacuum is the same drawing wherever it is on screen; depth comes from size and "
         "shading.", ISOMETRIC, 140),
    ]
    for title, note, cam, top in rows:
        s.add(f"<line x1='40' y1='{top - 14}' x2='1760' y2='{top - 14}' stroke='#2e3a64'/>")
        s.add(text(48, top + 22, title, 26, weight="600"))
        s.add(text(48, top + 48, note, 15, "#9aa6c4"))
        k = 0.62
        standing = Pose(cam, 330, top + 450, k)
        s.add(vacuum_1940s(standing))
        s.add(text(200, top + 600, "Standing", 18, weight="600"))
        flying = Pose(cam, 930, top + 400, k, tilt=30)
        s.add(vacuum_1940s(flying, flying=True, wings=True, wave=0.1))
        s.add(text(760, top + 600, "Metal bird wings, flying", 18, weight="600"))
        jet = Pose(cam, 1500, top + 400, k, tilt=38)
        s.add(jet_trail(jet))
        s.add(vacuum_1940s(jet, flying=True, puffed=True, jets=True, wave=0.6))
        s.add(text(1330, top + 600, "Jet glide, twin jets", 18, weight="600"))

    top = 790
    s.add(f"<line x1='40' y1='{top - 14}' x2='1760' y2='{top - 14}' stroke='#2e3a64'/>")
    s.add(text(48, top + 22, "Animation", 26, weight="600"))
    s.add(text(48, top + 48, "Frames left to right, looping. Wings beat about their root; the cord and plug wave in the wind; "
               "the two jet flames flicker by stretching and the smoke slides back. All of it is done on the GPU from the same parts.", 15, "#9aa6c4"))
    k = 0.36
    beats = [("up", 40), ("level", 0), ("down", -40), ("level", 0)]
    for i, (name, flap) in enumerate(beats):
        pose = Pose(ISOMETRIC, 170 + i * 205, top + 300, k, tilt=30)
        s.add(vacuum_1940s(pose, flying=True, wings=True, flap=flap, wave=i / 4))
        s.add(text(110 + i * 205, top + 400, f"Wing beat: {name}", 14, "#c9d2ea"))
    for i, (flame, phase) in enumerate([(1.0, 0.0), (0.78, 0.25), (1.15, 0.5), (0.86, 0.75)]):
        pose = Pose(ISOMETRIC, 1000 + i * 200, top + 290, k, tilt=38)
        s.add(jet_trail(pose, phase))
        s.add(vacuum_1940s(pose, flying=True, puffed=True, jets=True, flame=flame, wave=i / 4))
        s.add(text(950 + i * 200, top + 400, f"Jets, frame {i + 1}", 14, "#c9d2ea"))
    s.write("isometric.svg")


# ---------------------------------------------------------------------------------------------------------------
# Atlas export: the engine bakes these sprites once and animates the moving parts with one 2x3 matrix each.

ATLAS = ART / "atlas"
MOVING_PARTS = ("wing-metal", "jet-flame", "exhaust-puff", "headlight-glow", "speed-streak", "cord", "cord-plug",
                "star")
BODY_DEFS = ("hood-1950s", "hood-1940s", "bag-1940s", "wheel")


def body_pose(name):
    return Pose(ISOMETRIC, 0, 0, 1, tilt=TILT[name])


def body_svg(name):
    pose = body_pose(name)
    flying = name != "standing"
    puffed = name == "jets"
    art = vacuum_1940s(pose, flying=flying, puffed=puffed, jets=name == "jets", wings=name == "wings", moving=False)
    corners = [pose.screen((x, y, z)) for x in (-10, 320) for y in (-5, 610) for z in (-140, 140)]
    x0, y0 = min(c[0] for c in corners) - 12, min(c[1] for c in corners) - 12
    x1, y1 = max(c[0] for c in corners) + 12, max(c[1] for c in corners) + 12
    box = [round(x0), round(y0), round(x1 - x0), round(y1 - y0)]
    return art, box


def rig(name):
    """Anchor points (sprite pixels, origin at the hood pivot) for one pose's moving parts."""
    pose = body_pose(name)
    at = lambda m: [round(v, 2) for v in pose.screen(m)]
    anchors = {"beam": at(BEAM["at"]), "cord": at(CORD["start"])}
    half = bag_half_depth(name == "jets")
    if name == "wings":
        anchors["wing_near"] = at((*WING_ROOT, half - 6))
        anchors["wing_far"] = at((*WING_ROOT, -half + 6))
    if name == "jets":
        anchors["jet_near"] = at((JET_X[0], 600 - JET_Y, JET_Z))
        anchors["jet_far"] = at((JET_X[0], 600 - JET_Y, -JET_Z))
    return anchors


def projection():
    """Screen pixels per world unit along each world axis (x forward, y up, z toward the near side)."""
    o = ISOMETRIC.project((0, 0, 0))[0]
    out = {}
    for name, v in (("x", (1, 0, 0)), ("y", (0, 1, 0)), ("z", (0, 0, 1))):
        p = ISOMETRIC.project(v)[0]
        out[name] = [round(p[0] - o[0], 5), round(p[1] - o[1], 5)]
    return out


def defs_for(ids, extra=""):
    return "<defs>" + "".join(Part(i).defs for i in ids) + extra + "</defs>"


# Direct2D draws a subset of SVG: no <pattern>, filters or blend modes. Bodies are rewritten to that subset: each
# patterned fill becomes the pattern's tiles, clipped to the shape; a patterned stroke becomes a plain colour.

def patterns_in(defs):
    out = {}
    for m in re.finditer(r'<pattern id="([^"]+)"[^>]*?width="([\d.]+)" height="([\d.]+)"[^>]*>(.*?)</pattern>', defs, re.S):
        out[m.group(1)] = (float(m.group(2)), float(m.group(3)), re.sub(r"\s+", " ", m.group(4)).strip())
    for m in re.finditer(r'<pattern id="([^"]+)"[^>]*?width="([\d.]+)" height="([\d.]+)"[^>]*>', defs):
        pass
    return out


PLAIN_STROKE = {"b40-band": "#bdb8b2"}


def attrs_of(tag):
    return {m.group(1): m.group(3) for m in re.finditer(r'([\w:-]+)=([\'"])(.*?)\2', tag)}


def tiles(pattern, x0, y0, x1, y1):
    w, h, inner = pattern
    out = []
    ty = math.floor(y0 / h) * h
    while ty < y1:
        tx = math.floor(x0 / w) * w
        while tx < x1:
            out.append(f"<g transform='translate({tx:g},{ty:g})'>{inner}</g>")
            tx += w
        ty += h
    return "".join(out)


def for_direct2d(svg, pats):
    clip_n = [0]

    def fix(m):
        tag = m.group(0)
        a = attrs_of(tag)
        fill = re.match(r"url\(#([^)]+)\)", a.get("fill", ""))
        stroke = re.match(r"url\(#([^)]+)\)", a.get("stroke", ""))
        if stroke and stroke.group(1) in pats:
            tag = tag.replace(a["stroke"], PLAIN_STROKE.get(stroke.group(1), "#888888"))
        if not (fill and fill.group(1) in pats):
            return tag
        pat = pats[fill.group(1)]
        if tag.startswith("<rect"):
            x0, y0 = float(a["x"]), float(a["y"])
            x1, y1 = x0 + float(a["width"]), y0 + float(a["height"])
            clip = a.get("clip-path")
            return f"<g clip-path='{clip}'>{tiles(pat, x0, y0, x1, y1)}</g>" if clip else tiles(pat, x0, y0, x1, y1)
        pts = flatten(a["d"])
        xs, ys = [p[0] for p in pts], [p[1] for p in pts]
        clip_n[0] += 1
        cid = f"d2dclip{clip_n[0]}"
        out = (f"<defs><clipPath id='{cid}'><path d='{a['d']}'/></clipPath></defs>"
               f"<g clip-path='url(#{cid})'>{tiles(pat, min(xs), min(ys), max(xs), max(ys))}</g>")
        if "stroke" in a and a["stroke"] != "none":  # keep the outline as its own stroke-only path
            keep = " ".join(f"{k}='{v}'" for k, v in a.items() if k.startswith("stroke") or k == "opacity")
            out += f"<path d='{a['d']}' fill='none' {keep}/>"
        return out

    svg = re.sub(r"<(?:path|rect)\b[^>]*/>", fix, svg)
    return re.sub(r"<pattern\b.*?</pattern>", "", svg, flags=re.S)


SPRITES = [("body-standing", None), ("body-wings", None), ("body-jets", None)] + [(p, p) for p in MOVING_PARTS]


def write_rig_header(manifest):
    """The anchors and sprite list as C++ constants for the styles, and the resource list for the .scr."""
    root = ART.parent
    names = [n.replace("-", "_") for n, _ in SPRITES]
    boxes = []
    for n, part in SPRITES:
        boxes.append(manifest["poses"][n[5:]]["viewBox"] if part is None else Part(part).view_box)
    f = lambda v: f"{v:.4f}f"
    lines = ["// Generated by art/tools/views3d.py from the art. Do not edit; run the script.",
             "#pragma once", "", "namespace fv::art {", "",
             "// Sprites in atlas order. view_box is the sprite's own coordinates (x, y, width, height).",
             "struct SpriteDef {", "    const char* resource;", "    float view_box[4];", "};", "",
             "enum Sprite : unsigned short {"]
    lines += [f"    {n}," for n in names] + ["    sprite_count,", "};", "",
                                              "inline constexpr SpriteDef sprites[sprite_count] = {"]
    for n, b in zip(names, boxes):
        lines.append(f'    {{"{n.upper()}", {{{", ".join(f(float(v)) for v in b)}}}}},')
    lines += ["};", "", "struct Vec2 {", "    float x, y;", "};", "",
              "// Screen pixels per world unit along each world axis: x forward, y up, z toward the near side."]
    for axis in "xyz":
        v = manifest["projection"][axis]
        lines.append(f"inline constexpr Vec2 axis_{axis} = {{{f(v[0])}, {f(v[1])}}};")
    lines += ["", "// Where moving parts attach, in body-sprite coordinates (origin at the hood pivot)."]
    for pose, data in manifest["poses"].items():
        for k, v in data["anchors"].items():
            lines.append(f"inline constexpr Vec2 {pose}_{k} = {{{f(v[0])}, {f(v[1])}}};")
    w = manifest["wings"]
    lines += ["", f"inline constexpr float wing_near_lift_deg = {f(w['near']['lift'])};",
              f"inline constexpr float wing_near_scale = {f(w['near']['scale'])};",
              f"inline constexpr float wing_far_lift_deg = {f(w['far']['lift'])};",
              f"inline constexpr float wing_far_scale = {f(w['far']['scale'])};",
              f"inline constexpr float wing_beat_deg = {f(w['beat_deg'])};",
              f"inline constexpr float beam_scale = {f(manifest['beam']['scale'])};",
              f"inline constexpr float cord_length = {f(manifest['cord']['length'])};",
              "", "} // namespace fv::art", ""]
    out = root / "src" / "styles" / "art" / "rig.h"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text("\n".join(lines), encoding="utf-8")
    rc = ["// Generated by art/tools/views3d.py. The sprites, embedded in the .scr. Paths are from src/platform/windows."]
    for (n, part), name in zip(SPRITES, names):
        path = f"../../../art/atlas/{n}.svg" if part is None else f"../../../art/parts/{part}.svg"
        rc.append(f'{name.upper()} RCDATA "{path}"')
    (root / "src" / "styles" / "art" / "sprites.rc").write_text("\r\n".join(rc) + "\r\n", encoding="utf-8")
    print(f"wrote {out}")


def write_vacuums_scene(manifest):
    """The attachment points and the pictures of scenes/vacuums. The rest of its scene.json is written by hand."""
    folder = ART.parent / "scenes" / "vacuums"
    path = folder / "scene.json"
    # The anchor of each part that has one, in the order the parts are drawn.
    order = {"wings": ["cord", "wing_far", "beam", "wing_near"],
             "jets": ["jet_far", "jet_near", None, None, None, None, "cord", "jet_far", "beam", "jet_near"]}
    scene = path.read_text(encoding="utf-8")
    for variant, names in order.items():
        start = scene.index(f'"id": "{variant}"')
        left = iter(names)

        def place(m):
            name = next(left, None)
            if name is None:  # a speed line, placed by hand
                return m.group(0)
            x, y = manifest["poses"][variant]["anchors"][name]
            return f'"at": [{round(x, 2):g}, {round(y, 2):g}]'

        scene = scene[:start] + re.sub(r'"at": \[[^\]]*\]', place, scene[start:], count=len(names))
    path.write_text(scene, encoding="utf-8", newline="\n")
    for file in re.findall(r'"file": "([^"]+)"', scene):
        source = (ATLAS if file.startswith("body-") else ART / "parts") / file
        (folder / file).write_bytes(source.read_bytes())
    print(f"wrote {folder}")


def export_atlas():
    import json
    ATLAS.mkdir(exist_ok=True)
    poses = {}
    for name in TILT:
        art, box = body_svg(name)
        extra = ("<radialGradient id='vc-floor'><stop offset='0' stop-color='#000' stop-opacity='0.5'/>"
                 "<stop offset='1' stop-color='#000' stop-opacity='0'/></radialGradient>")
        defs = defs_for(BODY_DEFS, extra)
        svg = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{" ".join(map(str, box))}" data-sprite="body-{name}">'
               f"{defs}<g id='body-{name}'>{art}</g></svg>\n")
        svg = for_direct2d(svg, patterns_in(defs))
        (ATLAS / f"body-{name}.svg").write_text(svg, encoding="utf-8")
        poses[name] = {"sprite": f"atlas/body-{name}.svg", "viewBox": box, "tilt_deg": TILT[name], "anchors": rig(name)}
    manifest = {
        "about": "Isometric sprites for the engine. Bodies are baked once per pose; each moving part is a part sprite "
                 "drawn with one 2x3 matrix built from the projection and the anchors. Units: sprite pixels at scale 1, "
                 "origin at the hood pivot. Generated by tools/views3d.py; do not edit by hand.",
        "projection": projection(),
        "poses": poses,
        "parts": {p: f"parts/{p}.svg" for p in MOVING_PARTS},
        "wings": {**WINGS, "matrix": "u axis = scale * X; v axis = -scale * (sin(lift + beat) * Y + side * cos(lift + beat) * Z)"},
        "jets": {"flame_matrix": "u axis = -length * X; v axis = Z; near flame length x1.08",
                 "smoke": "4 puffs per jet at anchor + P(-150 - 260 f, 10 + 30 f, 0), scale (0.35 + 0.6 f) * 0.8165, "
                          "opacity 0.8 - 0.65 f, f = (i + phase) / 4"},
        "beam": {"scale": BEAM["scale"], "matrix": "u axis = scale * X; v axis = scale * Z; additive"},
        "cord": {"length": CORD["length"], "shape": "28 segments; at t: P(-length t, 20 s sin(2 pi (1.4 t - phase)) - 26 t^2, "
                 "14 s sin(2 pi (1.4 t - phase) + 1.3) + 22 t), s = t^1.3; plug at the end"},
        "draw_order": ["smoke", "streaks", "cord", "wing_far", "flame_far", "body", "beam", "flame_near", "wing_near"],
    }
    (ATLAS / "atlas.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    print(f"wrote {ATLAS}")
    return manifest


def flight_preview(manifest):
    """A self-contained HTML page that flies a fleet using only the atlas and its rules, as the engine will."""
    import json
    bodies = "".join(f"<g id='body-{n}'>{body_svg(n)[0]}</g>" for n in ("wings", "jets"))
    parts = "".join(f"<g id='p-{p}'>{group(p)}</g>" for p in MOVING_PARTS)
    defs = defs_for(BODY_DEFS + MOVING_PARTS,
                    "<radialGradient id='vc-floor'><stop offset='0' stop-color='#000'/></radialGradient>"
                    "<filter id='vc-far'><feComponentTransfer><feFuncR type='linear' slope='0.55'/>"
                    "<feFuncG type='linear' slope='0.55'/><feFuncB type='linear' slope='0.6'/></feComponentTransfer></filter>")
    html = PREVIEW_HTML.replace("%TITLE%", TITLE).replace("%DEFS%", defs + "<defs>" + bodies + parts + "</defs>") \
        .replace("%ATLAS%", json.dumps(manifest))
    out = ART / "sheets" / "flight-preview.html"
    out.write_text(html, encoding="utf-8")
    print(f"wrote {out}")


PREVIEW_HTML = """<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><title>%TITLE%: flight preview</title>
<style>html,body{margin:0;height:100%;background:#050816;overflow:hidden}svg{display:block;width:100vw;height:100vh}
#cap{position:fixed;left:16px;bottom:12px;color:#9aa6c4;font:14px Segoe UI,sans-serif}</style></head>
<body><svg id="sky" xmlns="http://www.w3.org/2000/svg">%DEFS%
<defs><linearGradient id="bg" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#050816"/>
<stop offset="0.6" stop-color="#141d42"/><stop offset="1" stop-color="#2a2a52"/></linearGradient></defs>
<rect width="100%" height="100%" fill="url(#bg)"/><g id="stars"></g><g id="fleet"></g></svg>
<div id="cap">%TITLE%: flight preview, built only from art/atlas (wings and jets, jets fly faster)</div>
<script>
const A = %ATLAS%;
const NS = "http://www.w3.org/2000/svg", X = A.projection.x, Y = A.projection.y, Z = A.projection.z;
const P = (x, y, z) => [x * X[0] + y * Y[0] + z * Z[0], x * X[1] + y * Y[1] + z * Z[1]];
const el = (tag, attrs, parent) => { const e = document.createElementNS(NS, tag);
  for (const k in attrs) e.setAttribute(k, attrs[k]); if (parent) parent.appendChild(e); return e; };
const use = (id, parent, extra) => el("use", Object.assign({href: "#" + id}, extra || {}), parent);
const mat = (u, v, o) => `matrix(${u[0]},${u[1]},${v[0]},${v[1]},${o[0]},${o[1]})`;
const sky = document.getElementById("sky"), fleet = document.getElementById("fleet");
let W = innerWidth, H = innerHeight; addEventListener("resize", () => { W = innerWidth; H = innerHeight; });
for (let i = 0; i < 260; i++) el("circle", {cx: Math.random() * 3000, cy: Math.random() * 2000,
  r: [0.7, 1, 1.4][i % 3], fill: "#fff", opacity: 0.25 + Math.random() * 0.55}, document.getElementById("stars"));
const dir = (() => { const l = Math.hypot(X[0], X[1]); return [X[0] / l, X[1] / l]; })();
function spawn(v, anywhere) {
  const sx = Math.random() * W, sy = Math.random() * H;
  const back = anywhere ? 0 : Math.max(W, H) * 0.9 + 300;
  v.x = sx - dir[0] * back; v.y = sy - dir[1] * back;
}
const vacs = [];
for (let i = 0; i < 11; i++) {
  const style = i % 3 === 2 ? "jets" : "wings", k = 0.14 + 0.3 * (i / 10);
  const g = el("g", {}, null), parts = {};
  const pose = A.poses[style];
  if (style === "jets") { parts.smoke = []; for (let j = 0; j < 8; j++) parts.smoke.push(use("p-exhaust-puff", g));
    parts.streaks = []; for (let j = 0; j < 4; j++) parts.streaks.push(use("p-speed-streak", g)); }
  parts.cord = [el("path", {fill: "none", stroke: "#050505", "stroke-width": 4.9, "stroke-linecap": "round"}, g),
                el("path", {fill: "none", stroke: "#2a2a2a", "stroke-width": 3.3, "stroke-linecap": "round"}, g)];
  parts.plug = el("g", {}, g);
  el("rect", {x: 0, y: -8, width: 20, height: 16, rx: 4, fill: "#1d1d1d", stroke: "#000"}, parts.plug);
  el("path", {d: "M20,-4 L30,-4 M20,4 L30,4", stroke: "#d8c27a", "stroke-width": 2.5, "stroke-linecap": "round"}, parts.plug);
  if (style === "wings") parts.wingFar = use("p-wing-metal", g, {filter: "url(#vc-far)"});
  if (style === "jets") parts.flameFar = use("p-jet-flame", g, {style: "mix-blend-mode:screen"});
  use("body-" + style, g);
  parts.beam = use("p-headlight-glow", g, {style: "mix-blend-mode:screen"});
  if (style === "jets") parts.flameNear = use("p-jet-flame", g, {style: "mix-blend-mode:screen"});
  if (style === "wings") parts.wingNear = use("p-wing-metal", g);
  const v = {style, k, g, parts, pose, phase: Math.random(), speed: (style === "jets" ? 260 : 140) * (0.5 + k)};
  spawn(v, true); vacs.push(v);
}
vacs.sort((a, b) => a.k - b.k).forEach(v => fleet.appendChild(v.g));
function wingMatrix(w, beat, o) {
  const a = (w.lift + beat) * Math.PI / 180, s = w.scale;
  return mat([s * X[0], s * X[1]], [-s * (Math.sin(a) * Y[0] + w.side * Math.cos(a) * Z[0]),
              -s * (Math.sin(a) * Y[1] + w.side * Math.cos(a) * Z[1])], o);
}
let last = performance.now();
function frame(now) {
  const dt = Math.min(0.05, (now - last) / 1000); last = now; const t = now / 1000;
  for (const v of vacs) {
    v.x += dir[0] * v.speed * dt; v.y += dir[1] * v.speed * dt;
    if (v.x > W + 400 || v.y > H + 400) spawn(v, false);
    v.g.setAttribute("transform", `translate(${v.x},${v.y}) scale(${v.k})`);
    const an = v.pose.anchors, p = v.parts, ph = (t * 1.3 + v.phase) % 1;
    // Cord and plug.
    const c = an.cord, pts = [];
    for (let i = 0; i <= 28; i++) { const u = i / 28, s = Math.pow(u, 1.3), w = 2 * Math.PI * (1.4 * u - ph);
      const q = P(-A.cord.length * u, 20 * s * Math.sin(w) - 26 * u * u, 14 * s * Math.sin(w + 1.3) + 22 * u);
      pts.push([c[0] + q[0], c[1] + q[1]]); }
    const d = "M" + pts.map(q => q[0].toFixed(1) + "," + q[1].toFixed(1)).join(" L");
    p.cord.forEach(e => e.setAttribute("d", d));
    const e1 = pts[27], e2 = pts[28];
    p.plug.setAttribute("transform", `translate(${e2[0]},${e2[1]}) rotate(${Math.atan2(e2[1] - e1[1], e2[0] - e1[0]) * 180 / Math.PI}) scale(0.8165)`);
    p.beam.setAttribute("transform", mat([A.beam.scale * X[0], A.beam.scale * X[1]], [A.beam.scale * Z[0], A.beam.scale * Z[1]], an.beam));
    if (v.style === "wings") {
      const beat = A.wings.beat_deg * Math.sin(2 * Math.PI * (t * 1.6 + v.phase));
      p.wingFar.setAttribute("transform", wingMatrix(A.wings.far, beat, an.wing_far));
      p.wingNear.setAttribute("transform", wingMatrix(A.wings.near, beat, an.wing_near));
    } else {
      const flick = 0.85 + 0.2 * Math.sin(t * 31 + v.phase * 7) + 0.08 * Math.sin(t * 53);
      p.flameFar.setAttribute("transform", mat([-flick * X[0], -flick * X[1]], Z, an.jet_far));
      p.flameNear.setAttribute("transform", mat([-flick * 1.08 * X[0], -flick * 1.08 * X[1]], Z, an.jet_near));
      [an.jet_far, an.jet_near].forEach((o, side) => { for (let i = 0; i < 4; i++) {
        const f = ((i + ((t * 1.5 + v.phase + side * 0.5) % 1)) / 4), q = P(-150 - 260 * f, 10 + 30 * f, 0);
        const e = p.smoke[side * 4 + i];
        e.setAttribute("transform", `translate(${o[0] + q[0]},${o[1] + q[1]}) scale(${(0.35 + 0.6 * f) * 0.8165})`);
        e.setAttribute("opacity", (0.8 - 0.65 * f).toFixed(2)); } });
      const ang = Math.atan2(X[1], X[0]) * 180 / Math.PI;
      [[-120, 1.3, 0.5], [-30, 0.9, 0.4], [70, 1.4, 0.45], [150, 1.0, 0.3]].forEach(([dy, len, o], i) => {
        const q = P(-140, dy, 0);
        p.streaks[i].setAttribute("transform", `translate(${q[0]},${q[1]}) rotate(${ang}) scale(${len})`);
        p.streaks[i].setAttribute("opacity", o); });
    }
  }
  requestAnimationFrame(frame);
}
requestAnimationFrame(frame);
</script></body></html>
"""


if __name__ == "__main__":
    isometric_sheet()
    manifest = export_atlas()
    write_rig_header(manifest)
    write_vacuums_scene(manifest)
    flight_preview(manifest)
