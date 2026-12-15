"""Builds the review sheets in art/sheets from the parts in art/parts.

    python art/tools/compose.py

The parts are the source art; the sheets are generated. Standard library only.
"""

import json
import math
import random
import re
from pathlib import Path

ART = Path(__file__).resolve().parent.parent
SHEETS = ART / "sheets"
CATALOGUE = json.loads((ART / "parts.json").read_text(encoding="utf-8"))
PARTS = {p["id"]: p for p in CATALOGUE["parts"]}

TITLE = "Before Light Flying Vacuums"
FONT = "font-family='Segoe UI, Helvetica, Arial, sans-serif'"


class Part:
    def __init__(self, part_id):
        meta = PARTS[part_id]
        text = (ART / meta["file"]).read_text(encoding="utf-8")
        self.id = part_id
        self.meta = meta
        self.view_box = [float(v) for v in re.search(r'viewBox="([^"]+)"', text).group(1).split()]
        inner = re.sub(r"^.*?<svg[^>]*>", "", text, count=1, flags=re.S)
        inner = re.sub(r"</svg>\s*$", "", inner, flags=re.S)
        defs = re.search(r"<defs>(.*?)</defs>", inner, flags=re.S)
        self.defs = defs.group(1) if defs else ""
        self.body = re.sub(r"<defs>.*?</defs>", "", inner, flags=re.S).strip()


class Sheet:
    """Collects each part's defs once, so a part can be drawn many times."""

    def __init__(self, width, height):
        self.width, self.height = width, height
        self.defs = {}
        self.extra_defs = []
        self.items = []

    def part(self, part_id, transform="", attrs=""):
        p = Part(part_id)
        self.defs[part_id] = p.defs
        t = f' transform="{transform}"' if transform else ""
        return f"<g{t}{attrs}>{p.body}</g>"

    def add(self, svg):
        self.items.append(svg)

    def write(self, name):
        defs = "".join(self.defs.values()) + "".join(self.extra_defs)
        svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{self.width}" height="{self.height}" '
               f'viewBox="0 0 {self.width} {self.height}">\n<defs>{defs}</defs>\n' + "\n".join(self.items) + "\n</svg>\n")
        SHEETS.mkdir(exist_ok=True)
        (SHEETS / name).write_text(svg, encoding="utf-8")
        print("wrote", SHEETS / name)


def text(x, y, s, size=18, colour="#e8ecf4", anchor="start", weight="normal", opacity=1):
    return (f"<text x='{x}' y='{y}' {FONT} font-size='{size}' fill='{colour}' text-anchor='{anchor}' "
            f"font-weight='{weight}' opacity='{opacity}'>{s}</text>")


def body(sheet, era, with_coil=True, bag_transform=""):
    out = []
    for part_id in CATALOGUE["layers"][era]:
        if part_id.startswith("cord-coil") and not with_coil:
            continue
        out.append(sheet.part(part_id, bag_transform if part_id.startswith("bag") else ""))
    return "".join(out)


# ---------------------------------------------------------------------------------------------------------------
# Model sheet: both eras standing, and every part on its own with its pivot.

def model_sheet():
    s = Sheet(1800, 1180)
    s.extra_defs.append(
        "<linearGradient id='ms-bg' x1='0' y1='0' x2='0' y2='1'><stop offset='0' stop-color='#141c36'/>"
        "<stop offset='1' stop-color='#0b1022'/></linearGradient>"
        "<radialGradient id='ms-floor'><stop offset='0' stop-color='#000' stop-opacity='0.55'/>"
        "<stop offset='1' stop-color='#000' stop-opacity='0'/></radialGradient>")
    s.add("<rect width='1800' height='1180' fill='url(#ms-bg)'/>")
    s.add(text(48, 64, f"{TITLE}: model sheet", 32, weight="600"))
    s.add(text(48, 96, "F1 draft for review. Original art; no brand names or logos. Body parts share one frame "
               "(floor y = 600); add-on parts pivot at (0, 0).", 16, "#9aa6c4"))

    for i, (era, caption, note) in enumerate([
        ("1950s", "1950s upright", "plaid cloth bag, olive patch, plain board;|cast hood, bakelite grip, cord on hooks"),
        ("1930s", "1930s streamline", "pinstripe canvas bag, leather collar;|teardrop hood, speed lines, big headlamp"),
    ]):
        x, y, k = 120 + i * 460, 150, 1.45
        s.add(f"<ellipse cx='{x + 150 * k}' cy='{y + 602 * k}' rx='{140 * k}' ry='{12 * k}' fill='url(#ms-floor)'/>")
        s.add(f"<g transform='translate({x},{y}) scale({k}) translate(0,-10)'>{body(s, era)}</g>")
        s.add(text(x + 20, y + 640 * k + 40, caption, 22, weight="600"))
        for j, line in enumerate(note.split("|")):
            s.add(text(x + 20, y + 640 * k + 66 + j * 20, line, 14, "#9aa6c4"))

    # Exploded parts, each scaled to fit a tile, with its pivot marked.
    cols, tw, th, gx, gy = 4, 180, 196, 1040, 140
    for n, part_id in enumerate(p["id"] for p in CATALOGUE["parts"]):
        col, row = n % cols, n // cols
        tx, ty = gx + col * (tw + 10), gy + row * (th + 44)
        vx, vy, vw, vh = Part(part_id).view_box
        k = min((tw - 20) / vw, (th - 20) / vh)
        ox, oy = tx + (tw - vw * k) / 2, ty + (th - vh * k) / 2
        s.add(f"<rect x='{tx}' y='{ty}' width='{tw}' height='{th}' rx='8' fill='#1c2647' stroke='#2e3a64'/>")
        s.add(s.part(part_id, f"translate({ox:.1f},{oy:.1f}) scale({k:.4f}) translate({-vx},{-vy})"))
        px, py = PARTS[part_id]["pivot"]
        cx, cy = ox + (px - vx) * k, oy + (py - vy) * k
        s.add(f"<g stroke='#5ce1e6' stroke-width='1.5'><path d='M{cx - 7},{cy} L{cx + 7},{cy} M{cx},{cy - 7} "
              f"L{cx},{cy + 7}'/><circle cx='{cx}' cy='{cy}' r='3.5' fill='none'/></g>")
        s.add(text(tx + 4, ty + th + 18, part_id, 14, weight="600"))
        s.add(text(tx + 4, ty + th + 35, PARTS[part_id]["kind"], 12, "#9aa6c4"))
    s.add(text(gx, 1150, "Cyan cross: the pivot the part turns or bends about.", 14, "#9aa6c4"))
    s.write("model-sheet.svg")


