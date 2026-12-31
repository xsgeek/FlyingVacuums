# Design: Before Light Flying Vacuums

The official name is **Before Light Flying Vacuums**, and it is what users see. Internal names (files, the
solution, namespaces, the pipe) use `FlyingVacuums`.

## Two programs

**`FlyingVacuums.scr`** is a C++20 Win32 program. It handles the standard screen-saver switches:

- `/s` runs full screen on every monitor.
- `/p <hwnd>` draws the small preview in Settings.
- `/c` opens the settings window (below).
- `/install` and `/uninstall` install it for the signed-in user; see [distribution.md](distribution.md).

It exits on any input, and it works on its own. While it runs, it connects to the host over the named pipe
`\\.\pipe\FlyingVacuums` to report its status and take commands. If the host isn't running, it carries on alone.
Builds: ARM64 and x64, with a static CRT. It draws with Direct3D 11.

**`FlyingVacuums.Host.exe`** is a .NET 10 tray app that starts at sign-in. It serves MCP in two ways:

- Streamable HTTP at `http://127.0.0.1:5077/mcp` only, with a bearer token kept in
  `%LOCALAPPDATA%\FlyingVacuums\token` (32 random bytes, made on first run).
- A stdio entry, `FlyingVacuums.Host.exe mcp`, which relays each message to the running host with the token. If the
  host isn't running, it starts it and waits, so an MCP client may start first.

Builds: `win-arm64` and `win-x64`, published as one self-contained file (no .NET install needed) next to the `.scr`.
See [The host](#the-host) below.

Both programs share their settings through `%LOCALAPPDATA%\FlyingVacuums\settings.json`:

```json
{ "version": 1, "module": "vacuums",
  "modules": { "vacuums": { "style": "mix", "count": 11, "speed": 1 }, "starfield": { "density": 2 } } }
```

- A missing value means the module's default. A value that is the wrong kind or out of range is ignored the same way.
- A program that writes the file keeps every key it doesn't know, so each program can add its own.
- `/s` and `/p` play the saved module with its saved options.

## The settings window

`/c` opens a native Win32 window. Windows' Screen Saver Settings opens it with its Settings button, and so does the
Start menu entry "Before Light Flying Vacuums settings".

- **Module and options.** The module list, its description, and its options, made from the module's option list:
  a drop-down for a choice and a slider for a number. Reset to defaults. **Cycle** and **Random** end the list
  (below).
- **Live preview.** The chosen module plays in the window, in-process, and follows every change. **Preview full
  screen** runs `/s` with the choices on screen, saved or not; the live preview rests until it ends.
- **Windows screen saver.** "Use Before Light Flying Vacuums as my screen saver", the wait in minutes, and "On
  resume, show the sign-in screen". These are Windows' own settings for the user (`SystemParametersInfo` and
  `HKCU\Control Panel\Desktop`). A value set by a group policy is shown but can't be changed.
- **OK and Apply** save `settings.json` (only when it changed) and the Windows settings. Cancel and Esc change
  nothing.

Look:

- Windows 11 with a few retro touches. The header is drawn with Direct2D: a night sky with 1950s starbursts and an
  atom, the icon, the name in chrome, and a tartan edge.
- It follows Windows' light or dark mode, and switches when Windows does. The title bar uses the documented DWM
  attributes, with Mica. The standard controls use the dark themes Windows' own programs use (`DarkMode_Explorer`,
  `DarkMode_CFD`); if a Windows version lacks them, they stay light. Sliders and check boxes are drawn by the window.
