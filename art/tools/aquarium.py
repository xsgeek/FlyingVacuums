"""Draws the Aquarium (scenes/aquarium): its fish, sand, water and what lies on the sand, and writes scene.json.

    python art/tools/aquarium.py

To add a fish, add an entry to FISH and run this again. Fish are drawn facing right, about their own middle, in
units of which the scene fits 160 in one `size`. A body is one picture. The tail, the back fin and the fins below are
shared shapes in white, tinted for each fish, so that each can move by itself.
"""
import json
import math
import random
from pathlib import Path

OUT = Path(__file__).resolve().parents[2] / "scenes" / "aquarium"
rnd = random.Random(7)
FINE = 3  # the pictures are written this much larger than drawn here, as the saver never bakes one above its own size


def n(x):
    return f"{x:.1f}".rstrip("0").rstrip(".") if "." in f"{x:.1f}" else f"{x:.1f}"


def save(name, box, content, defs=""):
    head = f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{" ".join(n(v * FINE) for v in box)}">'
    text = head + (f"<defs>{defs}</defs>" if defs else "") + f'<g transform="scale({FINE})">{content}</g></svg>\n'
    (OUT / f"{name}.svg").write_text(text, encoding="utf-8", newline="\n")


# Pieces to draw patterns with. Everything is clipped to the body.

def bar(x, w, colour, bow=6, lean=0, edge=None, edge_w=3, h=70):
    """A band from top to bottom, bowed forward in its middle."""
    def band(x, w, colour):
        a, b = x - w / 2, x + w / 2
        return (f'<path d="M{n(a + lean)} {-h}Q{n(a + bow)} 0 {n(a - lean)} {h}L{n(b - lean)} {h}Q{n(b + bow)} 0 {n(b + lean)} {-h}Z" '
                f'fill="{colour}"/>')
    return (band(x, w + 2 * edge_w, edge) if edge else "") + band(x, w, colour)


def line(points, colour, w):
    d = f"M{n(points[0][0])} {n(points[0][1])}"
    for i in range(1, len(points) - 1):
        (x, y), (u, v) = points[i], points[i + 1]
        d += f"Q{n(x)} {n(y)} {n((x + u) / 2)} {n((y + v) / 2)}"
    d += f"L{n(points[-1][0])} {n(points[-1][1])}"
    return f'<path d="{d}" fill="none" stroke="{colour}" stroke-width="{n(w)}" stroke-linecap="round"/>'


def blob(d, colour, opacity=1):
    return f'<path d="{d}" fill="{colour}"' + (f' fill-opacity="{opacity}"' if opacity < 1 else "") + "/>"


def dot(x, y, r, colour, ry=None, opacity=1):
    more = f' fill-opacity="{opacity}"' if opacity < 1 else ""
    return f'<ellipse cx="{n(x)}" cy="{n(y)}" rx="{n(r)}" ry="{n(ry or r)}" fill="{colour}"{more}/>'


def dots(colour, r, step, x0=-60, x1=40, y0=-45, y1=45):
    out, row = "", 0
    y = y0
    while y <= y1:
        x = x0 + (step / 2 if row % 2 else 0)
        while x <= x1:
            out += dot(x + rnd.uniform(-1.5, 1.5), y + rnd.uniform(-1.5, 1.5), r * rnd.uniform(0.8, 1.15), colour)
            x += step
        y += step * 0.8
        row += 1
    return out


def outline(f):
    """The body: nose, over the back, the root of the tail, and back along the belly."""
    x0, x1 = -f["l"] / 2, f["l"] / 2
    up, down, root, px, nose, ny = f["up"], f["down"], f["root"], f.get("peak", 8), f.get("nose", 0.55), f.get("ny", 3)
    beak = f.get("beak", 0)  # a long snout
    d = f"M{n(x1 + beak)} {n(ny)}"
    if beak:
        d += f"L{n(x1 - 4)} {n(ny - 5)}"
        nose_top, nose_low = f"{n(x1 - 12)} {n(ny - 9)}", f"{n(x1 - 12)} {n(ny + 9)}"
    else:
        nose_top, nose_low = f"{n(x1)} {n(ny - nose * up)}", f"{n(x1)} {n(ny + nose * down)}"
    d += f"C{nose_top} {n(px + 0.5 * (x1 - px))} {n(-up)} {n(px)} {n(-up)}"
    d += f"C{n(px - 0.5 * (px - x0))} {n(-up)} {n(x0 + 0.3 * (px - x0))} {n(-root)} {n(x0)} {n(-root)}"
    d += f"L{n(x0)} {n(root)}"
    d += f"C{n(x0 + 0.3 * (px - x0))} {n(root)} {n(px - 0.5 * (px - x0))} {n(down)} {n(px)} {n(down)}"
    d += f"C{n(px + 0.5 * (x1 - px))} {n(down)} {nose_low} " + (f"{n(x1 - 4)} {n(ny + 5)}" if beak else f"{n(x1)} {n(ny)}")
    return d + "Z"


def body(f):
    x0, x1, up, down = -f["l"] / 2, f["l"] / 2, f["up"], f["down"]
    top, middle, belly = f["colours"]
    path = outline(f)
    defs = (f'<linearGradient id="b" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="{top}"/><stop offset="0.45" stop-color="{middle}"/>'
            f'<stop offset="1" stop-color="{belly}"/></linearGradient>'
            '<linearGradient id="s" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ffffff" stop-opacity="0.05"/>'
            '<stop offset="0.24" stop-color="#ffffff" stop-opacity="0.34"/><stop offset="0.5" stop-color="#ffffff" stop-opacity="0"/>'
            '<stop offset="0.7" stop-color="#000820" stop-opacity="0"/><stop offset="1" stop-color="#000820" stop-opacity="0.38"/></linearGradient>'
            f'<clipPath id="c"><path d="{path}"/></clipPath>')
    scales = ""
    if f.get("scales", True):
        step = 9
        for i in range(int((x1 - 30 - x0) / step)):
            for j in range(int((up + down) / 8) + 1):
                x, y = x0 + 6 + i * step + (step / 2 if j % 2 else 0), -up + j * 8
                scales += f"M{n(x + 2)} {n(y - 4)}q-6 4 0 8"
        scales = f'<path d="{scales}" fill="none" stroke="#000820" stroke-opacity="0.13" stroke-width="1"/>'
    ex, ey, er = x1 - f.get("eye_back", 19), f.get("eye_y", -7), f.get("eye", 6)
    gill = ex - er - 9
    eye = (dot(ex, ey, er + 1.2, "#0a1020", opacity=0.55) + dot(ex, ey, er, f.get("iris", "#f3d36a")) + dot(ex + 0.6, ey, er * 0.62, "#05070d") +
           dot(ex + er * 0.35, ey - er * 0.35, er * 0.24, "#ffffff"))
    mx = x1 + f.get("beak", 0)
    ny = f.get("ny", 3)
    mouth = f'<path d="M{n(mx - 0.5)} {n(ny + 1)}q-4 {n(2.5)} -8 1.5" fill="none" stroke="#000820" stroke-opacity="0.55" stroke-width="1.6" stroke-linecap="round"/>'
    lips = f.get("lips")
    if lips:
        mouth = dot(mx - 2, ny - 1.5, 5, lips, 3) + dot(mx - 3, ny + 3, 4.5, lips, 2.8) + mouth
    gills = (f'<path d="M{n(gill)} {n(ey - 6)}q-7 11 1 {n(0.5 * down + 10)}" fill="none" stroke="#000820" stroke-opacity="0.3" stroke-width="2" stroke-linecap="round"/>')
    content = (f'<path d="{path}" fill="url(#b)"/><g clip-path="url(#c)">{f["pattern"]}{scales}{gills}<path d="{path}" fill="url(#s)"/></g>'
               f'<path d="{path}" fill="none" stroke="{f.get("edge", "#101828")}" stroke-opacity="0.55" stroke-width="1.6"/>{mouth}{eye}')
    pad = 4
    save(f["id"], (x0 - pad, -up - pad, f["l"] + f.get("beak", 0) + 2 * pad, up + down + 2 * pad), content, defs)


