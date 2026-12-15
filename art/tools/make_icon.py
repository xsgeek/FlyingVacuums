"""Builds the app icon: renders art/icon/icon.svg (32 px and up) and icon-small.svg (16 to 24 px) at every size
Windows asks for, with Microsoft Edge in headless mode, and packs them into art/icon/flying-vacuums.ico.

Run from the repository root:  python art/tools/make_icon.py [--sheet out.png]
--sheet also renders a review sheet: every size on a light and a dark background.
"""

import argparse
import os
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ICON = ROOT / "art" / "icon"
SIZES = [16, 20, 24, 32, 40, 48, 64, 96, 256]
SMALL = 24  # this size and below use the small drawing


def find_edge():
    for base in (os.environ.get("ProgramFiles(x86)"), os.environ.get("ProgramFiles"), os.environ.get("LOCALAPPDATA")):
        if base:
            path = Path(base) / "Microsoft" / "Edge" / "Application" / "msedge.exe"
            if path.exists():
                return str(path)
    found = shutil.which("msedge")
    if not found:
        sys.exit("Microsoft Edge was not found")
    return found


def render(edge, html, png, width, height, profile):
    subprocess.run([edge, "--headless", "--disable-gpu", "--hide-scrollbars", "--no-first-run",
                    f"--user-data-dir={profile}", "--default-background-color=00000000",
                    f"--window-size={width},{height}", f"--screenshot={png}", html.as_uri()],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    data = png.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n" or struct.unpack(">II", data[16:24]) != (width, height):
        sys.exit(f"{png.name}: Edge did not give a {width}x{height} PNG")
    return data


def page(svg, size, background="transparent"):
    return (f'<!DOCTYPE html><html><body style="margin:0;background:{background}">'
            f'<img src="{svg.as_uri()}" width="{size}" height="{size}" style="display:block"></body></html>')


def pack_ico(images):
    """images: (size, png bytes). Windows reads PNG frames in an .ico at every size since Vista."""
    head = struct.pack("<HHH", 0, 1, len(images))
    offset = 6 + 16 * len(images)
    entries, blobs = b"", b""
    for size, png in images:
        entries += struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(png), offset)
        blobs += png
        offset += len(png)
    return head + entries + blobs


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--sheet", help="also write a review sheet PNG here")
    args = parser.parse_args()
    edge = find_edge()
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        profile = tmp / "profile"
        images = []
        for size in SIZES:
            svg = ICON / ("icon-small.svg" if size <= SMALL else "icon.svg")
            html = tmp / f"{size}.html"
            html.write_text(page(svg, size), encoding="utf-8")
            images.append((size, render(edge, html, tmp / f"{size}.png", size, size, profile)))
        out = ICON / "flying-vacuums.ico"
        out.write_bytes(pack_ico(images))
        print(f"wrote {out.relative_to(ROOT)} ({len(images)} sizes)")
        if args.sheet:
            cells = "".join(
                f'<div style="padding:12px;display:flex;align-items:center;gap:16px">'
                + "".join(f'<img src="{(tmp / f"{s}.png").as_uri()}" width="{s}" height="{s}">' for s in SIZES[:-1])
                + f'<img src="{(tmp / "256.png").as_uri()}" width="256" height="256"></div>'
                for _ in range(1))
            html = tmp / "sheet.html"
            html.write_text(f'<!DOCTYPE html><html><body style="margin:0">'
                            f'<div style="background:#f3f3f3">{cells}</div><div style="background:#202020">{cells}</div>'
                            f'</body></html>', encoding="utf-8")
            sheet = Path(args.sheet).resolve()
            render(edge, html, sheet, 900, 560, profile)
            print(f"wrote {sheet}")


if __name__ == "__main__":
    main()
