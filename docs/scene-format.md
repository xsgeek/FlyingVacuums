# Scene format, versions 1 and 2

A **scene** is a screen-saver module made of data: one `scene.json` and a few SVG pictures. No code runs. The saver
draws a scene the same way it draws its built-in modules: the pictures are baked once, and each frame it moves and
tints copies of them.

**Format 2** adds groups made of several pictures (`parts`), streaks, colours along the way, counts and sizes that suit
any shape of screen, and a scene's own speed and density range. Keys that need it are marked **(2)**. Format 1 scenes
play as they always did. For a new scene, use 2.

An AI agent makes a scene through the host's MCP tools:

1. `get_module_format`: this guide and the Star Field II example.
2. `submit_module`: sends `scene.json` and the pictures. The host checks them, plays the scene off screen for a
   minute, and answers with a report and a picture. Fix what the report says and submit again.
3. `preview_module`: opens the scene in a window on the person's screen, with **Approve** and **Reject**. Only the
   person can press them. An approved scene is added to the module list; `list_drafts` shows what they chose.

## scene.json

```json
{
  "format": 1,
  "id": "star-field-ii",
  "name": "Star Field II",
  "description": "Stars stream out from the centre and turn clockwise around it as they go.",
  "sky": "#000000",
  "pictures": [{ "id": "star", "file": "star.svg" }],
  "options": [{ "key": "swirl", "label": "Swirl", "min": 0, "max": 90, "step": 1, "default": 20 }],
  "groups": [
    {
      "picture": "star",
      "count": 400,
      "size": [0.0033, 0.0078],
      "opacity": [0.5, 1],
      "additive": true,
      "motion": { "type": "radiate", "speed": 0.22, "grow": 1.33, "swirl": "$swirl" }
    }
  ]
}
```