# Fins, in white. A tail's joint is at x = 0 and it reaches back; a back fin stands on y = 0; a belly fin hangs from it.

FIN = ('<linearGradient id="f" x1="{0}" y1="{1}" x2="{2}" y2="{3}"><stop offset="0" stop-color="#ffffff"/>'
       '<stop offset="1" stop-color="#dfe8f2" stop-opacity="0.72"/></linearGradient>')


def fin(name, box, path, rays, way):
    save(name, box, f'<path d="{path}" fill="url(#f)" stroke="#33415a" stroke-opacity="0.45" stroke-width="1.3" stroke-linejoin="round"/>'
                    f'<path d="{rays}" fill="none" stroke="#25324a" stroke-opacity="0.32" stroke-width="1.1" stroke-linecap="round"/>', FIN.format(*way))


def fan(length, spread, count, root=4, bulge=0.0):
    out = ""
    for i in range(count):
        a = -1 + 2 * i / (count - 1)
        reach = length * (1 - bulge * (1 - a * a))
        out += f"M-3 {n(a * root)}L{n(-reach)} {n(a * spread)}"
    return out


def fins():
    back = (1, 0, 0, 0)
    fin("tail-round", (-42, -27, 46, 54), "M2 -7C-10 -12 -20 -23 -32 -21C-42 -12 -42 12 -32 21C-20 23 -10 12 2 7Z", fan(35, 17, 8, 5, -0.05), back)
    fin("tail-fan", (-46, -34, 50, 68), "M2 -6C-12 -10 -26 -26 -42 -31C-36 -12 -36 12 -42 31C-26 26 -12 10 2 6Z", fan(38, 26, 9, 4, 0.12), back)
    fin("tail-fork", (-52, -36, 56, 72), "M2 -5C-14 -8 -30 -25 -50 -34C-40 -18 -30 -8 -25 0C-30 8 -40 18 -50 34C-30 25 -14 8 2 5Z", fan(43, 29, 9, 4, 0.44), back)
    fin("tail-lyre", (-72, -34, 76, 68), "M2 -5C-14 -8 -26 -26 -70 -32C-46 -20 -30 -12 -26 0C-30 12 -46 20 -70 32C-26 26 -14 8 2 5Z", fan(45, 23, 9, 4, 0.42), back)
    fin("tail-moon", (-44, -44, 48, 88), "M2 -5C-10 -8 -20 -34 -42 -42C-32 -24 -23 -12 -22 0C-23 12 -32 24 -42 42C-20 34 -10 8 2 5Z", fan(34, 31, 9, 4, 0.36), back)
    up = (0, 1, 0, 0)

    def rays(xs, tops):
        return "".join(f"M{n(x)} -1L{n(x - lean)} {n(-t)}" for x, (t, lean) in zip(xs, tops))
    fin("back-long", (-48, -22, 90, 24), "M40 1C30 -13 14 -19 -4 -18C-20 -18 -34 -20 -45 -16C-42 -8 -40 -4 -36 1Z",
        rays(range(-32, 38, 6), [(15, 7), (16, 7), (16, 6), (16, 6), (16, 5), (16, 5), (16, 4), (15, 4), (14, 3), (12, 3), (9, 3), (5, 2)]), up)
    fin("back-sail", (-54, -44, 90, 46), "M32 1C22 -18 2 -32 -24 -41C-34 -43 -46 -42 -52 -38C-42 -28 -38 -14 -34 1Z",
        rays(range(-30, 30, 6), [(37, 14), (37, 11), (35, 10), (32, 9), (28, 8), (24, 7), (19, 6), (14, 5), (9, 4), (5, 3)]), up)
    spikes = "M38 1L36 -12L30 -7L26 -19L19 -9L14 -22L7 -10L1 -23L-6 -10L-13 -21C-24 -24 -36 -22 -44 -15C-40 -8 -37 -4 -34 1Z"
    fin("back-spiny", (-47, -26, 88, 28), spikes, rays([36, 27, 15, 2, -11, -18, -24, -30], [(10, 0), (17, 1), (20, 1), (21, 1), (19, 2), (19, 6), (17, 7), (13, 8)]), up)
    fin("back-plume", (-102, -66, 134, 68), "M28 1C22 -22 10 -40 -12 -53C-40 -66 -76 -62 -100 -36C-72 -50 -46 -46 -34 -30C-28 -20 -28 -8 -30 1Z",
        rays(range(-24, 26, 7), [(32, 8), (38, 12), (38, 13), (34, 12), (28, 10), (20, 8), (11, 5), (5, 3)]), up)
    fan_of_spines = ""
    webs = ""
    for i in range(9):
        a = math.radians(60 + i * 11)
        x, reach = 24 - i * 7.5, 46 - abs(i - 3) * 2.5
        tx, ty = x + reach * math.cos(a), -reach * math.sin(a)
        fan_of_spines += f"M{n(x)} 0L{n(tx)} {n(ty)}"
        bx = x - 7
        webs += f"M{n(x + 1)} 1L{n(x + 0.6 * (tx - x))} {n(0.62 * ty)}L{n(bx)} 1Z"
    save("back-quills", (-72, -52, 124, 54), f'<path d="{webs}" fill="#ffffff" fill-opacity="0.6"/>'
         f'<path d="{fan_of_spines}" fill="none" stroke="#ffffff" stroke-width="3" stroke-linecap="round"/>'
         f'<path d="{fan_of_spines}" fill="none" stroke="#5a1a18" stroke-opacity="0.8" stroke-width="3" stroke-dasharray="2 3"/>')
    down = (0, 0, 0, 1)
    fin("belly-fin", (-34, -2, 52, 24), "M16 -1C8 8 -10 16 -31 20C-26 10 -24 4 -22 -1Z", "M10 0L-4 11M2 0L-13 15M-6 0L-20 17M-14 0L-26 17", down)
    fin("side-fin", (-34, -14, 38, 30), "M2 -4C-10 -12 -24 -13 -31 -7C-33 2 -28 11 -20 14C-10 12 -2 6 2 3Z", "M-2 -1L-29 -6M-2 0L-30 1M-2 1L-26 9M-2 2L-19 12", back)
    save("side-quills", (-58, -30, 62, 72), '<path d="M0 0L-44 -20L-34 -8L-52 0L-36 8L-46 22L-26 20L-28 38L-10 20Z" fill="#ffffff" fill-opacity="0.62"/>'
         '<path d="M0 0L-52 -25M0 0L-55 -6M0 2L-53 13M0 3L-44 29M0 4L-29 39" fill="none" stroke="#ffffff" stroke-width="3" stroke-linecap="round"/>'
         '<path d="M0 0L-52 -25M0 0L-55 -6M0 2L-53 13M0 3L-44 29M0 4L-29 39" fill="none" stroke="#5a1a18" stroke-opacity="0.8" stroke-width="3" stroke-dasharray="2 3"/>')


def squiggles(colour, w):
    out = ""
    for i in range(6):
        y = -24 + i * 10
        pts = [(-60 + k * 9, y + (5 if k % 2 else -5) + 3 * math.sin(k + i)) for k in range(12)]
        out += line(pts, colour, w)
    return out


# id, name, length, height above and below the middle, half the tail's root, colours (back, side, belly), pattern;
# tail, back fin, their colours, and how large the fish is beside the others.
def fish(id, l, up, down, root, colours, pattern, tail, back, tint, scale=1.0, **more):
    return dict(id=id, l=l, up=up, down=down, root=root, colours=colours, pattern=pattern, tail=tail, back=back, tint=tint, scale=scale, **more)


