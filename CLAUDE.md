# Before Light Flying Vacuums: notes for AI assistants

A Windows screen saver (C++20 `.scr`, Direct3D 11) with a .NET 10 companion app that serves MCP. Read
`docs/design.md` first.

The official name is **Before Light Flying Vacuums**, all four words, in everything a user sees. Internal identifiers
(folders, the solution, namespaces, the pipe, the `.scr` file name) stay `FlyingVacuums`.

## This is a public repository

- Never commit personal paths, machine names, tokens, email addresses or employer or work-project names. Anything
  specific to one machine goes in `CLAUDE.local.md` or in local settings (both are git-ignored).
- Original art only. No real brand names, logos or trademarks in the art, the UI or the docs.
- Licence: MIT-0.

## Portability rules

- `src/core` and `src/styles` are portable C++20: no `<windows.h>` and no other OS headers, no threads, no file I/O.
  Styles define parts once and send a list of instances each frame (`parts.h`, `frame.h`); they never draw
  directly. Time comes only through `update(dt)`.
- Platform code lives in `src/platform/<platform>`.

## Graphics rules

- Keep processor work per frame tiny: no allocations in the frame loop, one instance upload, one or two draw calls.
- Shapes are baked to the texture atlas once; motion and bending happen in shaders, never by redrawing paths.
- Shaders are compiled at build time.

## Building

- Visual Studio 2026 (toolset v145) and the .NET 10 SDK (`global.json`).
- Platforms: `ARM64` and `x64`. On an ARM64 machine, build with the native `MSBuild\Current\Bin\arm64\MSBuild.exe`;
  the x86 MSBuild runs emulated and picks x86-hosted compilers.
- Release C++ builds use the static CRT (`/MT`).

## Style

- Match the code around you. Small, focused commits.
- Docs are in plain, short English.