- `/theme light` or `/theme dark` forces one, for testing.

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
   - two seconds in, and again after the device comes back, the saver hands its start-up pages back to Windows
     (the driver, the bake): its working set drops from about 58 MB to about 10 MB, at no cost per frame.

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
- **`frame.h`**: the per-frame list of instances.
- **`style.h`**: a C-ABI-friendly table of functions, so a style could later be loaded from a DLL or `.so`:
  - `describe`: id, name, description, the sprites, and the **options**: for each, a key, a label, and either a
    list of choices or a number range with a step, plus the default. The settings window, `settings.json` and the
    MCP `list_modules` all come from this list;
  - `create(settings, seed)`: returns the part catalogue;
  - `resize(w, h, dpi)`, `set_quality(full | low)`;
  - `update(dt)`, `emit(frame)`, `apply(json command)`, `destroy`.

Rules for a style:

- No OS calls, threads or file I/O, and no allocations in `emit`.
- Time comes only from `update(dt)`, and randomness only from the seed, so a frame can be reproduced in a test.

### Cycle and Random

Two more choices at the end of the module list play the other modules in turn, for a **time span** (1 to 120
minutes, 5 by default), each with its own saved settings (or its defaults). **Cycle** goes in the order of the list
and starts again; **Random** picks a different module each time, never the same one twice in a row. Cycle picks up
where it stopped: the real saver (`/s`) keeps the module playing and how long it has played in
`%LOCALAPPDATA%\FlyingVacuums\cycle.json`, and the next run starts there with the rest of its time span (the next
module if its time was up). Previews start from the top.

They are not styles: `styles/rotation.h` gives them an entry with one option (`minutes`), saved like any module's
(`"module": "cycle"`, `"modules": {"cycle": {"minutes": 5}}`), and a portable `Rotation` that says which module plays
and when the next starts. The saver, the settings window's preview and Windows' small preview bake and start that
module when it changes, on every monitor at once. Over MCP, `start_saver` takes `cycle` or `random` too; starting a
single module stops the rotation until the saver ends. The status names the rotation and its time span.

## Activity modes

The saver checks a set of **activity rules** every 10 seconds:

- a file exists;
- a JSON field has a given value;
- a file holds a timestamp that is still in the future;
- a scheduled task whose name matches is running.

While any rule matches, and for 10 minutes after the last match clears, the saver drops to the mode you chose (low
or black). A rule that can't be checked (a file that isn't JSON, a Task Scheduler error) counts as not matching, so
any rule that does match still wins; if nothing can be checked, it animates normally.

- The rules are kept in `%LOCALAPPDATA%\FlyingVacuums\activity-rules.json`, apart from `settings.json`; see
  [activity-rules.sample.json](activity-rules.sample.json). Paths may use environment variables such as `%TEMP%`.
  With no rules file, the saver always plays in full.
- They apply to the full-screen saver (`/s`). The Settings preview and `/w` play in full unless given `/rules` or
  `/mode`.
- The first check is made before the first frame, so a quiet saver never flashes the fleet. Later checks run on a
  thread-pool timer, so a slow check never holds up a frame. Files and Task Scheduler are only read.
- The settings window has an **Activity** section that shows the mode the rules ask for now and what each rule
  found. Editing the rules there will come later; the rules code already writes them back with unknown keys kept.

| Mode | What it draws |
|---|---|
| Full | The whole fleet on every monitor, capped at 30 fps. |
| Low | 3 vacuums at about 2 fps, on the primary monitor only. The other monitors show one black frame, then their swap chains are released. |
| Black | The screen stays saved but shows nothing: every monitor shows one black frame and the GPU device is released (no GPU memory). The saver wakes once a second. A mouse move or key press still ends it. Black pixels can't burn in, so nothing moves. |

## MCP tools