W, K = "#fbfbf6", "#10131c"
FISH = [
    fish("clownfish", 98, 27, 25, 9, ("#e8560c", "#ff8420", "#ffa23c"),
         bar(20, 11, W, 9, edge=K, edge_w=2.5) + bar(-8, 13, W, 12, edge=K, edge_w=2.5) + bar(-41, 7, W, 3, edge=K, edge_w=2.5),
         "tail-round", "back-long", ("#ff8a28",), 0.78, iris="#f2a13a"),
    fish("blue-tang", 116, 31, 29, 7, ("#1238b8", "#1f62ee", "#3a86ff"),
         blob("M46 -20C20 -30 -20 -34 -62 -10L-62 8C-46 6 -40 0 -34 -6C-26 14 0 16 14 2C22 -6 26 -10 46 -12Z", "#0a1030") +
         blob("M-24 -8C-14 -16 4 -16 10 -8C6 4 -12 8 -24 -8Z", "#2a70f4"),
         "tail-fan", "back-long", ("#ffd92e", "#1c4fd8", "#1c4fd8", "#ffd92e"), 1.0),
    fish("yellow-tang", 104, 40, 38, 7, ("#f2b600", "#ffdc1c", "#ffe95c"), bar(-46, 4, "#ffffff", 1, h=5),
         "tail-fan", "back-sail", ("#ffdf2a",), 0.95, beak=8, ny=4, peak=2, scales=False, iris="#ffe98a"),
    fish("moorish-idol", 92, 41, 39, 6, ("#fdf6cf", "#fffbe6", "#ffe98a"),
         bar(18, 24, K, 6) + bar(33, 3, W, 5) + bar(-26, 20, K, 4) + bar(-40, 7, "#ffd52e", 2),
         "tail-fan", "back-plume", ("#1a1c26", "#fffbe8", "#20222c", "#fff3b0"), 1.05, beak=13, ny=4, peak=0, lips="#ff9d2e", scales=False),
    fish("emperor-angelfish", 126, 39, 37, 10, ("#1e3aa8", "#2b50cc", "#3b6ae0"),
         "".join(line([(-66, -34 + i * 9), (-20, -36 + i * 9), (24, -26 + i * 7.4)], "#ffd84a", 3.2) for i in range(9)) +
         bar(29, 15, "#0c1236", 8, edge="#7fc4ff", edge_w=2) + blob("M40 -40L70 -40L70 40L44 40Q52 0 40 -40Z", "#dfe9f2") +
         blob("M39 -16Q50 -20 64 -8L62 0Q48 -10 39 -4Z", "#0c1236"),
         "tail-round", "back-long", ("#ffb52a", "#3f7be6", "#2c4fc0", "#6fb2ff"), 1.1, eye_back=17, peak=4),
    fish("queen-angelfish", 124, 40, 37, 10, ("#1d86c8", "#3fb9d8", "#ffd63c"),
         blob("M70 -10C40 -4 30 10 34 40L70 40Z", "#ffd93c") + dots("#ffd93c", 2.6, 12, -60, 24) + dot(20, -34, 8, "#0d3a92") +
         line([(30, -18), (24, 2), (32, 26)], "#2456d8", 4),
         "tail-round", "back-sail", ("#ffd42a", "#38a5dc", "#ffc62e", "#ffdf5a"), 1.08, scales=False, lips="#2456d8"),
    fish("flame-angelfish", 98, 30, 28, 8, ("#e01f0c", "#ff4a12", "#ff7a22"),
         "".join(bar(x, w, "#190a12", 4) for x, w in ((14, 6), (0, 5), (-13, 5), (-26, 4))) + blob("M-32 -40L-60 -40L-60 40L-32 40Q-26 0 -32 -40Z", "#ff9a24"),
         "tail-round", "back-long", ("#ffa22a", "#ff3c10", "#3a2ad0", "#ff7a1c"), 0.82),
    fish("royal-gramma", 100, 21, 20, 8, ("#7a1fd0", "#a23cf0", "#c469ff"),
         blob("M4 -40C-4 -10 -14 10 -10 40L-70 40L-70 -40Z", "#ffce22") + dots("#ffce22", 2, 9, -10, 14, -20, 20) + dots("#a23cf0", 1.8, 9, -26, -10, -20, 20) +
         line([(50, -4), (32, -8), (20, -12)], "#ffce22", 2),
         "tail-fan", "back-long", ("#ffd22e", "#b04cf0", "#ffc21e", "#c77aff"), 0.78, eye=5.4, eye_back=15),
    fish("copperband", 92, 38, 36, 6, ("#f1ede0", "#fffdf4", "#ffffff"),
         "".join(bar(x, w, "#f5920c", 4, edge="#b85a06", edge_w=1) for x, w in ((27, 7), (9, 9), (-10, 9))) +
         bar(-31, 9, "#f5920c", 2) + bar(-43, 3, K, 1) + dot(-29, -24, 6.5, W) + dot(-29, -24, 5, K),
         "tail-round", "back-sail", ("#fff4dc", "#ffc562", "#ffb648", "#fff3d6"), 0.95, beak=20, ny=5, peak=-2),
    fish("raccoon-butterfly", 104, 38, 35, 7, ("#e79a08", "#ffc91c", "#ffe452"),
         "".join(line([(-58 + i * 12, -40), (-40 + i * 12, 0), (-18 + i * 12, 40)], "#c06a06", 2) for i in range(7)) +
         bar(33, 17, K, 6) + blob("M22 -40Q14 -28 6 -20L24 -22L36 -40Z", K) + bar(20, 5, W, 7),
         "tail-round", "back-long", ("#ffd636", "#ffc21c", "#ffc21c", "#ffe066"), 0.95, beak=6, ny=5, eye_back=18),
    fish("parrotfish", 140, 32, 31, 13, ("#0f9aa0", "#22c7bd", "#7ff0c4"),
         "".join(line([(-70, -20 + i * 13), (-20, -22 + i * 13), (34, -16 + i * 11)], "#ff7fb0", 3.4) for i in range(4)) +
         line([(70, -2), (54, 6), (34, 2)], "#ff6aa0", 4) + line([(66, -14), (52, -20), (36, -18)], "#ffa64a", 3.6),
         "tail-moon", "back-long", ("#2fd0c4", "#ff8fb8", "#ff9cbe", "#ffb24a"), 1.18, lips="#fff0d8", nose=0.75, eye=5.4, peak=14),
    fish("mandarin", 100, 22, 22, 9, ("#0e5fc8", "#1688e0", "#1fb4c8"), squiggles("#ff8a1e", 4.4) + dots("#38e0a8", 1.8, 14, 22, 50, -20, 20),
         "tail-round", "back-spiny", ("#ff8c26", "#2a8cf0", "#22b8d8", "#38a0f4"), 0.8, scales=False, iris="#ff5a2a", eye=6.6, eye_y=-10),
    fish("cardinalfish", 86, 24, 24, 6, ("#c4cbd8", "#e8edf4", "#ffffff"),
         "".join(bar(x, w, K, 4) for x, w in ((26, 6), (6, 9), (-22, 9))) + dots(W, 1.7, 9, -60, -4),
         "tail-lyre", "back-spiny", ("#40434f", "#3a3d49", "#3a3d49", "#6a6e7c"), 0.8, eye=7.4, eye_back=17),
    fish("sergeant-major", 104, 32, 30, 8, ("#e8d020", "#cfe4e0", "#ffffff"), "".join(bar(x, 8, "#141c34", 4) for x in (25, 7, -11, -28, -43)),
         "tail-fork", "back-long", ("#b9c8d2", "#cfd48a", "#b9c8d2", "#d5dfe6"), 0.88),
    fish("clown-triggerfish", 124, 33, 34, 9, ("#0c0e18", "#1b1f30", "#141826"),
         "".join(dot(x, y, r, W) for x, y, r in ((-44, 12, 6), (-27, 22, 8), (-28, 5, 6.5), (-8, 14, 8.5), (-10, 31, 6.5), (11, 25, 8), (12, 8, 6), (29, 18, 6.5))) +
         blob("M-26 -40Q-4 -10 20 -40Z", "#ffd23a") + dots("#1b1f30", 2, 9, -20, 16, -36, -24) + line([(46, -16), (43, -10), (44, -2)], "#ffd23a", 3),
         "tail-round", "back-spiny", ("#ffe07a", "#e8ecf4", "#e8ecf4", "#ffd85a"), 1.08, lips="#ff9a1c", scales=False, eye=5, eye_back=30, eye_y=-13, peak=2),
    fish("boxfish", 88, 30, 30, 7, ("#f0b400", "#ffd91e", "#fff06a"), dots("#14161e", 2.7, 14, -44, 30, -28, 30),
         "tail-round", "back-long", ("#ffc61e", "#ffd83a", "#ffd83a", "#ffe46a"), 0.8, scales=False, nose=0.9, eye=7.4, lips="#ffb0a0"),
    fish("chromis", 92, 24, 23, 6, ("#1ea68c", "#58dcb8", "#c4ffe6"), line([(-50, -6), (0, -10), (40, -5)], "#e8fff4", 2),
         "tail-fork", "back-long", ("#7ae6c8", "#4ccfae", "#7ae6c8", "#b8ffe6"), 0.75),
    fish("anthias", 106, 24, 23, 7, ("#f0486a", "#ff7a6a", "#ffb48a"), line([(52, -4), (30, 4), (12, 8)], "#c23ae0", 3) + dots("#ffd64a", 1.6, 11, -50, 20, -20, 20),
         "tail-lyre", "back-spiny", ("#ff7a8a", "#e85ad0", "#ff8a7a", "#ffa88a"), 0.85, iris="#b46af0"),
    fish("powder-blue-tang", 114, 36, 33, 7, ("#4a92ea", "#74baff", "#a4d6ff"),
         blob("M36 -44C28 -20 30 14 34 44L70 44L70 -44Z", "#0c1224") + blob("M70 9C56 6 44 12 32 20L40 44L70 44Z", W) + bar(-52, 7, "#ffe23a", 1, h=12),
         "tail-moon", "back-long", ("#e8f2fa", "#ffe02e", "#f4faff", "#ffe02e"), 1.0),
    fish("lionfish", 112, 27, 28, 8, ("#a8281c", "#d8482c", "#f4b48c"),
         "".join(bar(x, w, "#fff2e0", 3) for x, w in ((36, 3), (28, 3), (17, 4), (8, 2.4), (-2, 4), (-11, 2.4), (-20, 4), (-29, 2.4), (-38, 4), (-48, 3))),
         "tail-round", "back-quills", ("#ffd8b8", "#e8603c", "#f4b08c", "#e8704a"), 1.05, scales=False, side="side-quills"),
    fish("bicolour-angelfish", 108, 32, 31, 9, ("#f4b800", "#ffd824", "#ffe75a"),
         blob("M12 -44Q2 0 12 44L-42 44Q-34 0 -42 -44Z", "#1a2fae") + blob("M12 -44Q2 0 12 44L4 44Q-6 0 4 -44Z", "#3452dc") +
         blob("M30 -40L46 -40Q42 -22 44 -13L34 -13Q36 -24 30 -40Z", "#1a2fae"),
         "tail-round", "back-long", ("#ffdc30", "#2844cc", "#2844cc", "#ffe25c"), 0.9, scales=False),
    fish("foxface", 112, 31, 30, 7, ("#f0ac00", "#ffcf14", "#ffe04e"),
         blob("M24 -44Q12 -4 22 44L70 44L70 -44Z", "#fdfbf2") + blob("M70 -1L30 -40L14 -40Q30 -20 44 0L62 6Z", "#17131a") +
         blob("M22 44Q12 10 18 2Q34 10 40 44Z", "#17131a") + dot(-20, -9, 7, "#3a2410", 5.5, 0.8),
         "tail-fan", "back-spiny", ("#ffd020", "#f6b80c", "#ffd84a", "#fff0b0"), 0.95, beak=7, ny=4, scales=False, eye_back=20),
    fish("coral-grouper", 132, 32, 31, 12, ("#b81c14", "#e63a22", "#ff7a50"),
         "".join(bar(x, 13, "#8e120e", 3) for x in (-46, -14, 18)).replace("/>", ' fill-opacity="0.3"/>') + dots("#0d3f86", 2.6, 13, -64, 56, -30, 28) + dots("#8fe0ff", 1.5, 13, -64, 56, -30, 28),
         "tail-round", "back-spiny", ("#d42c1c", "#c4261a", "#e2482c", "#f06a44"), 1.12, lips="#ff9a78", nose=0.7, eye=5.6, eye_back=24, eye_y=-10, peak=10, scales=False),
    fish("six-line-wrasse", 104, 19, 18, 8, ("#7a2cc0", "#a63ed8", "#d676e8"),
         "".join(line([(-66, -15 + i * 5.6), (-10, -17 + i * 6.2), (34, -11 + i * 4)], "#ff9424", 2.6) for i in range(6)) +
         line([(52, -9), (34, -6), (16, -6)], "#ffe0a0", 1.8) + dot(-44, 0, 4.4, "#1a0c2a"),
         "tail-fan", "back-long", ("#58d08c", "#c860d8", "#c860d8", "#e6a0f0"), 0.74, scales=False, iris="#ff5a3c", eye=5, eye_back=16, nose=0.4),
    fish("spotted-puffer", 92, 32, 35, 8, ("#3c4a78", "#c8b888", "#fff8e4"),
         dots("#28345c", 3.2, 13, -44, 26, -32, 2) + dots("#5a6a9c", 1.4, 9, -44, 30, 4, 14) + line([(40, 12), (24, 20), (4, 22)], "#ffffff", 2),
         "tail-round", "back-long", ("#d8c078", "#c8b070", "#e4d090", "#efe0a8"), 0.84, scales=False, nose=0.95, eye=8, eye_y=-11, eye_back=20, iris="#4ed0a0", lips="#f0c8a0"),
]


