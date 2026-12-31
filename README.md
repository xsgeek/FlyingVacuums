<p align="center">
  <img src="art/icon/icon.svg" width="128" alt="">
</p>

<h1 align="center">Before Light Flying Vacuums</h1>

<p align="center">
  A Windows screen saver: a squadron of 1950s upright vacuum cleaners, chrome heads and red tartan bags, flying
  across the night sky on satin-metal wings and twin jets.<br>
  Light on the machine, original art, and something your AI assistant can drive.
</p>

![A fleet of flying vacuum cleaners over a starry sky](docs/images/module-vacuums.png)

### 🐠 [See and download the finished modules](https://github.com/xsgeek/FlyingVacuums/wiki/Finished-Modules)

Every module so far, with a picture, its settings and a zip to download.

> [!IMPORTANT]
> **Breaking change in 0.3.0: every module is a data file now, and modules written in C++ are gone.**
>
> - **You only use the screen saver:** nothing breaks. Your settings and approved scenes are kept.
> - **You wrote a module in C++, or your fork changes the vacuums' code:** `src/styles/vacuums` and
>   `src/styles/starfield` are gone. Describe the module as a scene, or stay on the
>   [0.2.0 code](https://github.com/xsgeek/FlyingVacuums/tree/v0.2.0).
> - **You copy scenes into the modules folder by hand:** they now wait until you approve them on screen. Scene files in
>   format 1 still work.
>
> How it works now: **[Modules are data](https://github.com/xsgeek/FlyingVacuums/wiki/Modules-Are-Data)**. To write one yourself:
> **[Make a module by hand](https://github.com/xsgeek/FlyingVacuums/wiki/Make-a-Module-by-Hand)**.

## Support this project

If you like Flying Vacuums, you can help keep it going:

- [Sponsor me on GitHub](https://github.com/sponsors/xsgeek)
- [Buy me a coffee](https://buymeacoffee.com/xsgeek)

## Why

It's a small home project with two aims:

- **Light on the machine.** The art is drawn as vectors, turned into one GPU texture at start-up, and the GPU does
  all the animating. A frame costs the processor about a quarter of a millisecond, at 30 frames a second.
- **AI-controllable.** A small companion app gives it an [MCP](https://modelcontextprotocol.io) server on your
  own machine, so an AI assistant can check it, start it, blank it, choose a scene, and propose new scenes that you
  approve on screen. See the [roadmap](#roadmap).

It is free to use, copy, change and share, with no attribution needed ([MIT-0](LICENSE)). Fork it, add your own
scenes, port it. See [Make it yours](#make-it-yours).

## What it does now

- **Six modules**, each with options (all of them [made of data](#modules-are-data)):

  | Module | Options |
  |---|---|
  | **Before Light Flying Vacuums**: the fleet, with beating wings, waving cords, jet flames and smoke, flying over three layers of stars | Flight (Wings, Jets or Mix), number of vacuums, speed |
  | **Star Field**: a scene: stars stream out from the centre and grow a little as they near the edge | Speed, density |
  | **Star Field Warp**: a scene: the stars stretch into streaks, blue at the centre, then white, then red at the edges | Speed, density |
  | **Star Field II**: a scene (made of data, like the ones an AI can make): the stars turn clockwise as they go out | Speed, density, swirl |
  | **Quiet Snow**: a scene: snow drifts down through a deep blue night, swaying as it falls | Speed, density, sway |
  | **Aquarium** (new in 0.4.0, with a diver since 0.5.0): a scene: twenty-five kinds of tropical fish over a pebbly sea floor with crabs, starfish and sand dollars, and now and then a scuba diver. The floor and the water keep moving, to be kind to the screen | Number of fish (5 to 50), speed |

  Or **Cycle** through them in the order of the list (picking up where it stopped last time), or play them in
  **Random** order, each for a time span you set (1 to 120 minutes) and with its own settings.

- **Every monitor**, at its own size and scale.
- **A settings window** with a live preview, a full-screen preview, and Windows' own screen-saver settings in one
  place. It follows Windows' light or dark mode.
- **Windows' small preview** in Screen Saver Settings works too.
- **Recovers by itself** if the graphics driver resets or updates while it runs.
- **Installs for you only**, with no admin rights, and uninstalls cleanly from Settings > Apps.
- **Native ARM64 and x64** builds.

## Modules are data

**Modules are data; no module contains code.** That goes for the six that come with it, the vacuums included, and for
every module that you or an AI add. A module is a *scene*: a text file that says which pictures to show and how they
move, plus the pictures as SVG. The screen saver is the player: it reads the scene and does the moving. More about it, and what
changed in 0.3.0: [Modules are data](https://github.com/xsgeek/FlyingVacuums/wiki/Modules-Are-Data).

### Add a module someone shared

A shared module is a small zip. Either:

- in the tray menu, choose **Add a module…** and pick the zip, or
- put the zip in `%LOCALAPPDATA%\FlyingVacuums\modules` (tray menu: **New modules to approve > Open the modules
  folder**).

It is checked and test-run, then a notification tells you it is ready. Click it to see the module, and choose
**Approve** or **Reject**. It plays only if you approve it. The companion app (in the tray) does this, so it must be
running; if it isn't, the zip waits until it is.

### Share one

In the tray menu, choose **Save a module as a zip** and pick a module you added. Send the zip to anyone.

### Make one

You need a text editor, nothing else. **[Make a module by hand](https://github.com/xsgeek/FlyingVacuums/wiki/Make-a-Module-by-Hand)** goes step by step from an empty
folder to a module in your list; [docs/scene-format.md](docs/scene-format.md) has every key and limit. Or
[ask your AI assistant](https://github.com/xsgeek/FlyingVacuums/wiki/Make-a-Scene).

## Screenshots

The settings window, in light and dark:

| Light | Dark |
|---|---|
| ![The settings window in light mode](docs/images/settings-light.png) | ![The settings window in dark mode](docs/images/settings-dark.png) |

Two of the other modules:

| Star Field | Star Field Warp |
|---|---|
| ![Star Field: stars streaming out from the centre](docs/images/module-starfield.png) | ![Star Field Warp: blue to red streaks](docs/images/module-starfield-warp.png) |

## Install

You need Windows 10 (version 1903 or later) or Windows 11, on an ARM64 or x64 PC with a Direct3D 11 graphics card.

1. Get the zip for your PC (`arm64` or `x64`) from the [Releases](https://github.com/xsgeek/FlyingVacuums/releases)
   page, or [build it yourself](#build-it-yourself).
2. Unzip it, open PowerShell in that folder, and run:

   ```powershell
   powershell -ExecutionPolicy Bypass -File .\Install.ps1 -SetDefault
   ```

   `-SetDefault` also makes it your screen saver. Leave it out to choose it later.

It installs the screen saver and the companion app for AI assistants (in the tray, started at sign-in) to
`%LOCALAPPDATA%\Programs\FlyingVacuums`, and adds **Before Light Flying Vacuums settings** to the
Start menu. Open that to pick the module, set its options, and choose the wait time.

The `.scr` can also install itself: `FlyingVacuums.scr /install [/set-default] [/quiet]`.

### Uninstall

Use **Settings > Apps > Installed apps > Before Light Flying Vacuums > Uninstall**, or run `Uninstall.ps1`. It asks
whether to remove your settings and your added modules too (approved or not), and if it was your screen saver, Windows goes back to none.

More detail, and the plans for a setup program, winget and the Microsoft Store, are in
[docs/distribution.md](docs/distribution.md).

## Roadmap

| | Milestone | Status |
|---|---|---|
| F0–F3 | The art, the Direct3D 11 renderer, the `.scr`, and the vacuums | Done |
| | Star Field and Star Field Warp | Done |
| F8 | The settings window, the icon, install and uninstall | Done |
| F4 | **Activity modes**: stay out of the way of heavy work | Done |
| F5 | **The MCP host**: a tray app that lets an AI assistant drive the saver | Done |
| F6 | **Scenes**: new modules an AI can write, which you approve on screen | Done |
| F7 | **Measuring**: processor, memory and GPU use in each mode ([results so far](docs/measurements.md)) | In progress |

### F4: activity modes

Leave the GPU to a long AI job, a build or a benchmark. The saver checks a few simple rules every 10 seconds: a file
exists, a JSON field has a value, a timestamp is still in the future, or a scheduled task is running. While one
matches, and for 10 minutes after, it drops to:

- **Low**: a few vacuums, about 2 frames a second, on the main monitor only.
- **Black**: the screen stays saved but shows nothing, and the GPU is released. Any key or mouse move still ends it.

To use it, copy [docs/activity-rules.sample.json](docs/activity-rules.sample.json) to
`%LOCALAPPDATA%\FlyingVacuums\activity-rules.json` and change the paths and names to your own. The settings window
shows what the rules find right now.

### F5: the MCP host

A small .NET tray app, `FlyingVacuums.Host`, serves [MCP](https://modelcontextprotocol.io) on `127.0.0.1` only,
with a token, and also through stdio. Its tools:

| Tool | Does |
|---|---|
| `get_status` | Is it running, which module and options, which mode and why, fps and processor time. |
| `start_saver` | Starts it, optionally with a module and options, for this run only or from now on. |
| `stop_saver` | Ends it, like a mouse move. |
| `black_screen` | Keeps the screen saved but black, until a given time. |
| `list_modules` | The modules and their options. |
| `snapshot` | A picture of the current frame. |
| `get_module_format`, `submit_module`, `preview_module`, `list_drafts` | Make a new scene (F6). |

There are no file or system tools, and nothing listens beyond your own machine.

The install starts the host at sign-in. To give Claude Code its tools (the tray menu copies this for you):

```powershell
claude mcp add --scope user flying-vacuums -- "$env:LOCALAPPDATA\Programs\FlyingVacuums\FlyingVacuums.Host.exe" mcp
```

Other clients that start a stdio server take the same program and the argument `mcp`. A start from an assistant
plays in full until the screen saver ends, even while the activity rules would make it quiet.

### F6: scenes an AI can make

A new module from an AI is **data, not code**: a JSON scene with SVG pictures, played by a built-in scene player, so
nothing an AI writes ever runs as code. Every number has a range and every list a limit. A scene goes through four
steps before you see it in the list:

1. Its format is checked.
2. A separate process test-runs it off screen.
3. It plays on your screen with **Approve** and **Reject**.
4. Only you can approve it. No tool can.

**Star Field II** comes with it as the worked example: the stars stream out and turn clockwise round the centre, at a
speed you set (Swirl). **Quiet Snow** was the first scene made this way through the MCP tools and approved on
screen, and now comes with it too. Drafts also wait in the tray menu, under New modules to approve. The format is in
[docs/scene-format.md](docs/scene-format.md), and the full design in [docs/design.md](docs/design.md).

## Make it yours

Fork it and change anything. Some starting points:

- **Make a module.** No C++ needed: [by hand](https://github.com/xsgeek/FlyingVacuums/wiki/Make-a-Module-by-Hand), step by step.
- **Teach the player something new.** The scene player is portable C++20 in `src/styles/scene`, with no Windows code. It
  reads the scene once, then sends a list of parts each frame; it never draws. `CoreTests` checks the bundled scenes
  against recorded frames.
- **Change the art.** Everything is original SVG in `art/`. `art/tools/views3d.py` builds the isometric vacuum;
  `art/README.md` explains the parts.
- **Port it.** `src/core` and `src/styles` have no OS headers, threads or file I/O. Another platform needs only a
  renderer and a shell in `src/platform/<platform>`.

Pull requests are welcome. If you share art, please keep it original: no real brands, logos or trademarks.

## Build it yourself

You need Visual Studio 2026 with the C++ desktop workload (MSVC v145, ARM64 and x64 tools) and the .NET 10 SDK.
Open `FlyingVacuums.slnx`, or from a Developer PowerShell:

```powershell
msbuild FlyingVacuums.slnx -restore /p:Configuration=Release /p:Platform=ARM64
msbuild FlyingVacuums.slnx -restore /p:Configuration=Release /p:Platform=x64
```

On an ARM64 PC, use the native ARM64 MSBuild (`MSBuild\Current\Bin\arm64\MSBuild.exe`) for speed. Then
`install\Install.ps1` installs your build, and `tools\Make-Release.ps1` builds, tests and zips both.

Handy switches while developing: `/w` (in a window), `/module <id>`, `/set key=value`,
`/snapshot <file.png> [seconds]`, and `/c /theme dark`. The full list is in
[docs/design.md](docs/design.md#running-it-while-developing).

| Folder | What |
|---|---|
| `src/core` | Portable C++20: parts, frames, the module interface, JSON and settings. No OS headers. |
| `src/styles` | The scene format, its player, and Cycle and Random (portable C++20). |
| `src/platform/windows` | The `.scr`: Win32 shell, Direct3D 11 renderer, settings window, install. |
| `src/Host` | The companion app (.NET 10), for F5. |
| `tests` | Tests and approved snapshots. |
| `art` | Original vector art (SVG), and the app icon. |
| `install` | The install and uninstall scripts. |
| `tools` | `Make-Release.ps1`. |
| `docs` | The design, distribution notes and screenshots. |

## Licence

[MIT No Attribution](LICENSE). Use it for anything; there is no warranty and no liability.