| Tool | Does |
|---|---|
| `get_status` | Whether the saver is running; if so, which module and options, the mode (full, low or black) and why (asked for over MCP, or which activity rule), how long it has run, fps and processor time per frame. |
| `start_saver` | Starts the saver now, or brings the graphics back if it is black. Optional: `module` and its `options` (for Flying Vacuums: style `wings`, `jets` or `mix`, count, speed), and `remember`: `once` (the default: this run only) or `default` (also what Windows starts from now on). |
| `stop_saver` | Ends the saver, as a mouse move would. |
| `black_screen` | Keeps the screen saved with no graphics (the black mode), until a given time or until the saver stops. Starts the saver black if it is not running. |
| `list_modules` | The modules: id, name, description, their options, and which one is the default. Approved scenes are in the list. |
| `get_module_format` | How to make a new module: [the scene format](scene-format.md), the SVG features it accepts, the limits, and Star Field II as a complete example. Written for an AI agent to read. |
| `submit_module` | Takes a new module (a scene, below), checks it and test-runs it. Returns the exact problems, or a report and a test picture. |
| `preview_module` | Shows a draft on the screen for the user to watch and approve. Returns at once; `list_drafts` shows the outcome. |
| `list_drafts` | The drafts and their state (ready, previewing, approved, rejected), and the approved scenes. |
| `snapshot` | Returns a PNG of the current frame. |

The server listens on loopback only and needs the token. It has no file or system tools. No tool can approve a
module: only the user can, on screen.

## The host

- **Single instance:** one host for each signed-in user (a named mutex). `/install` and `/uninstall` ask a running
  host to close through a named event, so its file can be replaced.
- **Tray menu:** the saver's state, Start, Black screen for an hour, Stop, Settings, Add a module, New modules to
  approve (preview or delete each, and open the modules folder), Save a module as a zip, Copy the Claude Code setup command, Exit.
- **Security:** Kestrel listens on `127.0.0.1` only. Every request needs `Authorization: Bearer <token>` (401
  without it). The `Host` header, and the `Origin` header when there is one, must name `127.0.0.1:5077` or
  `localhost:5077` (421 or 403 otherwise), so a web page can't reach it through DNS rebinding. Only the signed-in
  user can open the pipe.
- **Starting the saver:** the host runs `FlyingVacuums.scr /s /mode full [/module <id>] [/set k=v]...` with no
  shell (the shell would drop the switches) and waits for its hello. `black_screen` runs `/s /mode black [/for
  <minutes>]`. The module and options are checked against `/list-modules` first, so the saver's list is the only one.
- **Over the rules:** a start from the host holds full until the saver ends, even while the activity rules ask for
  low or black. `black_screen` holds black for the time given; then the rules decide again.
- **`remember: default`** writes the module and options into `settings.json` (temporary file, then moved over the
  old one; unknown keys kept).
- **Snapshot when not running:** the host runs `/snapshot` with the saved module and returns that picture.
- **Log:** `%LOCALAPPDATA%\FlyingVacuums\host.log`, started again past 1 MB.

### The pipe

`\\.\pipe\FlyingVacuums`, one JSON object per line each way. The host is the server; the saver (`/s` and `/w`)
connects when it starts and tries again every 5 seconds, so it plays the same with or without a host.

- Saver to host: `{"event": "hello", ...status}` on connecting, then `{"event": "status", ...}` every 10 seconds and
  whenever the mode or module changes. The status has the pid, version, module, options, mode, reason, whether a
  mode is held and for how long, fps, processor time a frame, instances, working set and what each activity rule
  found.
- Host to saver: `{"id": n, "cmd": ...}`. Commands: `status`, `stop`, `black` (`minutes`, optional), `resume`,
  `module` (`module`, `options`), `snapshot`. Each answer is `{"id": n, "ok": true, ...}` or
  `{"id": n, "ok": false, "error": "..."}`; a snapshot comes back as a base64 PNG of the primary monitor.

## Added modules (scenes)

Every module that comes with the saver is a scene. A module added over MCP is one too: **data, not code**, played by a
built-in scene player module, so nothing an AI writes ever runs as code inside the saver.

- **A scene** is one JSON file plus its pictures. [scene-format.md](scene-format.md) is the full format; the host
  hands it to agents through `get_module_format`.
  - The pictures are SVG, limited to plain shapes Direct2D draws and to a size budget; they are baked into the atlas
    like the vacuums.
  - The JSON gives the sky (a colour or gradient), up to 4 options of its own (besides speed and density), and
    groups of things: which picture, how many, sizes and depths as random ranges, how they move (still, drift, fall,
    orbit, wander, path, radiate, cross), and how they animate (spin, pulse, fade, twinkle, bend, flap, bob, flicker). A value can name an
    option (`"$swirl"`), so people change it in the settings.
  - Every number has a range and every list a limit, so a scene can't be slow or run away.
