# Measurements

What Before Light Flying Vacuums costs while it plays: processor, memory and GPU, for each module and mode.
[`tools/measure.ps1`](../tools/measure.ps1) makes these tables; run it to measure your own machine.

```powershell
pwsh -File tools\measure.ps1 -Seconds 60              # each case in a 1280 x 720 window
pwsh -File tools\measure.ps1 -Fullscreen -Seconds 120 # the real saver on every monitor, and Mystify to compare
```

How to read the columns:

- **Processor** is the share of *one* core: 100 would be one core busy all the time.
- **Working set** is the memory the saver holds in RAM now; **private** is what it has committed, most of it the
  graphics driver's, mapped but not touched.
- **GPU 3D** is the saver's share of the GPU's 3D engine; **whole GPU 3D** is everything on the GPU at the same time
  (the desktop, the browser, other programs), as a check against **idle**.
- **GPU dedicated** is the GPU memory it holds: the art atlas and the swap chains.
- **fps**, **processor ms a frame** and **instances** come from the saver's own log.
- The first 15 seconds of each case (start-up and the one-off art bake) are left out.

## In a window

2026-12-18. ARM64 build, Windows 11 on ARM64, a 20-core processor and an NVIDIA RTX-class GPU. Each case for
60 seconds in a 1280 x 720 window (`/w`), on a desktop in use.

| Case | Processor, % of a core | Working set MB | Private MB | GPU 3D % | GPU dedicated MB | GPU shared MB | Whole GPU 3D % | fps | Processor ms a frame | Instances |
|---|---|---|---|---|---|---|---|---|---|---|
| idle (nothing running) | 0 | 0 | 0 | 0 | 0 | 0 | 5.37 |  |  |  |
| Before Light Flying Vacuums | 2.39 | 8.29 | 63.73 | 3.32 | 20.7 | 1.2 | 8.12 | 30 | 0.286 | 431 |
| Star Field | 2.32 | 7.47 | 56.9 | 3.3 | 15.8 | 1.7 | 7.99 | 30.1 | 0.216 | 256 |
| Star Field Warp | 1.92 | 7.22 | 57.5 | 3.15 | 15.8 | 1.7 | 7.26 | 30.1 | 0.199 | 512 |
| Star Field II (a scene) | 1.75 | 7.25 | 56 | 3.32 | 15.8 | 1 | 7.8 | 30.1 | 0.217 | 400 |
| Quiet Snow (a scene) | 2.32 | 7.99 | 56.93 | 3.09 | 16.5 | 1 | 8.1 | 30.1 | 0.26 | 311 |
| Cycle (1 minute each) | 2.29 | 7.93 | 63.4 | 3.23 | 20.7 | 2 | 8.02 | 30.1 | 0.225 | 431 |
| Low (the vacuums) | 0.24 | 8.97 | 63.72 | 0.25 | 20.7 | 1.2 | 5.47 | 2 | 0.521 | 37 |
| Black | 0 | 3 | 8.9 | 0 | 0 | 0 | 5.45 |  |  |  |

What it shows:

- **Processor:** at full, about 2 % of one core, which is about 0.1 % of this processor. Each frame takes about a
  quarter of a millisecond of processor time, whatever the module. Low is a tenth of that; black is nothing.
- **Memory:** after start-up the saver holds about 8 MB. Private bytes stay near 60 MB: that is the graphics driver's
  committed memory, mapped once and not touched. Black lets the device go and drops to 9 MB.
- **GPU:** about 3 % of the 3D engine at full, a quarter of a percent in low, nothing in black. It holds 16 to 21 MB of
  GPU memory for a window this size (more on big screens: the swap chains grow with the pixels). Black holds none.
- **Scenes cost the same as C++ modules.** Some modules were still C++ then; a module made of data played as cheaply.

## Full screen, and Mystify

2026-12-18. The same machine, with two monitors. Each case for 120 seconds as the real saver (`/s`) on both monitors,
and Windows' own Mystify (`Mystify.scr /s`) to compare. No case was ended early.

| Case | Processor, % of a core | Working set MB | Private MB | GPU 3D % | GPU dedicated MB | GPU shared MB | Whole GPU 3D % | fps | Processor ms a frame | Instances |
|---|---|---|---|---|---|---|---|---|---|---|
| idle (nothing running) | 0 | 0 | 0 | 0 | 0 | 0 | 4.69 |  |  |  |
| Before Light Flying Vacuums | 3.71 | 9.83 | 68.78 | 4.15 | 98.5 | 1.4 | 7.6 | 30.1 | 0.368 | 862 |
| Star Field | 3.18 | 9.98 | 57.9 | 4.06 | 89 | 2.3 | 7.11 | 30.1 | 0.286 | 2400 |
| Star Field Warp | 3.79 | 10.86 | 57.85 | 4.98 | 89 | 2.3 | 8.07 | 30.1 | 0.441 | 4800 |
| Star Field II (a scene) | 3.56 | 9.84 | 56.9 | 4.28 | 89.4 | 1.2 | 7.23 | 30.1 | 0.351 | 800 |
| Quiet Snow (a scene) | 3.82 | 9.5 | 57.4 | 5.53 | 90 | 1.1 | 8.62 | 30.1 | 0.368 | 622 |
| Cycle (1 minute each) | 3.8 | 13.74 | 63.26 | 4.33 | 98.5 | 2.6 | 7.43 | 30.1 | 0.402 | 1630 |
| Low (the vacuums) | 0.49 | 9.67 | 67.43 | 0.24 | 57.2 | 1.1 | 3.86 | 2 | 0.26 | 37 |
| Black | 0.03 | 5.06 | 9.21 | 0 | 0 | 0 | 3.63 |  |  |  |
| Mystify (Windows) | 5.02 | 50.53 | 164.83 | 7.98 | 162.7 | 2.5 | 17.45 |  |  |  |

What it shows:

- **Two big screens cost little more than one window.** The processor stays under 4 % of one core (under 0.4 ms a
  frame, for both monitors together) and the working set about 10 MB. Instances are counted over both monitors.
- **GPU memory is what grows with the screen:** about 90 to 100 MB at full, nearly all of it the two swap chains.
  Black lets it all go.
- **Against Mystify,** Windows' own lines: the saver uses about three quarters of its processor time, a fifth of its
  working set, half its GPU 3D time and about 60 % of its GPU memory, while drawing far more.
- **Low** is about an eighth of full on the processor and a twentieth on the GPU; **black** is nothing on either.
- The "whole GPU" column is the GPU's 3D engines summed, with the desktop and other programs in it; next to idle it
  shows what the saver adds.

## Model speed with the saver on

Still to measure: how fast a local AI model runs with the saver playing, in low and in black, against nothing running.
That is the point of the low and black modes. It needs the machine's own model jobs, so it is run by hand.
