# Before Light Flying Vacuums

A Windows screen saver with a squadron of antique upright vacuum cleaners in the style of 1930 to the early 1960s
(cloth bags, cast-aluminium hoods, headlights, cords streaming behind) flying across the night sky.

It is a small home project with two aims:

- **Light on the machine.** It draws its art as vectors, turns them into GPU textures once and lets the GPU do the
  animating, so the processor stays nearly idle and memory use stays small. When the computer is busy with
  background work, such as a long AI job, a benchmark or a build, it drops to a low mode, or goes black, so
  that work keeps the GPU to itself.
- **AI-controllable.** A small companion app gives it an [MCP](https://modelcontextprotocol.io) server on
  `127.0.0.1`. An AI assistant on the same machine can read its status, start or stop it, turn it black, choose a
  module, and propose new modules that you approve on screen.

> **Status:** the screen saver, its three modules, the settings window and the installer work. The activity modes and
> the MCP host are next; see [docs/design.md](docs/design.md).

## Install

For you only, with no admin rights. From a release zip (or a repository build), in PowerShell:

```powershell
powershell -ExecutionPolicy Bypass -File .\Install.ps1 -SetDefault
```

`-SetDefault` also makes it your screen saver. Its settings are in the Start menu as **Before Light Flying Vacuums
settings**. To remove it, use Settings > Apps, or `Uninstall.ps1`. See [docs/distribution.md](docs/distribution.md).

## Flight styles

A chrome-headed upright with a red tartan bag, seen in isometric and flying down to the lower right. A small cord and
plug waves behind it.

- **Wings**: feathered bird wings in satin metal, beating.
- **Jets**: two jet pods on the back corners of the nozzle head, with flames and smoke. Jets fly faster.
- **Mix**: both.

## Other modules

- **Star Field**: stars stream out from the centre at a steady rate, each growing up to a third wider as it nears the
  edge. Speed and density can be set.
- **Star Field Warp**: the stars stretch into streaks along their travel, blue near the centre, then white, then red
  at the edges. Speed and density can be set.

## Layout

| Folder | What |
|---|---|
| `src/core` | Portable C++20: vector paths, parts, frames and the Saver Style Module interface. No OS headers. |
| `src/styles` | Saver Style Modules (portable C++20). The vacuums come first. |
| `src/platform/windows` | The `.scr` program: Win32 shell, Direct3D 11 renderer, activity detector. |
| `src/Host` | The companion app (.NET 10): tray icon and MCP server. |
| `tests` | Tests. |
| `art` | Original vector art (SVG), and the app icon. |
| `install` | The install and uninstall scripts. |
| `tools` | `Make-Release.ps1`: builds, tests and zips a release. |
| `docs` | Design notes. |

## Building

You need Visual Studio 2026 with the C++ desktop workload (MSVC v145, ARM64 and x64 tools) and the .NET 10 SDK.
Open `FlyingVacuums.slnx` in Visual Studio, or build from a Developer PowerShell:

```powershell
msbuild FlyingVacuums.slnx /p:Configuration=Release /p:Platform=ARM64
msbuild FlyingVacuums.slnx /p:Configuration=Release /p:Platform=x64
```

On an ARM64 PC, use the native ARM64 MSBuild (`MSBuild\Current\Bin\arm64\MSBuild.exe`) for speed.

## Licence

[MIT No Attribution](LICENSE). Use it for anything; there is no warranty and no liability.