def edge_at(f, x, height):
    """How far the body reaches from the middle at x, behind its highest point: see outline()."""
    x0, px = -f["l"] / 2, f.get("peak", 8)
    if x >= px:
        return height
    low, high = 0.0, 1.0
    for _ in range(30):
        t = (low + high) / 2
        u = 1 - t
        across = u ** 3 * px + 3 * u * u * t * (px + x0) / 2 + 3 * u * t * t * (x0 + 0.3 * (px - x0)) + t ** 3 * x0
        low, high = (t, high) if across > x else (low, t)
    u = 1 - low
    return (u ** 3 + 3 * u * u * low) * height + (3 * u * low * low + low ** 3) * f["root"]


def seat(f, x, front, back, height):
    """Where a fin sits along the body's edge, and its angle, so its foot follows the edge."""
    a, b = edge_at(f, x + front, height), edge_at(f, x - back, height)
    slope = (a - b) / (front + back)
    return b + slope * back, math.degrees(math.atan(slope))


def fish_parts(f):
    tints = f["tint"]
    tail, back, below, side = (tints * 4)[:4] if len(tints) == 1 else tints
    x0, px = -f["l"] / 2, f.get("peak", 8)
    grow = max(0.75, min(1.25, f["l"] / 105))
    tall = f["up"] + f["down"]
    back_y, back_angle = seat(f, px - 12, 20 * grow, 32 * grow, f["up"])
    below_y, below_angle = seat(f, px - 28, 8 * grow, 20 * grow, f["down"])

    def at(x, y):
        return [round(x * f["scale"] * FINE, 1), round(y * f["scale"] * FINE, 1)]

    def s(x):
        return round(x * f["scale"], 3)
    return [
        {"picture": f["tail"], "at": at(x0 + 4, 0), "scale": s(max(0.7, min(1.15, tall / 58))), "tint": tail,
         "animations": [{"type": "flicker", "rate": 0.9, "depth": 0.3}, {"type": "flap", "rate": 0.9, "depth": 0.05, "waves": 0.6, "phase": 0.25}]},
        {"picture": f["back"], "at": at(px - 12, 7 - back_y), "angle": round(-back_angle, 1), "scale": s(grow), "tint": back,
         "animations": [{"type": "bend", "rate": 0.55, "depth": 0.13, "waves": 0.4}]},
        {"picture": "belly-fin", "at": at(px - 28, below_y - 4), "angle": round(0.6 * below_angle, 1), "scale": s(grow), "tint": below,
         "animations": [{"type": "bend", "rate": 0.55, "depth": 0.16, "waves": 0.4, "phase": 0.5}]},
        {"picture": f["id"], "scale": s(1)},
        {"picture": f.get("side", "side-fin"), "at": at(f["l"] / 2 - f.get("eye_back", 19) - 17, 7), "scale": s(0.8), "tint": side,
         "animations": [{"type": "flicker", "rate": 1.1, "depth": 0.4, "phase": 0.3}, {"type": "flap", "rate": 1.1, "depth": 0.12, "waves": 0.3}]},
    ]