| Key | What it is |
| --- | --- |
| `format` | `1` or `2`. |
| `id` | 3 to 32 characters: a lower-case letter, then letters, digits or `-`. Not the id of a built-in module (`vacuums`, `starfield`, `starfield-warp`, `star-field-ii`, `quiet-snow`). Submitting a scene with the id of a draft replaces the draft. |
| `name` | What people see, 1 to 40 characters. |
| `description` | One or two sentences, up to 240 characters. |
| `sky` | Optional. A colour, `"#rrggbb"` or `"#rgb"`, or `["#top", "#bottom"]` for a gradient. Black if left out. |
| `pictures` | 1 to 16 pictures: `id` (a lower-case name) and `file` (a `.svg` file name in the scene's folder). |
| `speed`, `density` | **(2)** Optional. The scene's own range for the two options every scene has, below. |
| `options` | Optional, up to 4. Number settings people can change, besides `speed` and `density`, which every scene has. |
| `groups` | 1 to 16 groups. Each draws `count` copies of one picture. Groups are drawn in order: the first is at the back. |

Unknown keys are errors, so a misspelling is caught.

### Numbers

Most values in a group take any of three forms:

- a number: `0.2`
- a range, `[low, high]`: each copy picks its own value in it once, so copies differ
- `"$key"`: the value of an option now, so people can change it in the settings (the option's range must fit within
  the value's range)

### Options

`{ "key": "swirl", "label": "Swirl", "min": 0, "max": 90, "step": 1, "default": 20 }`. `key` is a lower-case name
(letters, digits, `_`); `label` is what people see, up to 24 characters.

Every scene also has:

- `speed`, from 0.25 to 4 (default 1), which scales all motion and animation
- `density`, from 0.25 to 2 (default 1), which scales every group's count

**(2)** A scene can change these ranges: `"density": { "min": 0.25, "max": 4, "step": 0.05, "default": 1 }`. Leave out
what stays the same. `speed` may be from 0.05 to 10, `density` from 0.05 to 4.

### Groups

| Key | Range | What it is |
| --- | --- | --- |
| `picture` | | A picture's `id`. Or use `parts`. |
| `parts` | | **(2)** Instead of `picture`: 1 to 8 pictures that move as one, below. |
| `count` | 1 to 1000 | How many copies at density 1. At most 2000 in the whole scene. |
| `count_by` | | **(2)** Optional: `"screen"` (default) or `"area"`: `count` is then for a 1600 x 900 screen, and bigger screens get more, by their area. Never fewer than 20 (or `count`, if that is less). |
| `max_count` | 1 to 4000 | **(2)** With `"count_by": "area"`, and needed there: the most copies, at any size and density. |
| `size` | 0.001 to 0.5 | The picture's height, as a share of the screen's height. |
| `size_by` | | **(2)** Optional: `"height"` (default) or `"short_side"`: `size` is then a share of the screen's shorter side, so a monitor on its side doesn't get bigger copies. |
| `opacity` | 0 to 1 | Optional, default 1. |
| `depth` | 0.1 to 1 | Optional, default 1. Multiplies size and speed, so far copies are smaller and slower. |
| `tint` | | Optional. A colour that multiplies the picture's colours, or two colours each copy mixes between. Draw pictures in white or light colours to tint them well. |
| `additive` | | Optional, default false. True adds light (stars, glows) instead of covering what is behind. |
| `motion` | | How copies move, below. |
| `animations` | | Optional, up to 4, below. |

### Parts (2)

`"parts": [{ "picture": "streak", "scale": 0.45, "streak": [0.003, 0.22] }, { "picture": "star" }]`

The parts of a copy move, turn, fade and take their tint together. They are drawn in order: the first is at the back.

| Key | Range | What it is |
| --- | --- | --- |
| `picture` | | A picture's `id`. |
| `at` | -10 to 10 | Optional, default `[0, 0]`. Where it is, from the copy's middle: `[x, y]`, in the copy's `size`. |
| `scale` | 0.01 to 10 | Optional, default 1. The picture's height, as a share of the copy's `size`. |
| `angle` | -360 to 360 | Optional, default 0. Degrees, clockwise. |
| `opacity` | 0 to 1 | Optional, default 1. Multiplies the group's. |
| `streak` | 0 to 2 | Optional, only with `radiate`, and not with `angle`. `[length at the centre, length at the end]`, in the measure `speed` uses. The picture is turned along the way the copy moves and stretched to that length. Draw it with its front at x = 0 and its tail to the left (`viewBox="-100 -4 100 8"`). |

These are plain numbers: no ranges and no `"$key"`.

### Motions

Speeds are in screen heights a second, before `speed` and `depth`.

| `type` | Keys | What it does |
| --- | --- | --- |
| `still` | | Copies stay where they start, spread over the screen. |
| `drift` | `speed` (0 to 2), `angle` (-360 to 360, degrees: 0 is right, 90 is down) | Straight lines, wrapping round the edges. |
| `fall` | `speed` (0 to 2), `sway` (0 to 0.5), `sway_rate` (0 to 5, a second) | Down the screen, swaying side to side; a new copy starts at the top. |
| `orbit` | `speed` (-360 to 360, degrees a second; positive is clockwise), `radius` (0 to 1, screen heights) | Circles round the centre. |
| `wander` | `speed` (0 to 2), `turn` (0 to 720, degrees a second at most) | Curving paths, wrapping round the edges. |
| `path` | `speed` (0 to 2), `points` (2 to 32 `[x, y]`, shares of the screen from -0.5 to 1.5), `closed` (default true) | Along a line through the points, at even speed. |
| `radiate` | `speed` (0 to 2), `grow` (0.1 to 10, the size at the edge compared with at the centre), `swirl` (-360 to 360, degrees a second; positive is clockwise) | Out from the centre, fading in; a new copy starts near the centre. |

**(2)** `radiate` also takes:

- `until`: how far copies go. `"corner"` (default): as far as the corners, in every direction. `"edge"`: to the edge
  of the screen in their own direction. With `"edge"`, `speed` and `streak` are shares of the distance from the centre
  to a corner, so a trip takes about as long on any shape of screen.
- `tints`: 2 to 4 colours a copy passes through on its way out, evenly spaced. They multiply `tint`.

### Animations

Rates are cycles a second, before `speed`. Each copy starts at its own point in the cycle.

| `type` | Keys | What it does |
| --- | --- | --- |
| `spin` | `speed` (-720 to 720, degrees a second) | Turns. |
| `pulse` | `rate` (0 to 10), `depth` (0 to 0.9) | Grows and shrinks by `depth` of its size. |
| `fade` | `rate`, `depth` (0 to 1) | Fades by `depth` and back. |
| `twinkle` | `rate`, `depth` (0 to 1) | Fades unevenly, like a star. |
| `bend` | `rate`, `depth` (0 to 1), `waves` (0 to 3, default 0.5) | Waves the picture from side to side, more towards its bottom; the top (y = 0 of the viewBox) stays put. |
| `flap` | `rate`, `depth`, `waves` | The same along x: the left edge (x = 0) stays put. For wings and flags. |

A group has at most one `bend` or `flap`.

## Pictures

Each picture is an SVG file of at most 64 KB, and 512 KB in all. The pictures are drawn by Direct2D, so keep to plain
shapes:

- Elements: `svg`, `g`, `defs`, `path`, `rect`, `circle`, `ellipse`, `line`, `polyline`, `polygon`,
  `linearGradient`, `radialGradient`, `stop`, `clipPath`, `title`, `desc`.
- Attributes: geometry, `fill`, `stroke` and their `-opacity`, `-width` and similar, `opacity`, `transform`,
  gradient attributes, `id`, `class`, `style`, and `data-*`. A `url(...)` or `href` may only point inside the file
  (`url(#glow)`).
- Not allowed: scripts, `image`, `use`, `foreignObject`, `text`, `style` elements, a DOCTYPE or entities, and any link out
  of the file.
- The root `svg` element needs a `viewBox` (width and height up to 4096). The picture is placed by the centre of its
  viewBox for most motions; put the shape's middle at `0 0` (for example `viewBox="-16 -16 32 32"`) so it turns and
  grows about its middle.

Original art only: no logos, brands or characters that belong to someone else.

## Sharing a module

A module is shared as a **zip** with `scene.json` and its pictures, at the top of the zip or together in one folder. A
`README` or `LICENSE` (`.txt`, `.md` or no extension) may be there too and is ignored. Anything else is refused.

```
quiet-snow.zip
  scene.json
  flake.svg
```

People add it from the tray menu (**Add a module…**) or by putting it in `%LOCALAPPDATA%\FlyingVacuums\modules`. It
goes through the same checks, test run and approval as a scene from an AI agent. The zip may be up to 4 MB, with at
most 64 files; the limits below count what is really inside.

## Limits

| What | Limit |
| --- | --- |
| scene.json | 64 KB |
| A picture | 64 KB; 512 KB in all |
| Pictures | 16 |
| Groups | 16 |
| Copies | 1000 a group, 2000 a scene, at density 1 |
| Pictures drawn | 4000 a scene: each group's most copies (`count` at the highest density, or `max_count`) times its parts |
| Parts | 8 a group |
| Options | 4, besides speed and density |
| Animations | 4 a group |
| Path points | 32 |

The test run also checks that the scene starts, that every frame is sound, and that Direct2D can read every picture.
It reports the processor time a frame; a scene should stay well under 1 ms.

## Errors

Errors give the place in scene.json as a path, then what is wrong:

```
groups[0].count: must be from 1 to 1000 (it is 5000)
groups[0].motion.swirl: there is no option 'spin'
pictures/star.svg: '<script' is not allowed in a scene's pictures
```
