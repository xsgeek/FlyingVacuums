# Art

Original vector art for Before Light Flying Vacuums. Everything here is drawn for this project.

## Files

| Path | What |
|---|---|
| `parts/*.svg` | One file per part. These are the source art. |
| `parts.json` | The part catalogue: id, file, kind, pivot, era. |
| `tools/compose.py` | Builds the first side-view review sheets from the parts. |
| `tools/views3d.py` | Builds the isometric vacuum in simple 3D: the review sheet, the engine's sprites and the preview. |
| `atlas/` | Generated: one body sprite per pose, and `atlas.json` (projection, anchors, rules for the moving parts). |
| `sheets/*.svg`, `sheets/flight-preview.html` | Generated review sheets, and an animated fleet built only from `atlas/`. |

Don't edit generated files; run the scripts from the repository root:

```powershell
python art/tools/views3d.py
python art/tools/compose.py
```

## The isometric vacuum

- True isometric: parallel projection with fixed 30-degree axes. They fly down to the lower right.
- The 3D layout uses x forward (the nozzle), y up and z toward the near side, in the same units as the parts.
- The head is a 3D chrome casting built in `views3d.py`; the bag is a deep, rounded red tartan body.
- The moving parts (wings, jet flames, smoke, headlight beam, cord) are not in the body sprites. `atlas.json` says
  where each attaches and the matrix that draws it.

## Conventions

- **Body parts share one frame.** The hood, wheel, handle, bag and cord coil of a vacuum are drawn where they sit on
  the upright, standing machine:
  - the floor is at y = 600;
  - the nozzle faces right (+x);
  - one unit is one pixel at 100 % scale.

  Drawing them all with no transform puts the vacuum together.
- **Add-on parts have their own frame**, with the pivot at (0, 0): wings, exhaust puff, headlight glow, speed streak.
  - Wings grow upward (−y) from a root along the x axis, with the leading edge at +x.
  - A wing flaps by bending about its root.
- **Kinds**, as in `docs/design.md`:
  - `sprite`: rigid; it only moves, turns and scales;
  - `bend-strip`: a mesh bent by a phase (wings, bag);
  - `curve`: a strip along control points (the cord in flight).
- **Only what the engine supports:**
  - `path`, `rect`, `circle` and `ellipse`;
  - solid fills, linear and radial gradients, repeating patterns (the plaid);
  - strokes.

  No filters, masks or text in parts. Glows are radial gradients.
- **No real brand names, logos or badges.** The board above the 1950s bag and the red medallion are plain on purpose.