# The sand, what lies on it, and the water.

def soft(name, box, stops, shape="ellipse"):
    x, y, w, h = box
    grad = "".join(f'<stop offset="{o}" stop-color="{c}" stop-opacity="{a}"/>' for o, c, a in stops)
    save(name, box, f'<ellipse cx="{n(x + w / 2)}" cy="{n(y + h / 2)}" rx="{n(w / 2)}" ry="{n(h / 2)}" fill="url(#g)"/>', f'<radialGradient id="g">{grad}</radialGradient>')


PEBBLES = ["#e9dcc0", "#d9c39a", "#c9a877", "#f6efe0", "#b98f6a", "#c77f5e", "#a8a59c", "#7f8790", "#d8b0a0", "#93765c", "#8fa39a", "#b7a6c4", "#5f6670", "#e8c98a"]


def pebbles(name, count, small, large):
    out = []
    for _ in range(count):
        a, r = rnd.uniform(0, 2 * math.pi), math.sqrt(rnd.random())
        out.append((22 * r * math.sin(a), 82 * r * math.cos(a)))
    text = ""
    for y, x in sorted(out):
        w = rnd.uniform(small, large)
        h = w * rnd.uniform(0.5, 0.68)
        colour = rnd.choice(PEBBLES)
        text += (dot(x + 0.8, y + h * 0.35, w * 1.06, "#2a2018", h, 0.45) + dot(x, y, w, colour, h) +
                 dot(x - w * 0.22, y - h * 0.32, w * 0.5, "#ffffff", h * 0.36, 0.35))
    save(name, (-94, -30, 188, 60), text)


def caustics():
    """A net of light, as sun through ripples makes: cells that share their corners, with soft bright lines between."""
    corners = {}

    def corner(x, y):
        key = (round(x), round(y))
        if key not in corners:
            corners[key] = (x + rnd.uniform(-11, 11), y + rnd.uniform(-8, 8))
        return corners[key]
    out = ""
    for row in range(-5, 6):
        for col in range(-6, 7):
            x, y = 38 * (col + (0.5 if row % 2 else 0)), 25 * row
            pts = [corner(x + dx, y + dy) for dx, dy in ((0, -16.7), (19, -8.3), (19, 8.3), (0, 16.7), (-19, 8.3), (-19, -8.3))]
            if any(abs(u) > 154 or abs(v) > 109 for u, v in pts):
                continue
            d = ""
            for k in range(6):
                (ax, ay), (bx, by), (cx, cy) = pts[k - 1], pts[k], pts[(k + 1) % 6]
                d += (f"{'L' if d else 'M'}{n(bx + 0.4 * (ax - bx))} {n(by + 0.4 * (ay - by))}Q{n(bx)} {n(by)} "
                      f"{n(bx + 0.4 * (cx - bx))} {n(by + 0.4 * (cy - by))}")
            near = max(0.0, 1 - math.hypot(x / 160, y / 115))
            for w, o in ((8, 0.10), (4, 0.2), (1.6, 0.4)):
                out += f'<path d="{d}Z" fill="none" stroke="#ffffff" stroke-width="{w}" stroke-opacity="{o * min(1, 1.5 * near):.2f}"/>'
    save("light-net", (-160, -115, 320, 230), out)


def ray():
    defs = ('<linearGradient id="a" x1="0" y1="0" x2="1" y2="0"><stop offset="0" stop-color="#fff" stop-opacity="0"/><stop offset="0.5" stop-color="#fff" stop-opacity="VV"/>'
            '<stop offset="1" stop-color="#fff" stop-opacity="0"/></linearGradient>').replace("#fff", "#ffffff")
    # Faded down its length in steps, as a gradient can only run one way.
    strips, all_defs = "", ""
    for i in range(20):
        t = (i + 0.5) / 20
        o = math.sin(math.pi * min(1, t * 4) / 2) * (1 - t) ** 1.3
        all_defs += defs.replace('id="a"', f'id="a{i}"').replace("VV", f"{o:.3f}")
        strips += f'<rect x="-20" y="{-100 + i * 10}" width="40" height="10" fill="url(#a{i})"/>'
    save("light-ray", (-20, -100, 40, 200), strips, all_defs)


def shadow(rx, ry, y):
    return f'<ellipse cx="3" cy="{y}" rx="{rx}" ry="{ry}" fill="#1c1410" fill-opacity="0.4"/>'


def starfish():
    pts = []
    for k in range(10):
        a = math.radians(-84 + 36 * k)
        r = 50 if k % 2 == 0 else 19
        pts.append((r * math.cos(a), 0.6 * r * math.sin(a)))
    d = ""
    for k in range(0, 10, 2):
        (tx, ty), (ix, iy), (px, py) = pts[k], pts[(k + 1) % 10], pts[k - 1]
        ux, uy = -ty * 0.16 / 0.6, tx * 0.16 * 0.6
        d += (f"M{n(px)} {n(py)}" if k == 0 else "") + f"Q{n(tx * 0.62 - ux * 0.7)} {n(ty * 0.62 - uy * 0.7)} {n(tx - ux * 0.55)} {n(ty - uy * 0.55)}"
        d += f"Q{n(tx * 1.08)} {n(ty * 1.08)} {n(tx + ux * 0.55)} {n(ty + uy * 0.55)}Q{n(tx * 0.62 + ux * 0.7)} {n(ty * 0.62 + uy * 0.7)} {n(ix)} {n(iy)}"
    d += "Z"
    bumps = ""
    for k in range(0, 10, 2):
        tx, ty = pts[k]
        for j in range(1, 8):
            bumps += dot(tx * j / 8.2, ty * j / 8.2, 2.5 - j * 0.17, "#ffe2b0", 1.9 - j * 0.13)
            if j < 6:
                for side in (-1, 1):
                    q = side * (0.13 - j * 0.012)
                    bumps += dot(tx * j / 8.2 - ty / 0.6 * q, ty * j / 8.2 + tx * 0.6 * q, 1.5, "#ffc890", 1.1, 0.85)
    save("starfish", (-56, -36, 114, 78), f'<g transform="translate(3 6)"><path d="{d}" fill="#1c1410" fill-opacity="0.42"/></g><g transform="translate(0 3)"><path d="{d}" fill="#a8341a"/></g>'
         f'<path d="{d}" fill="url(#g)" stroke="#8a2814" stroke-width="1"/>' + bumps + dot(0, 0, 3, "#fff0d0", 2.2),
         '<radialGradient id="g"><stop offset="0" stop-color="#ffa04e"/><stop offset="0.6" stop-color="#f2683a"/><stop offset="1" stop-color="#dc4c2a"/></radialGradient>')