# ---------------------------------------------------------------------------------------------------------------
# Flight sheet: the three flight styles over a night sky.

PIVOT = (150, 560)  # the hood pivot: the body turns about it


def flight(tx, ty, k, angle):
    """Returns the SVG transform for a body in flight, and a function mapping body points to sheet points."""
    a = math.radians(angle)

    def to_sheet(p):
        dx, dy = p[0] - PIVOT[0], p[1] - PIVOT[1]
        return (tx + k * (dx * math.cos(a) - dy * math.sin(a)), ty + k * (dx * math.sin(a) + dy * math.cos(a)))

    return f"translate({tx},{ty}) scale({k}) rotate({angle}) translate({-PIVOT[0]},{-PIVOT[1]})", to_sheet


def cord(start, k, sway):
    """The trailing cord: a curve from the upper hook, ending in a two-pin plug."""
    x, y = start
    pts = [(x, y), (x - 70 * k, y + (30 + sway) * k), (x - 150 * k, y + (-6 + sway) * k), (x - 230 * k, y + (36 - sway) * k)]
    d = (f"M{pts[0][0]:.1f},{pts[0][1]:.1f} C{pts[1][0]:.1f},{pts[1][1]:.1f} {pts[1][0] - 20 * k:.1f},{pts[2][1]:.1f} "
         f"{pts[2][0]:.1f},{pts[2][1]:.1f} S{pts[3][0] + 30 * k:.1f},{pts[3][1]:.1f} {pts[3][0]:.1f},{pts[3][1]:.1f}")
    ex, ey = pts[3]
    w = 5 * k
    return (f"<path d='{d}' fill='none' stroke='#5c4120' stroke-width='{w + 2 * k:.1f}' stroke-linecap='round'/>"
            f"<path d='{d}' fill='none' stroke='#7b5a2b' stroke-width='{w:.1f}' stroke-linecap='round'/>"
            f"<path d='{d}' fill='none' stroke='#c8a25a' stroke-width='{1.6 * k:.1f}' stroke-dasharray='{3 * k:.1f} {5 * k:.1f}'/>"
            f"<g transform='translate({ex:.1f},{ey:.1f}) scale({k})'>"
            f"<rect x='-22' y='-8' width='20' height='16' rx='4' fill='#2b2b2b' stroke='#111'/>"
            f"<path d='M-22,-4 L-31,-4 M-22,4 L-31,4' stroke='#d8c27a' stroke-width='2.5' stroke-linecap='round'/></g>")


