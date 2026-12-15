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

from compose import CATALOGUE, SHEETS, TITLE, Part, Sheet, text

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
    quads = []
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
            if pattern:
                body = (f"<path d='{d}' fill='{pattern}' stroke='{shade(colour, f)}' stroke-width='0.6'/>"
                        f"<path d='{d}' fill='#000' opacity='{(1 - f) * 0.85:.2f}'/>")
            else:
                c = shade(colour, f)
                body = f"<path d='{d}' fill='{c}' stroke='{c}' stroke-width='0.8'/>"
            quads.append((pose.screen_world(w)[1], body))
    quads.sort(key=lambda q: q[0])
    sx, z = ring[-1]
    xs, ys = [p[0] for p in outline], [p[1] for p in outline]
    at = ((min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2)
    face = (f"<g transform='{pose.art_face(z, at)} translate({cx},0) scale({sx:.3f},1) translate({-cx},0)'>{art}</g>"
            if art else "")
    return "".join(q[1] for q in quads) + face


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
    half = zs + [(-z, y) for z, y in reversed(zs)]
    return [(x, y + lift, z) for z, y in half]


def oval_ring(x, rz, ry, cy, n=18):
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
    housing = loft([oval_ring(34, 20, 22, 42), oval_ring(46, 40, 36, 44), oval_ring(70, 50, 42, 46),
                    oval_ring(150, 52, 44, 46), oval_ring(188, 46, 40, 44), oval_ring(202, 30, 30, 40)], "chrome")
    nozzle = loft([nozzle_ring(186, 46, 34, 64, 20, 6), nozzle_ring(200, 72, 36, 70, 14, 6),
                   nozzle_ring(214, 112, 36, 68, 10, 6), nozzle_ring(250, 114, 34, 58, 10, 6),
                   nozzle_ring(298, 114, 32, 46, 10, 6), nozzle_ring(306, 108, 30, 40, 8, 6)], "chrome")
    rect = lambda x: [(x, 10, -24), (x, 44, -24), (x, 44, 24), (x, 10, 24)]
    plate = loft([rect(296), rect(311)], "chrome")
    medal = pose.plane_matrix((311.5, 27, 0), (0, 0, -1), (0, -1, 0))
    return (draw_faces(pose, bump) + draw_faces(pose, housing) + draw_faces(pose, nozzle) + draw_faces(pose, plate)
            + f"<g transform='{medal}'><circle r='13' fill='#e8ecef' stroke='#3b4248' stroke-width='1.5'/>"
              f"<circle r='10' fill='url(#h40-medal)'/><circle cx='-3' cy='-3' r='2.5' fill='#ffd0c8' opacity='0.8'/></g>")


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


def vacuum_1940s(pose, flying=False, wings=False, puffed=False, flap=0.0, jets=False, flame=1.0, wave=0.0):
    """The chrome-and-tartan machine, drawn back to front. Same options as vacuum_1950s; wave is the cord's phase."""
    cloth_art = group("bag-1940s", "bag-1940s-cloth")
    bag_half = 74 if puffed else 64
    lamp = (300, 58)
    out = []
    if not flying:
        out.append(shadow(pose))
    if flying:
        out.append(cord_wave(pose, (34, 22, 20), wave, length=230))  # from the back of the motor housing
    if wings:
        out.append(wing(pose, (66, 300, -bag_half + 6), -1, 30 + flap, 0.95, far=True))
    if jets:
        out.append(jet_flame(pose, -1, flame))
        out.append(jet_pod(pose, -1))
    out.append(red_wheel(pose, -122))
    out.append(bag_bar(pose))
    out.append(pillow(pose, flatten(first_path(cloth_art)),
                      bag_half, 68, "#7a1820", cloth_art, pattern="url(#b40-plaid)"))
    out.append(handle_1940s(pose, coiled=not flying))
    out.append(head_1950s(pose))
    # The fan elbow: a big chrome bend on the near side, from the foot of the bag down into the motor housing.
    out.append(tube3d(pose, [(80, 96, 18), (92, 94, 42), (112, 76, 56), (128, 50, 56)], 30, "#c9d0d6", "#3b4248", "#ffffff"))
    out.append(red_wheel(pose, 122))
    out.append(headlamp(pose, lamp))
    if flying:
        out.append(beam(pose, 1.2, (lamp[0] + 2, lamp[1])))
    if jets:
        out.append(jet_flame(pose, 1, flame * 1.08))
        out.append(jet_pod(pose, 1))
    if wings:
        out.append(wing(pose, (66, 300, bag_half - 6), 1, 18 + flap, 1.0, far=False))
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


if __name__ == "__main__":
    isometric_sheet()