def sand_dollar():
    petals = ""
    for k in range(5):
        a = math.radians(-90 + 72 * k)
        c, s = math.cos(a), math.sin(a)
        def p(r, q):
            return f"{n(r * c - q * s)} {n(0.62 * (r * s + q * c))}"
        petals += f'<path d="M{p(3, 0)}Q{p(13, 8)} {p(23, 0)}Q{p(13, -8)} {p(3, 0)}Z" fill="#d8c6a2" stroke="#9c8762" stroke-width="1.3"/>'
        petals += "".join(f'<path d="M{p(r, 3.2)}L{p(r, -3.2)}" fill="none" stroke="#9c8762" stroke-opacity="0.7" stroke-width="0.8"/>' for r in (8, 11, 14, 17))
    rim = "".join(dot(33 * math.cos(math.radians(a)), 0.62 * 33 * math.sin(math.radians(a)), 1.1, "#a8946e", 0.8) for a in range(0, 360, 12))
    save("sand-dollar", (-46, -30, 96, 66), shadow(41, 25, 7) + dot(0, 3.5, 40, "#a8946c", 25) + '<ellipse cx="0" cy="0" rx="40" ry="25" fill="url(#g)"/>' + rim + petals + dot(0, 0, 2.6, "#8a7650", 1.8),
         '<radialGradient id="g" cx="0.42" cy="0.36" r="0.7"><stop offset="0" stop-color="#fffaec"/><stop offset="0.7" stop-color="#eadcbc"/><stop offset="1" stop-color="#cdb98e"/></radialGradient>')


def crab():
    legs = ""
    for side in (-1, 1):
        for k, (kx, ky, fx, fy) in enumerate(((52, -10, 66, 14), (55, 0, 68, 23), (50, 9, 60, 30), (41, 15, 48, 34))):
            d = f"M{side * (24 - k * 2)} {4 + k * 3}L{side * kx} {ky}L{side * fx} {fy}"
            legs += (f'<path d="{d}" fill="none" stroke="#7a1c10" stroke-width="7.4" stroke-linecap="round" stroke-linejoin="round"/>'
                     f'<path d="{d}" fill="none" stroke="#dc4a26" stroke-width="5" stroke-linecap="round" stroke-linejoin="round"/>')
    eyes = "".join(f'<path d="M{s * 9} -16L{s * 11} -28" fill="none" stroke="#a8301a" stroke-width="3.6" stroke-linecap="round"/>' + dot(s * 11, -30, 5, "#fff6e8") + dot(s * 10.4, -30, 2.8, "#0c0e16") +
                   dot(s * 10.4 + 1, -31.2, 0.9, "#ffffff") for s in (-1, 1))
    shell = "M-36 0C-37 -14 -20 -21 0 -21C20 -21 37 -14 36 0C34 14 18 21 0 21C-18 21 -34 14 -36 0Z"
    spots = "".join(dot(x, y, r, "#ffb07a", r * 0.7, 0.75) for x, y, r in ((-18, -9, 3), (-8, -13, 2.2), (6, -12, 2.6), (18, -8, 3), (-24, 0, 2), (24, 1, 2.2), (0, -5, 2.2)))
    mouth = '<path d="M-9 10Q0 15 9 10" fill="none" stroke="#6a1810" stroke-width="2" stroke-linecap="round"/>'
    save("crab", (-74, -42, 148, 84), shadow(60, 11, 28) + legs + eyes + f'<path d="{shell}" fill="url(#g)" stroke="#7a1c10" stroke-width="1.8"/>' + spots + mouth,
         '<linearGradient id="g" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ff7a42"/><stop offset="0.6" stop-color="#e44e28"/><stop offset="1" stop-color="#b8341a"/></linearGradient>')
    # The right claw, about its elbow; the left one is another picture, as parts are not mirrored.
    for name, s in (("crab-claw-right", 1), ("crab-claw-left", -1)):
        arm = f"M0 0L{s * 14} -10"
        claw = f"M{s * 10} -8C{s * 4} -24 {s * 14} -40 {s * 30} -41C{s * 25} -34 {s * 24} -29 {s * 25} -24C{s * 29} -28 {s * 34} -31 {s * 38} -31C{s * 38} -16 {s * 26} -4 {s * 10} -8Z"
        save(name, (-6 if s > 0 else -42, -44, 48, 50),
             f'<path d="{arm}" fill="none" stroke="#7a1c10" stroke-width="10" stroke-linecap="round"/><path d="{arm}" fill="none" stroke="#dc4a26" stroke-width="7.4" stroke-linecap="round"/>'
             f'<path d="{claw}" fill="#f25c30" stroke="#7a1c10" stroke-width="1.8" stroke-linejoin="round"/>' + dot(s * 17, -22, 3.4, "#ffb07a", 5, 0.6))


# The diver, facing right, about the middle: the hips are at (-15, 0). The arm hangs from the shoulder at y = 0 and the leg
# reaches back from the hip and the knee at x = 0, so that each can move by itself.

SUIT, SEAM, TRIM = "#1d2638", "#0a0f1a", "#19b7c9"


def limb(points, w, colour):
    d = f"M{n(points[0][0])} {n(points[0][1])}" + "".join(f"L{n(x)} {n(y)}" for x, y in points[1:])
    return (f'<path d="{d}" fill="none" stroke="{SEAM}" stroke-width="{n(w + 2)}" stroke-linecap="round" stroke-linejoin="round"/>'
            f'<path d="{d}" fill="none" stroke="{colour}" stroke-width="{n(w)}" stroke-linecap="round" stroke-linejoin="round"/>')