- **Code:** the parser and limits are in `src/styles/scene/scene.cpp`; the player (`scene_player.cpp`) gives each
  loaded scene its own module entry, for the registry, settings and MCP. Picture `i` is
  sprite `i + 1`, named `scene:<id>:<picture>`; the renderer gets those from the saver's scene library
  (`scene_library.cpp`) instead of the resources. Up to 32 scenes load.
- **Format 2** (a file says `"format": 2` to use it) adds parts, streaks, colours along the way, counts by the
  screen's area, sizes by its shorter side, and a scene's own speed and density range. For the vacuums it also has wings
  (`hinge`), cords, smoke (`trail`), variants of a thing, drop-down options and an even spread from far to near. Format 1
  files are read as before.
- **Visitors** (`rest`, format 4), such as the Aquarium's diver: each monitor plays its own copy of a scene, and the copies
  share one `Visit` for each group that visits, so there is one visitor on all monitors together. Full screen, the seed
  comes from the clock, so that waits and places differ each time; windows and snapshots always use the same one.
- **The vacuums** are the scene `scenes/vacuums`, embedded in the `.scr`; it is the default module. `views3d.py` writes
  the places where its moving parts attach, and its pictures.
- **One atlas scale.** Every picture of a module is baked at one scale. In a group with `units`, a part drawn up to half
  as large again as the rest does not raise it: it is only a little softer, and the atlas stays small.
- **Star Field** and **Star Field Warp** are scenes too (`scenes/starfield`, `scenes/starfield-warp`), embedded in the
  `.scr`. They kept their ids and options, so saved settings still fit; those ids are reserved for them.
- **Star Field II** is the worked example: the stars of Star Field, turning clockwise round the centre as they go out,
  at an adjustable `swirl`. It is in `scenes/star-field-ii` and comes embedded in the `.scr`, so it is always there.
