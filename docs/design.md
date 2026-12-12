# Design

## Two programs

**`FlyingVacuums.scr`** is a C++20 Win32 program. It handles the standard screen-saver switches:

- `/s` runs full screen on every monitor.
- `/p <hwnd>` draws the small preview in Settings.
- `/c` opens the settings dialog.

It exits on any input, and it works on its own. While it runs, it connects to the host over the named pipe
`\\.\pipe\FlyingVacuums` to report its status and take commands. If the host isn't running, it carries on alone.
Builds: ARM64 and x64, with a static CRT.

**`FlyingVacuums.Host.exe`** is a .NET 10 tray app that starts at sign-in. It serves MCP in two ways:

- Streamable HTTP on `127.0.0.1` only, with a bearer token kept in the user's local app data.
- A stdio entry, `FlyingVacuums.Host.exe mcp`, which relays to the running host.

Builds: `win-arm64` and `win-x64`.

Both programs share their settings through `%LOCALAPPDATA%\FlyingVacuums\settings.json`.

## Saver Style Modules

Styles are portable. A style draws against a small 2D canvas interface (`src/core/canvas.h`), shaped like HTML
Canvas 2D or Cairo. Each platform supplies one backend: Direct2D on Windows. Skia, Cairo, Core Graphics, HTML canvas
or NanoVG over OpenGL could each be a backend on another platform. A portable *recorder* backend writes SVG, for the
tests and for reviewing the art.

The canvas has:

- **Paths:** `begin_path`, `move_to`, `line_to`, `cubic_to`, `arc`, `close`.
- **Painting:** `fill` and `stroke`, with a solid colour or a linear or radial gradient, line width, cap and join.
- **State:** `save`, `restore`, `translate`, `rotate`, `scale`, `set_transform`, `global_alpha`, `clip_rect`.
- **Text:** `fill_text`.
- **Images:** `draw_image` (optional), from a module's own RGBA buffer.
- **Queries:** `size`, `dpi_scale`.

A module (`src/core/style.h`) is a plain object with a C-ABI-friendly table of functions, so it could later be loaded
from a DLL or `.so`:

- `describe`: name, version, and the settings schema as JSON.
- `create(settings, seed)`, `resize(w, h, dpi)`, `set_quality(full | low)`.
- `update(dt)`, `draw(canvas)`, `apply(json command)`, `destroy`.

Rules for a style:

- No OS calls, threads or file I/O, and no allocations in `draw`.
- Time comes only from `update(dt)`, and randomness only from the seed, so a frame can be reproduced in a test.

## Activity modes

The saver checks a set of **activity rules** every 10 seconds:

- a file exists;
- a JSON field has a given value;
- a file holds a timestamp that is still in the future;
- a scheduled task whose name matches is running.

While any rule matches, and for 10 minutes after the last match clears, the saver drops to the mode you chose (low
or nearly blank). If the rules can't be checked, it animates normally. The rules are kept in local settings; see
[activity-rules.sample.json](activity-rules.sample.json).

| Mode | What it draws |
|---|---|
| Full | The whole fleet on every monitor, capped at 30 fps. |
| Low | 3 vacuums at about 2 fps, on the primary monitor only. |
| Nearly blank | No GPU drawing. A dim clock drawn with GDI moves once a minute so nothing burns in. |

## MCP tools

| Tool | Does |
|---|---|
| `get_status` | Whether the saver is running, its mode and why, the fleet settings, the activity rules that match, fps. |
| `set_mode` | `auto`, `full`, `low` or `blank`, until a given time or until the saver next stops. |
| `set_fleet` | Style (`bag-wings`, `chrome`, `jet`, `mix`), count, speed, era mix. |
| `start_saver`, `stop_saver` | Starts the saver now, or ends it. |
| `banner` | Flies a short line of text past. |
| `snapshot` | Returns a PNG of the current frame. |

The server listens on loopback only and needs the token. It has no file or system tools.

## Milestones

| | Milestone |
|---|---|
| F0 | Repository, licence, solution and empty projects that build for ARM64 and x64 |
| F1 | Art sheet: the vacuum in two eras, and the three flight styles |
| F2 | Canvas and style interfaces, the SVG recorder, the Direct2D backend, the `.scr` shell drawing a test style |
| F3 | The vacuums module: three styles plus Mix, parallax, swinging cords, 30 fps cap |
| F4 | Activity rules, and the low and nearly blank modes |
| F5 | Host: tray app, pipe, MCP over HTTP and stdio |
| F6 | Measure GPU load in each mode |
| F7 | Settings dialog, install and uninstall |