def diver():
    # The thigh, from the hip at (0, 0) back to the knee, and the lower leg with its fin, from the knee at (0, 0).
    save("diver-thigh", (-58, -14, 74, 32), limb([(4, 0), (-44, 3)], 18, SUIT) + line([(2, -3), (-20, -1.5), (-42, 0)], "#40506e", 3))
    blade = "M-32 -7C-48 -10 -74 -13 -90 -11C-94 -4 -94 5 -89 12C-72 11 -48 8 -32 6Z"
    save("diver-shin", (-96, -18, 108, 36),
         limb([(0, 0), (-34, 0)], 14, SUIT) + line([(-4, -3), (-18, -2.6), (-30, -2)], "#40506e", 2.6) +
         f'<path d="{blade}" fill="url(#f)" stroke="#7a5200" stroke-width="1.6" stroke-linejoin="round"/>'
         '<path d="M-40 -4L-86 -7M-40 0L-88 0M-40 3L-85 7" fill="none" stroke="#8a5c00" stroke-opacity="0.7" stroke-width="1.6" stroke-linecap="round"/>' +
         limb([(-26, 0), (-40, 0)], 13, "#e8a40c") + line([(-14, -6.5), (-15, 0), (-14, 6.5)], TRIM, 3),
         '<linearGradient id="f" x1="0" y1="0" x2="1" y2="0"><stop offset="0" stop-color="#ffe24a"/><stop offset="1" stop-color="#f0a80e"/></linearGradient>')
    # Arm, with a watch and a glove.
    save("diver-arm", (-12, -10, 66, 50),
         limb([(0, 0), (9, 25)], 14, SUIT) + limb([(9, 25), (36, 27)], 11, SUIT) + line([(-2, 2), (3, 14), (6, 23)], "#40506e", 2.6) +
         line([(27, 21), (28, 27), (27, 33)], "#f2f5fa", 4) + limb([(38, 27), (45, 25)], 10, "#33415c") + limb([(40, 23), (47, 19)], 4, "#33415c"))
    # Tank, body and vest.
    torso = "M-24 -11C-6 -17 30 -21 52 -18C66 -16 72 -8 68 2C62 13 34 17 6 15C-10 14 -22 12 -26 7C-30 0 -30 -6 -24 -11Z"
    vest = "M4 -18C22 -21 42 -20 55 -17C64 -12 66 -4 62 5C52 14 30 17 8 15C2 6 1 -8 4 -18Z"
    tank = ('<rect x="-20" y="-41" width="76" height="22" rx="10.5" fill="url(#t)" stroke="#7a5200" stroke-width="1.6"/>'
            '<path d="M-6 -41V-19M36 -41V-19" fill="none" stroke="#1a2030" stroke-width="4"/>'
            '<rect x="55" y="-34" width="9" height="8" rx="2" fill="#aeb8c6" stroke="#3c4658" stroke-width="1.4"/><rect x="60" y="-39" width="6" height="7" rx="2" fill="#252c3a"/>')
    save("diver", (-34, -46, 110, 66),
         tank + f'<path d="{torso}" fill="{SUIT}" stroke="{SEAM}" stroke-width="1.6"/>' + line([(-20, 3), (-8, 7), (4, 8)], TRIM, 3) +
         f'<path d="{vest}" fill="url(#v)" stroke="#5a1408" stroke-width="1.6"/>' + line([(20, -19), (16, 0), (22, 15)], "#5a1408", 3) + line([(48, -18), (43, -4), (47, 12)], "#5a1408", 3) +
         '<rect x="24" y="1" width="15" height="10" rx="2.5" fill="#a82a12" stroke="#5a1408" stroke-width="1.2"/>' + line([(8, -13), (30, -16), (54, -13)], "#ffb48a", 2.4),
         '<linearGradient id="t" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fff0a0"/><stop offset="0.35" stop-color="#ffd21e"/><stop offset="1" stop-color="#b87a04"/></linearGradient>'
         '<linearGradient id="v" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ff7440"/><stop offset="1" stop-color="#b8300f"/></linearGradient>')
    # The head, upright on its neck, whose foot is at (0, 0): hood, face, mask, regulator, and the hose from the tank.
    hood = "M26 -45C10 -48 0 -38 1 -25C2 -15 6 -8 13 -4C19 -1 25 -1 30 -4C24 -9 22 -16 23 -24C24 -33 27 -39 33 -42C31 -44 29 -45 26 -45Z"
    face = "M33 -42C37 -39 38 -35 38 -31L42 -20C42 -18 40 -17 38 -16L39 -10C38 -5 34 -3 30 -4C24 -9 22 -16 23 -24C24 -33 27 -39 33 -42Z"
    glass = "M27 -37C32 -39 39 -38 41 -35C44 -30 46 -24 45 -19C42 -16 37 -17 35 -20C32 -22 28 -22 27 -25C26 -29 26 -33 27 -37Z"
    hose = "M-6 -21C-12 -8 2 7 20 8C34 9 44 4 46 -5"
    save("diver-head", (-16, -50, 74, 66), '<g transform="scale(0.88)">' + limb([(-6, 4), (12, -14)], 18, SUIT) + line([(-7, -4), (0, -11), (4, -16)], "#40506e", 2.4) +
         f'<path d="{hose}" fill="none" stroke="#05080e" stroke-width="5" stroke-linecap="round"/><path d="{hose}" fill="none" stroke="#3a465c" stroke-width="2.2" stroke-linecap="round"/>'
         f'<path d="{hood}" fill="{SUIT}" stroke="{SEAM}" stroke-width="1.8" stroke-linejoin="round"/><path d="{face}" fill="#eab88f" stroke="#6b4326" stroke-width="1.2" stroke-linejoin="round"/>' +
         line([(8, -38), (15, -43), (25, -42)], "#40506e", 2.6) +
         '<path d="M2 -27L27 -31" fill="none" stroke="#ff6a1e" stroke-width="4.6"/>'
         f'<path d="{glass}" fill="url(#m)" stroke="#ff6a1e" stroke-width="3.2" stroke-linejoin="round"/>' +
         dot(37.4, -29, 3.2, "#ffffff", 3.8) + dot(38.8, -28.8, 1.7, "#1a2030", 2.3) + line([(33, -34.6), (37, -35.4), (40, -33.6)], "#4a2c18", 1.6) +
         line([(30, -35), (29.4, -31), (30, -27)], "#ffffff", 1.6) +
         limb([(38, -11), (44, -10)], 5, "#33415c") + dot(47, -9.5, 7.4, "#0a0f1a", 8) + dot(47.8, -9.5, 5.4, "#8e9bb0", 6) + dot(48.6, -10, 2.6, "#dfe6f0", 3) + '</g>',
         '<linearGradient id="m" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#d6f6ff"/><stop offset="1" stop-color="#6cc0de"/></linearGradient>')
    save("bubble", (-12, -12, 24, 24), '<circle cx="0" cy="0" r="10" fill="url(#b)" stroke="#e8fbff" stroke-opacity="0.85" stroke-width="1.4"/>'
         '<path d="M-6 -3C-5 -6 -3 -7 0 -7.4" fill="none" stroke="#ffffff" stroke-width="2.2" stroke-linecap="round"/>' + dot(4, 4.6, 1.5, "#ffffff", opacity=0.7),
         '<radialGradient id="b"><stop offset="0" stop-color="#bff2ff" stop-opacity="0.1"/><stop offset="0.7" stop-color="#bff2ff" stop-opacity="0.22"/><stop offset="1" stop-color="#e6fbff" stop-opacity="0.6"/></radialGradient>')


DIVER_SIZE, DIVER_SPEED = 0.21, 0.105  # in screen heights, and a second: the fastest fish does 0.085


def diver_group():
    """One diver, now and then. About 13 breaths a minute, and the bubbles of each go straight up from where it was let out."""
    big, units = 1.15, 160 * FINE
    height = units / DIVER_SIZE  # of the screen, in drawing units

    tilt = -11  # the head end up

    def at(x, y, ahead=0, above=0):
        """A place on the level body, once that is tilted, and from there straight ahead and above."""
        c, s = math.cos(math.radians(tilt)), math.sin(math.radians(tilt))
        return [round((x * c - y * s + ahead) * big * FINE, 1), round((x * s + y * c - above) * big * FINE, 1)]

    def leg(y, turned, phase, **more):
        """The lower leg turns about the knee, and its fin trails a little behind. The thigh, over it, holds still."""
        a = math.radians(turned)
        knee = (-17 - 44 * math.cos(a) - 3 * math.sin(a), y - 44 * math.sin(a) + 3 * math.cos(a))
        kick = 0.4  # a second
        return [{"picture": "diver-shin", "at": at(*knee), "angle": 7 + tilt, "scale": big, **more,
                 "animations": [{"type": "swing", "rate": kick, "degrees": 15, "phase": phase},
                                {"type": "flap", "rate": kick, "depth": 0.07, "waves": 0.2, "phase": round((phase + 0.8) % 1, 2)}]},
                {"picture": "diver-thigh", "at": at(-17, y), "angle": turned + tilt, "scale": big, **more}]

    def bubbles(count, rise, scale, phase):
        life = 5.0
        return {"picture": "bubble", "at": at(64, -11, 42, 10),
                "trail": {"count": count, "rate": round(count / life, 3), "from": [0, 0], "to": [round(-DIVER_SPEED * life * height), round(-rise * life * height)],
                          "scale": scale, "opacity": [0.95, 0.7], "phase": phase, "bursts": {"every": 4.6, "lasts": 1.9}, "wobble": 7 * FINE, "vary": 0.5}}
    return {"count": 1, "low": 0, "size": DIVER_SIZE, "units": units, "band": [0.28, 0.5],
            "motion": {"type": "cross", "speed": DIVER_SPEED, "angle": [-1.5, 1.5], "both_ways": True, "rest": [60, 180]},
            "animations": [{"type": "bob", "rate": 0.09, "height": 0.022}],
            "parts": [*leg(-3, 3, 0.5, tint="#a8b0c0"), *leg(4, -3, 0), {"picture": "diver-head", "at": at(64, -11), "scale": big}, {"picture": "diver", "scale": big, "angle": tilt},
                      {"picture": "diver-arm", "at": at(50, -3), "scale": big, "angle": tilt, "animations": [{"type": "bend", "rate": 0.2, "depth": 0.06, "waves": 0.2}]},
                      bubbles(16, 0.16, [0.5, 1.7], 0), bubbles(16, 0.145, [0.4, 1.2], 0.4), bubbles(16, 0.135, [0.25, 0.8], 0.7), bubbles(16, 0.15, [0.15, 0.5], 0.2)]}


