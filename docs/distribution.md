# Distribution

Before Light Flying Vacuums installs for one user, with no admin rights. There is no all-users install, and there
won't be: it avoids every elevation and permission problem. Anyone who needs one can fork the repository.

## One install, many wrappers

The program installs itself, so every way of shipping it does the same thing:

| Command | What it does |
|---|---|
| `FlyingVacuums.scr /install` | Copies itself to `%LOCALAPPDATA%\Programs\FlyingVacuums`, adds the Start menu entry "Before Light Flying Vacuums settings" (opens `FlyingVacuums.exe /c`) and the entry in Settings > Apps. If `FlyingVacuums.Host.exe` is next to it, that is copied too, set to start at sign-in (`HKCU\...\Run`, "Before Light Flying Vacuums host") and started. |
| `... /install /set-default` | Also makes it the screen saver. |
| `... /uninstall` | Asks first, with "Also remove my settings and my scenes" (the settings, the MCP token, the host's log, and the drafts and approved scenes; your activity rules stay). Chooses no screen saver if it was this one, closes the host, and removes the files, the sign-in entry, the Start menu entry and the Apps entry. |
| `/quiet` | No questions or messages, for installers and winget. A quiet uninstall keeps the settings. |

Exit codes: 0 done, 1 cancelled, 3 failed.

Notes:

- The folder has no spaces in its name, because Windows starts the screen saver from a path stored in the registry.
- Windows' Screen Saver Settings lists only the screen savers in the Windows folders, so a per-user one never shows
  in its list, even while it is the chosen one (the list then shows "(None)", and pressing OK there turns the screen
  saver off). Use the Start menu entry instead: it has the same settings.
- The Start menu entry runs a copy of the program named `FlyingVacuums.exe`. Windows opens every `.scr` file with
  `/S`, which drops a shortcut's own arguments, so a shortcut to the `.scr` would always start the screen saver.
- A running program can't delete itself, so uninstall moves the program to `%TEMP%`
  (`FlyingVacuums-uninstalled.scr`, at most one), where Windows' clean-up removes it.
- The installed copy has the "downloaded from the internet" mark removed, so starting its settings doesn't ask for
  permission every time.
- The host is published as one self-contained file (about 63 MB) so nothing else needs installing. `Install.ps1`
  publishes it next to a repository build first (it needs the .NET 10 SDK); `tools\Make-Release.ps1` puts it in the
  release zips. Without it, the screen saver installs and works alone.
- To replace a running host, `/install` asks it to close first (a named event) and waits up to 5 seconds.

## Channels

| Channel | Status | How |
|---|---|---|
| Scripts | now | `install\Install.ps1` and `install\Uninstall.ps1` find the right build and call `/install` or `/uninstall`. |
| GitHub release | now | `tools\Make-Release.ps1` builds, tests and makes a zip for ARM64 and for x64, each with the scripts. They are attached to a release by hand. |
| Setup program | later | A per-user Inno Setup wrapper (`PrivilegesRequired=lowest`) that runs `/install /quiet` and registers `/uninstall /quiet`. |
| winget | later | A manifest pointing at that setup program on GitHub releases, with `Scope: user` and silent switches. To check first: `winget list` did not show the entry made by `/install`, though Windows' own program list does. A winget manifest's `AppsAndFeaturesEntries` may be what ties them together. |
| Microsoft Store | later, needs a test first | Two ways: an MSIX package, or the signed setup program, which the Store also accepts for Win32 apps. MSIX installs to a read-only, virtualized folder, and it is not known yet whether Windows will run a screen saver from there. Try a test submission early. |

Also needed later:

- Code signing, so SmartScreen and the Store trust the downloads.
- Release builds in CI on GitHub's ARM64 and x64 runners.