def flight_sheet():
    s = Sheet(1800, 1000)
    s.extra_defs.append(
        "<linearGradient id='fs-sky' x1='0' y1='0' x2='0' y2='1'><stop offset='0' stop-color='#050816'/>"
        "<stop offset='0.6' stop-color='#141d42'/><stop offset='1' stop-color='#2a2a52'/></linearGradient>")
    s.add("<rect width='1800' height='1000' fill='url(#fs-sky)'/>")
    rng = random.Random(1932)
    stars = "".join(f"<circle cx='{rng.uniform(0, 1800):.0f}' cy='{rng.uniform(0, 780):.0f}' r='{rng.choice([0.7, 1, 1, 1.4, 1.8])}' "
                    f"fill='#ffffff' opacity='{rng.uniform(0.3, 0.9):.2f}'/>" for _ in range(220))
    s.add(stars)
    s.add(text(48, 64, f"{TITLE}: flight styles", 32, weight="600"))
    s.add(text(48, 96, "F1 draft for review. They fly left to right, tilted back as if being pushed across the sky, "
               "headlamp first, cord trailing. Mix flies all three; the jets are fastest.", 16, "#9aa6c4"))

    # The far wing is the same part, darker: the engine does this with the instance tint.
    s.extra_defs.append("<filter id='fs-far'><feComponentTransfer><feFuncR type='linear' slope='0.55'/>"
                        "<feFuncG type='linear' slope='0.55'/><feFuncB type='linear' slope='0.6'/></feComponentTransfer></filter>")
    k, tilt = 0.82, -30
    lamp = CATALOGUE["lamps"]
    beam = "style='mix-blend-mode:screen'"  # additive, like the engine's glow pass

    def glow_at(era, scale):
        # The beam points the way it flies (screen +x), so it is turned back against the body's tilt.
        return f"<g {beam}>" + s.part("headlight-glow", f"translate({lamp[era][0]},{lamp[era][1]}) rotate({-tilt}) scale({scale})") + "</g>"

    def wings(part_id, root, near_scale, far_scale, near_lift, far_lift):
        # Lift turns the wing up off the body (a mid-stroke pose); the far wing is a different phase of the beat.
        far = s.part(part_id, f"translate({root[0] - 8},{root[1] - 14}) rotate({-tilt + far_lift}) scale({far_scale})",
                     " filter='url(#fs-far)'")
        near = s.part(part_id, f"translate({root[0]},{root[1]}) rotate({-tilt + near_lift}) scale({near_scale})")
        return far, near

    # 1. Bag-wings, 1950s: the wings grow from the middle of the bag.
    t, to_sheet = flight(400, 650, k, tilt)
    far, near = wings("wing-fabric", (112, 292), 1.15, 1.0, 44, 18)
    s.add(f"<g transform='{t}'>{far}{glow_at('1950s', 1.1)}{body(s, '1950s', with_coil=False)}{near}</g>")
    s.add(cord(to_sheet((143, 148)), k, 10))
    s.add(text(170, 900, "Bag-wings", 24, weight="600"))
    s.add(text(170, 926, "The cloth bag splits into two flapping plaid wings (bend-strip).", 15, "#9aa6c4"))

    # 2. Chrome wings, 1930s: riveted wings bolted to the body at the same place.
    t, to_sheet = flight(900, 640, k, tilt)
    far, near = wings("wing-chrome", (116, 300), 1.05, 0.95, 40, 22)
    s.add(f"<g transform='{t}'>{far}{glow_at('1930s', 1.1)}{body(s, '1930s')}{near}</g>")
    s.add(cord(to_sheet((143, 148)), k, -6))
    s.add(text(700, 900, "Chrome wings", 24, weight="600"))
    s.add(text(700, 926, "Riveted streamline wings bolted to the handle; they beat slower and glide more.", 15, "#9aa6c4"))

    # 3. Jet glide, 1950s: no wings, a puffed-up bag, a short exhaust trail and speed streaks.
    jet_tilt = -38
    t, to_sheet = flight(1530, 610, k, jet_tilt)
    bx, by = to_sheet((24, 300))
    trail = []
    for i in range(5):
        f = i / 4
        trail.append(s.part("exhaust-puff", f"translate({bx - 24 - i * 44:.1f},{by + 6 + i * 7:.1f}) scale({0.6 + f * 0.7:.2f})",
                            f" opacity='{0.9 - f * 0.7:.2f}'"))
    streaks = "".join(s.part("speed-streak", f"translate({x:.0f},{y:.0f}) scale({sc})", f" opacity='{o}'")
                      for x, y, sc, o in [(1370, 470, 1.2, 0.55), (1400, 560, 0.9, 0.4), (1350, 650, 1.3, 0.45), (1420, 720, 0.9, 0.3)])
    puff_bag = "translate(96,176) scale(1.08,1.03) translate(-96,-176)"
    s.add(streaks + "".join(trail))
    tilt_saved, tilt = tilt, jet_tilt
    s.add(f"<g transform='{t}'>{glow_at('1950s', 1.2)}{body(s, '1950s', with_coil=False, bag_transform=puff_bag)}</g>")
    tilt = tilt_saved
    s.add(cord(to_sheet((143, 148)), k, 0))
    s.add(text(1300, 900, "Jet glide", 24, weight="600"))
    s.add(text(1300, 926, "No wings: it rides the exhaust from its puffed-up bag. Fastest.", 15, "#9aa6c4"))
    s.write("flight-styles.svg")


if __name__ == "__main__":
    model_sheet()
    flight_sheet()