- **Getting from a draft to a choice:**
  1. `submit_module` checks the id, the file names and every SVG element and attribute against a list (`SvgCheck.cs`:
     no scripts, no DTD, no links out of the file), and writes the draft to `%LOCALAPPDATA%\FlyingVacuums\drafts\<id>`.
  2. The host runs `FlyingVacuums.scr /test-scene <draft>` in a job object (512 MB, one process, one minute). The
     saver checks the scene again (with a second, simpler SVG fence of its own), plays a minute at 1920 x 1080 and at
     low quality on 800 x 600, checks every frame, times it, draws it once with Direct2D, and prints a report. A
     draft that fails is not kept.
  3. `preview_module` (or the tray's New modules to approve, or a click on the notification) runs `/preview-scene <draft>`: the scene in a window, with a small
     **Approve** and **Reject** window under it. The exit code says which (10 or 11).
  4. Only on Approve does the host move the draft to `%LOCALAPPDATA%\FlyingVacuums\modules\<id>`, where the saver
     loads it at start; it then shows up in `list_modules` and the settings window.
- **Quiet Snow** (`scenes/quiet-snow`) was the first scene an agent made through `submit_module` and a person
  approved; it comes embedded too. Scenes embedded in the `.scr` are listed in `scene_library.cpp` and `saver.rc`.
- **The Aquarium** (`scenes/aquarium`) is drawn and written by `art/tools/aquarium.py`: to add a fish, add an entry to
  its list and run it, then list the new picture in `scene_library.cpp` and `saver.rc`. Nothing in it stands still for long, against
  burn-in: the floor's `pan` moves all of the sand, and the water is soft patches and light that drift over the sky.
- An id that an embedded scene has is refused.
- **Shared as a zip** (`ModuleZip.cs`): `scene.json` and its pictures. The host reads the text into memory, counts what
  is really unpacked, and never uses a path from the zip; then the module takes the steps above from
  `submit_module` on. The saver has no zip code.
- **Dropped in the modules folder** (`ModuleInbox.cs`): the host watches `modules` and looks once when it starts. A zip,
  or a folder with a `scene.json` that is not approved, becomes a draft once it has stopped changing. The original
  moves to `%LOCALAPPDATA%\FlyingVacuums\imported`, sound or not, and a notification says how it went.
- **`approved.json`** lists the approved ids, and the saver plays only those from `modules`. With no such file it
  plays every folder there, as versions up to 0.2.0 did; the host makes the first list from those. A list that isn't
  sound approves nothing. When an approved folder is gone, the host takes its id off the list. This guards against
  mistakes, not against a program already running as the user: files changed inside an approved folder are not
  noticed.

## Running it while developing

Besides the standard `/s`, `/p <hwnd>` and `/c`, the `.scr` takes switches for development and tests:

| Switch | Does |
|---|---|
| `/w` | Runs in a normal 1280x720 window. Esc closes it. |
| `/module <id>` | Runs that module: `vacuums` (the default) or any other id that `/list-modules` prints. |
| `/set <key>=<value>` | Sets a module option, such as `/set speed=2`; give it as often as needed. |
| `/snapshot <file.png> [seconds]` | Flies for that many seconds (3 by default) off screen, then saves a 1600x900 PNG. |
| `/exit-after <seconds>` | Stops by itself. |
| `/lose-device <seconds>` | Acts as if the GPU reset at that time, to test recovery. |
| `/log <file>` | Also writes the timing log (fps, processor time per frame, working set) to a file. It always goes to the debugger output. |
| `/theme light\|dark` | With `/c`: the settings window in that look, whatever Windows uses. |
| `/rules <file>` | Uses that activity rules file, also with `/w`, `/p` and `/c`. |
| `/mode full\|low\|black` | Draws in that mode and ignores the activity rules. |
| `/for <minutes>` | With `/mode`: only that long, then the rules decide. |
| `/list-modules` | Prints the modules and their options as JSON (what the host's `list_modules` returns). |
| `/test-scene <folder> [<file.png>]` | Checks the scene in that folder, plays it off screen, draws it once (into the PNG, if given) and prints a report as JSON. Exit code 0 if it is sound. |
| `/preview-scene <folder>` | Plays that scene in a window with Approve and Reject; exit code 10 for Approve, 11 for Reject or closing. |

`/module` and `/set` override the saved settings. `/snapshot` ignores the saved settings, so a snapshot is the same
on every machine.

`CoreTests.exe` checks the portable code and compares a recorded frame of each module with
`tests/snapshots/<module>.approved.svg`. When a module changes on purpose, check `<module>.received.svg` and rename it
to the approved file.

## Milestones

| | Milestone |
|---|---|
| F0 | Repository, licence, solution and empty projects that build for ARM64 and x64 |
| F0.1 | The official name in the screen-saver list, dialogs and docs; the GPU design written down |
| F1 | Art: the isometric vacuum, body sprites and rig in `art/atlas/`, the flight styles and an animated preview |
| F2 | Core interfaces, the SVG recorder, the Direct3D 11 renderer (atlas, instancing, pacing), the `.scr` shell drawing a test style |
| F3 | The vacuums module: beating metal wings, the waving cord, twin jets with smoke, two styles plus Mix, parallax |
| F4 | Activity rules, and the low and black modes |
| F5 | Host: tray app, pipe, MCP over HTTP and stdio; status, start and stop, black screen, module choice, snapshot |
| F6 | Scenes: the scene player, a Star Field scene as the example, the format for AI agents, submit, test run, preview and approval |
| F7 | Measure processor, memory and GPU in each mode |
| F8 | Settings window, app icon, install and uninstall (built) |
