# Design: Before Light Flying Vacuums

The official name is **Before Light Flying Vacuums**, and it is what users see. Internal names (files, the
solution, namespaces, the pipe) use `FlyingVacuums`.

## Two programs

**`FlyingVacuums.scr`** is a C++20 Win32 program. It handles the standard screen-saver switches:

- `/s` runs full screen on every monitor.
- `/p <hwnd>` draws the small preview in Settings.
- `/c` opens the settings dialog.

It exits on any input, and it works on its own. While it runs, it connects to the host over the named pipe
`\\.\pipe\FlyingVacuums` to report its status and take commands. If the host isn't running, it carries on alone.
Builds: ARM64 and x64, with a static CRT. It draws with Direct3D 11.

**`FlyingVacuums.Host.exe`** is a .NET 10 tray app that starts at sign-in. It serves MCP in two ways:

- Streamable HTTP on `127.0.0.1` only, with a bearer token kept in the user's local app data.
- A stdio entry, `FlyingVacuums.Host.exe mcp`, which relays to the running host.

Builds: `win-arm64` and `win-x64`.

Both programs share their settings through `%LOCALAPPDATA%\FlyingVacuums\settings.json`.

## Graphics: vector art, GPU animation

The aim is to be very light on the processor and memory, and to use the GPU efficiently rather than heavily.

Drawing curved shapes every frame is processor work: a 2D library cuts each shape into triangles on the processor,
and a shape that changes form (a flapping wing, a billowing bag, a swinging cord) has to be cut again every frame. So
Before Light Flying Vacuums draws its art as vectors, but turns them into GPU textures once and animates those:

1. **Author** each part (bag, hood, headlight, handle, wheels, cord, wings, exhaust) as vector paths, kept as SVG in
   `art/`. The vacuums are seen in **true isometric** (parallel projection, fixed 30-degree axes), flying down to the
   lower right. `art/tools/views3d.py` builds each vacuum body in simple 3D and writes one flat body sprite per pose
   (standing, wings, jets) to `art/atlas/`, with `atlas.json`: the projection and where each moving part attaches.
2. **Bake** at start-up, and when the DPI changes: Direct2D draws the body sprites and the moving parts once into
   one texture atlas, at each monitor's resolution. The atlas is a few MB.
3. **Each frame**, the processor only updates a small list of instances: which part, position, angle, scale, tint,
   depth and animation phase. That is about 100 entries. It uploads them in one go and issues one or two instanced
   draws with Direct3D 11.
4. **The GPU** draws each moving part as a textured quad with one 2x3 matrix. Because isometric projection is linear,
   a wing turning in 3D (its beat) is exactly such a matrix, and so are the stretching jet flames and the headlight
   beam. The cord is a strip along a curve. Shaders are compiled at build time. `art/sheets/flight-preview.html`
   animates a fleet from the atlas by these rules.
5. **Pacing:**
   - a flip-model swap chain with vsync, capped at 30 fps;
   - the thread sleeps between frames;
   - no allocations in the frame loop;
   - one device shared by all monitors.

## Saver Style Modules

Styles are portable C++20 with no OS headers. A style never draws directly: it **defines its parts once** and
**sends a list of parts each frame**. GPU APIs such as Direct3D, Metal, WebGPU and sokol_gfx all work this way, so
another platform needs only its own renderer. A portable *recorder* turns parts and frames into SVG, for the tests and
for reviewing the art.

- **`path.h`**: vector paths:
  - path commands: `move_to`, `line_to`, `cubic_to`, `arc`, `close`;
  - fills: solid, linear and radial gradients, and repeating patterns (for the plaid);
  - strokes.
- **`parts.h`**: the part catalogue. Each part has an id, a size, layers of paths, a pivot and a kind:
  - `sprite`: rigid;
  - `bend-strip`: a mesh bent by a phase, for wings and bag;
  - `curve`: a strip along control points, for cords and exhaust trails.
- **`frame.h`**: the per-frame list of instances, and an optional banner request.
- **`style.h`**: a C-ABI-friendly table of functions, so a style could later be loaded from a DLL or `.so`:
  - `describe`: name, version, and the settings schema as JSON;
  - `create(settings, seed)`: returns the part catalogue;
  - `resize(w, h, dpi)`, `set_quality(full | low)`;
  - `update(dt)`, `emit(frame)`, `apply(json command)`, `destroy`.

Rules for a style:

- No OS calls, threads or file I/O, and no allocations in `emit`.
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
| Nearly blank | The GPU device is released. A dim clock drawn with GDI moves once a minute so nothing burns in. |

## MCP tools

| Tool | Does |
|---|---|
| `get_status` | Whether the saver is running, its mode and why, the fleet settings, the activity rules that match, fps, processor and GPU time per frame. |
| `set_mode` | `auto`, `full`, `low` or `blank`, until a given time or until the saver next stops. |
| `set_fleet` | Style (`wings`, `jets`, `mix`), count, speed. |
| `start_saver`, `stop_saver` | Starts the saver now, or ends it. |
| `banner` | Flies a short line of text past. |
| `snapshot` | Returns a PNG of the current frame. |

The server listens on loopback only and needs the token. It has no file or system tools.

## Running it while developing

Besides the standard `/s`, `/p <hwnd>` and `/c`, the `.scr` takes switches for development and tests:

| Switch | Does |
|---|---|
| `/w` | Runs in a normal 1280x720 window. Esc closes it. |
| `/snapshot <file.png> [seconds]` | Flies for that many seconds (3 by default) off screen, then saves a 1600x900 PNG. |
| `/exit-after <seconds>` | Stops by itself. |
| `/lose-device <seconds>` | Acts as if the GPU reset at that time, to test recovery. |
| `/log <file>` | Also writes the timing log (fps, processor time per frame) to a file. It always goes to the debugger output. |

`CoreTests.exe` checks the portable code and compares a recorded frame with `tests/snapshots/vacuums.approved.svg`.
When the art or the style changes on purpose, check `vacuums.received.svg` and rename it to the approved file.

## Milestones

| | Milestone |
|---|---|
| F0 | Repository, licence, solution and empty projects that build for ARM64 and x64 |
| F0.1 | The official name in the screen-saver list, dialogs and docs; the GPU design written down |
| F1 | Art: the isometric vacuum, body sprites and rig in `art/atlas/`, the flight styles and an animated preview |
| F2 | Core interfaces, the SVG recorder, the Direct3D 11 renderer (atlas, instancing, pacing), the `.scr` shell drawing a test style |
| F3 | The vacuums module: beating metal wings, the waving cord, twin jets with smoke, two styles plus Mix, parallax |
| F4 | Activity rules, and the low and nearly blank modes |
| F5 | Host: tray app, pipe, MCP over HTTP and stdio |
| F6 | Measure processor, memory and GPU in each mode |
| F7 | Settings dialog, install and uninstall |
