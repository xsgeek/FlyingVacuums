# Art

Original vector art for Before Light Flying Vacuums. Everything here is drawn for this project.

## Files

| Path | What |
|---|---|
| `parts/*.svg` | One file per part. These are the source art. |
| `parts.json` | The part catalogue: id, file, kind, pivot, era. |
| `tools/compose.py` | Builds the review sheets from the parts. |
| `sheets/*.svg` | Generated review sheets. Don't edit them; run the script. |

```powershell
python art/tools/compose.py   # from the repository root
```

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
- **No real brand names, logos or badges.** The board above the 1950s bag is plain on purpose.