def scene():
    pictures = ["water-patch", "light-net", "light-ray", "sand-mound", "pebbles-a", "pebbles-b", "pebbles-c",
                "crab", "crab-claw-left", "crab-claw-right", "starfish", "sand-dollar"]
    soft_ones = {"water-patch", "light-net", "light-ray", "sand-mound"}
    fin_names = []
    for f in FISH:
        for p in fish_parts(f):
            if p["picture"] != f["id"] and p["picture"] not in fin_names:
                fin_names.append(p["picture"])
    pictures += sorted(fin_names) + [f["id"] for f in FISH] + ["diver-thigh", "diver-shin", "diver-head", "diver", "diver-arm", "bubble"]
    lying = {"type": "ground", "from": 0.875, "to": 0.985}
    return {
        "format": 4,
        "id": "aquarium",
        "name": "Aquarium",
        "description": "Twenty-five kinds of tropical fish over a pebbly sea floor with crabs, starfish and sand dollars, and now and then a scuba diver. The floor slides slowly from side to side.",
        "sky": ["#2aa3d0", "#083a68"],
        "ground": {"horizon": 0.755, "pan": 0.25, "pan_period": 100},
        "pictures": [{"id": p, "file": f"{p}.svg", **({"soft": True} if p in soft_ones else {})} for p in pictures],
        "speed": {"min": 0.25, "max": 3},
        "density": False,
        "options": [{"key": "fish", "label": "Fish", "min": 5, "max": 50, "step": 1, "default": 10}],
        "groups": [
            {"parts": [{"picture": "water-patch", "scale": 2}], "count": 10, "size": [0.3, 0.5], "opacity": [0.35, 0.6], "tint": ["#06406f", "#4fd0e6"], "band": [0, 0.8],
             "motion": {"type": "drift", "speed": [0.012, 0.035], "angle": [-12, 12], "both_ways": True},
             "animations": [{"type": "fade", "rate": [0.02, 0.05], "depth": 0.5}]},
            {"parts": [{"picture": "light-net", "scale": [2, 1]}], "count": 5, "size": [0.35, 0.5], "opacity": [0.1, 0.17], "tint": "#a8f0ff", "additive": True, "band": [0, 0.35],
             "motion": {"type": "drift", "speed": [0.01, 0.025], "angle": [-4, 4], "both_ways": True},
             "animations": [{"type": "fade", "rate": [0.05, 0.11], "depth": 0.8}, {"type": "pulse", "rate": [0.03, 0.06], "depth": 0.08}]},
            {"parts": [{"picture": "light-ray", "scale": [2.6, 2], "angle": 16}], "count": 9, "size": [0.36, 0.48], "opacity": [0.14, 0.3], "tint": "#c4f4ff", "additive": True, "band": [0.28, 0.34],
             "motion": {"type": "drift", "speed": [0.006, 0.02], "angle": 0},
             "animations": [{"type": "fade", "rate": [0.04, 0.1], "depth": 0.85}]},
            {"picture": "sand-mound", "count": 150, "count_by": "area", "max_count": 330, "low": 330, "size": [0.12, 0.17], "tint": ["#b99a6c", "#e6d0a2"], "light": [0.42, 1],
             "motion": {"type": "ground", "from": 0.805, "to": 1.06}},
            {"variants": [{"id": x, "parts": [{"picture": f"pebbles-{x}"}]} for x in "abc"], "count": 420, "count_by": "area", "max_count": 900, "low": 900,
             "size": [0.055, 0.075], "tint": ["#c8bfb4", "#ffffff"], "light": [0.42, 1], "motion": {"type": "ground", "from": 0.806, "to": 1.05}},
            {"parts": [{"picture": "light-net", "scale": [1.6, 0.42]}], "count": 16, "size": [0.3, 0.42], "opacity": [0.14, 0.26], "tint": "#d8fbff", "additive": True, "low": 0,
             "motion": {"type": "ground", "from": 0.83, "to": 1.02},
             "animations": [{"type": "fade", "rate": [0.07, 0.16], "depth": 0.9}]},
            {"count": 8, "low": 8, "size": [0.09, 0.115], "units": 84 * FINE, "light": [0.75, 1], "motion": lying,
             "lineup": ["crab", "sand-dollar", "sand-dollar", "starfish", "starfish", "starfish", "crab", "crab"],  # so that each kind is spread out
             "variants": [
                 {"id": "crab", "parts": [
                     {"picture": "crab"},
                     {"picture": "crab-claw-left", "at": [-32 * FINE, -5 * FINE], "animations": [{"type": "bend", "rate": 0.13, "depth": 0.08, "waves": 0.2}]},
                     {"picture": "crab-claw-right", "at": [32 * FINE, -5 * FINE], "animations": [{"type": "bend", "rate": 0.13, "depth": 0.08, "waves": 0.2, "phase": 0.4}]}]},
                 {"id": "starfish", "parts": [{"picture": "starfish", "scale": 0.8}]},
                 {"id": "sand-dollar", "parts": [{"picture": "sand-dollar", "scale": 0.72}]}]},
            {"parts": [{"picture": "water-patch", "scale": [5, 1]}], "count": 9, "size": [0.12, 0.18], "opacity": [0.3, 0.5], "tint": ["#0d5688", "#1b79a8"], "band": [0.77, 0.82],
             "motion": {"type": "drift", "speed": [0.01, 0.03], "angle": 0, "both_ways": True}},
            {"count": "$fish", "low": 6, "size": [0.14, 0.21], "units": 160 * FINE, "depth": [0.55, 1], "spread": "even", "light": [0.6, 1], "band": [0.07, 0.76],
             "motion": {"type": "cross", "speed": [0.035, 0.085], "angle": [-3, 3], "both_ways": True},
             "animations": [{"type": "bob", "rate": [0.06, 0.14], "height": [0.004, 0.012]}],
             "lineup": "shuffle",
             "variants": [{"id": f["id"], "parts": fish_parts(f)} for f in FISH]},
            diver_group(),
        ],
    }


def dump(value, indent=0, width=150):
    """JSON with short things on one line."""
    flat = json.dumps(value)
    if len(flat) + indent <= width or not isinstance(value, (dict, list)):
        return flat
    pad = " " * (indent + 2)
    if isinstance(value, dict):
        inner = ",\n".join(f"{pad}{json.dumps(k)}: {dump(v, indent + 2)}" for k, v in value.items())
        return "{\n" + inner + "\n" + " " * indent + "}"
    return "[\n" + ",\n".join(pad + dump(v, indent + 2) for v in value) + "\n" + " " * indent + "]"


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    for f in FISH:
        body(f)
    fins()
    soft("water-patch", (-80, -80, 160, 160), [(0, "#ffffff", 1), (0.35, "#ffffff", 0.7), (0.7, "#ffffff", 0.2), (1, "#ffffff", 0)])
    soft("sand-mound", (-100, -30, 200, 60), [(0, "#ffffff", 1), (0.55, "#ffffff", 0.95), (0.8, "#ffffff", 0.5), (1, "#ffffff", 0)])
    rnd.seed(7)  # so that a new fish does not change the sand
    pebbles("pebbles-a", 70, 3, 7)
    pebbles("pebbles-b", 95, 2, 5.5)
    pebbles("pebbles-c", 50, 4, 9)
    caustics()
    ray()
    starfish()
    sand_dollar()
    crab()
    diver()
    (OUT / "scene.json").write_text(dump(scene()) + "\n", encoding="utf-8", newline="\n")
    files = sorted(OUT.iterdir())
    print(len(FISH), "fish,", len(files) - 1, "pictures,", sum(f.stat().st_size for f in files) // 1024, "KB; scene.json", (OUT / "scene.json").stat().st_size // 1024, "KB")


if __name__ == "__main__":
    main()
