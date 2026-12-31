# Scene format, versions 1 to 4

A **scene** is a screen-saver module made of data: one `scene.json` and a few SVG pictures. No code runs. The saver
plays every module this way, the ones that come with it included: the pictures are baked once, and each frame it moves and
tints copies of them.

**Format 2** adds groups made of several pictures (`parts`), streaks, colours along the way, counts and sizes that suit
any shape of screen, a scene's own speed and density range, drop-down options, fleets of different things (`variants`),
and wings, cords and smoke (`hinge`, `cord`, `trail`). The vacuums (`scenes/vacuums`) use most of it. Keys that need it are marked **(2)**. Format 1 scenes
play as they always did.

**Format 3** adds a floor that goes back to a horizon and slides from side to side (`ground`), copies that go both ways
and face ahead (`both_ways`), a `band` of the screen to keep to, a `shuffle`d lineup, `soft` pictures, and room for more
pictures and variants. The Aquarium (`scenes/aquarium`) uses all of it. Keys that need it are marked **(3)**.

**Format 4** adds visitors that come now and then, on one screen at a time (`rest`), trails that come in bursts, wobble
and vary, such as a diver's breath, and joints that `swing`. The Aquarium's diver uses all of it. Keys that need it are marked **(4)**.

For a new scene, use the lowest format that has what it needs: 0.3.0 and older savers cannot play format 3, and 0.4.0
cannot play format 4.

**What to reach for:**

| You want | Use |
| --- | --- |
| Stars, sparks, a tunnel | `radiate`, with `streak` parts and `tints` **(2)** |
| Snow, leaves, rain | `fall` with `sway` |
| Fish, birds, boats that go by | `cross` or `drift`, with `both_ways` **(3)**, `depth`, and `"spread": "even"` **(2)** |
| Many different kinds of a thing | `variants` **(2)**, with `"lineup": "shuffle"` **(3)** |
| Tails, fins, flags, weeds | `flap` or `bend` on a part |
| Knees, elbows, flippers, pendulums | `swing` on a part **(4)** |
| Wings and cords in the isometric view | `hinge`, `cord` **(2)** |
| Smoke, exhaust, a wake | `trail` **(2)** |
| Breath, puffs, bubbles in bursts | `trail` with `bursts`, `wobble`, `vary` **(4)** |
| A floor that goes back to a horizon and slides | `ground` **(3)** |
| Something that turns up now and then, one at a time | `cross` with `rest` **(4)** |
| A slider for how many | `"count": "$key"` **(2)** |

A complete example of the newest parts is near the end, under "Worked example".

To make a scene by hand, start with the step-by-step guide, [Make a module by hand](https://github.com/xsgeek/FlyingVacuums/wiki/Make-a-Module-by-Hand);
this page is the reference.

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
| `format` | `1`, `2`, `3` or `4`. |
| `id` | 3 to 32 characters: a lower-case letter, then letters, digits or `-`. Not the id of a module that comes with the saver (`vacuums`, `starfield`, `starfield-warp`, `star-field-ii`, `quiet-snow`, `aquarium`). Submitting a scene with the id of a draft replaces the draft. |
| `name` | What people see, 1 to 40 characters. |
| `description` | One or two sentences, up to 240 characters. |
| `sky` | Optional. A colour, `"#rrggbb"` or `"#rgb"`, or `["#top", "#bottom"]` for a gradient. Black if left out. |
| `pictures` | 1 to 16 pictures, **(3)** or 96: `id` (a lower-case name) and `file` (a `.svg` file name in the scene's folder). **(3)** `"soft": true` marks a blur or a glow, which may be drawn much larger than the rest without making every picture's baked copy bigger. |
| `ground` | **(3)** Optional. The floor that the `ground` motion lies on, below. |
| `speed`, `density` | **(2)** Optional. The scene's own range for the two options every scene has, below. |
| `options` | Optional, up to 4. Settings people can change, besides `speed` and `density`, which every scene has. |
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

- `"speed": { "affects": "motion" }`: the speed option changes how fast things travel, but not their animations, so
  wings beat the same at any speed. The default is `"all"`.
- `"density": false` leaves the density option out, for a scene that has a better way to choose how many.

**(2)** An option can be a drop-down instead of a number:

`{ "key": "style", "label": "Flight", "choices": [{ "value": "wings", "label": "Wings" }, { "value": "jets", "label": "Jets" }], "default": "wings" }`

2 to 8 `choices`; `value` is a lower-case name, `label` up to 24 characters. A drop-down can only be used by a group's
`lineup_by`.

### Groups

| Key | Range | What it is |
| --- | --- | --- |
| `picture` | | A picture's `id`. Or use `parts`. |
| `parts` | | **(2)** Instead of `picture`: 1 to 16 pictures that move as one, below. |
| `variants` | 2 to 4, **(3)** or 64 | **(2)** Instead of `picture` and `parts`: different things in one group, below. |
| `count` | 1 to 1000 | How many copies at density 1. At most 2000 in the whole scene. **(2)** May be `"$key"`, an option whose `min`, `max`, `step` and `default` are whole numbers; its `max` then counts towards the limits. |
| `low` | 0 to 1000 | **(2)** Optional: the most copies in low mode (a few things at 2 frames a second). 0: none. Without it, half of them. |
| `count_by` | | **(2)** Optional: `"screen"` (default) or `"area"`: `count` is then for a 1600 x 900 screen, and bigger screens get more, by their area. Never fewer than 20 (or `count`, if that is less). |
| `max_count` | 1 to 4000 | **(2)** With `"count_by": "area"`, and needed there: the most copies, at any size and density. |
| `size` | 0.001 to 0.5 | The picture's height, as a share of the screen's height. |
| `size_by` | | **(2)** Optional: `"height"` (default) or `"short_side"`: `size` is then a share of the screen's shorter side, so a monitor on its side doesn't get bigger copies. |
| `units` | 1 to 4096 | **(2)** Optional: how many drawing units one `size` is. With it, `at` and lengths in parts are in drawing units, and a picture is drawn at its own drawing size times `scale`. So pictures drawn to fit together do fit, with no sums. |
| `opacity` | 0 to 1 | Optional, default 1. |
| `depth` | 0.1 to 1 | Optional, default 1. Multiplies size and speed, so far copies are smaller and slower. |
| `spread` | | **(2)** Optional: `"random"` (default) or `"even"`: copies are spaced evenly through the `depth` range and drawn from far to near. A single copy is 0.6 of the way to near. |
| `light` | 0 to 1 | **(2)** Optional: `[far, near]`, darkens far copies. Parts that add light (`additive`) are not darkened. |
| `tint` | | Optional. A colour that multiplies the picture's colours, or two colours each copy mixes between. Draw pictures in white or light colours to tint them well. |
| `additive` | | Optional, default false. True adds light (stars, glows) instead of covering what is behind. |
| `band` | 0 to 1 | **(3)** Optional: `[top, bottom]`, shares of the screen's height: copies start between them. Default `[0, 1]`. |
| `motion` | | How copies move, below. |
| `animations` | | Optional, up to 4, below. |

### Variants (2)

`"variants": [{ "id": "wings", "parts": [...] }, { "id": "jets", "speed": 0.43, "parts": [...] }]`

Each copy is one of the variants. `speed` is optional and replaces the motion's.

- `lineup`: optional, 1 to 8 variants' ids. Which one each copy is, in turn, over and over:
  `["wings", "wings", "jets"]` makes every third one a jet. Without it, each variant in turn.
  **(3)** `"shuffle"`: a random one each time a copy comes in, and no two alike while there are enough variants.
- `lineup_by`: optional, `"$key"` of a drop-down. `lineup` is then an object with a list for each of its choices:
  `{ "wings": ["wings"], "jets": ["jets"], "mix": ["wings", "wings", "jets"] }`.

### Parts (2)

`"parts": [{ "picture": "streak", "scale": 0.45, "streak": [0.003, 0.22] }, { "picture": "star" }]`

The parts of a copy move, turn, fade and take their tint together. They are drawn in order: the first is at the back.

| Key | Range | What it is |
| --- | --- | --- |
| `picture` | | A picture's `id`. |
| `at` | -10 to 10 | Optional, default `[0, 0]`. Where it is, from the copy's middle: `[x, y]`, in the copy's `size` (or in drawing units, with `units`: then 10 times as many as `units` at most). |
| `scale` | 0.01 to 10 | Optional, default 1. The picture's height, as a share of the copy's `size` (with `units`: of its own drawing size). `[x, y]` stretches it. |
| `angle` | -360 to 360 | Optional, default 0. Degrees, clockwise. |
| `opacity` | 0 to 1 | Optional, default 1. Multiplies the group's. |
| `tint` | | Optional. A colour that multiplies the picture's. |
| `additive` | | Optional: true or false; the group's if left out. |
| `low` | | Optional. `false`: not drawn in low mode. |
| `animations` | | Optional, up to 4: any but `bob`. The parts of a copy keep time with each other, so two wings beat together. `"phase"`, 0 to 1, starts one that far into its cycle. A cord can only `fade` or `twinkle`. |
| `plane` | | Optional: `"screen"` (default) or `"floor"`: the picture lies flat in the isometric view. Its x runs forward (down to the right) and its y towards the viewer (down to the left). |
| `hinge`, `cord`, `trail` | | Optional: a wing or a lid, a waving cord, and puffs left behind, below. |
| `streak` | 0 to 2 | Optional, only with `radiate`, and not with `angle`. `[length at the centre, length at the end]`, in the measure `speed` uses. The picture is turned along the way the copy moves and stretched to that length. Draw it with its front at x = 0 and its tail to the left (`viewBox="-100 -4 100 8"`). |

These are plain numbers: no ranges and no `"$key"`, except in `animations`. A part has at most one of `streak`, `plane`,
`hinge`, `cord` and `trail`.

**The view.** `floor` and `hinge` use the one isometric view the art is drawn in: forward is down to the right at 30
degrees, the near side is down to the left, and up is up. A scene that uses neither has no view.

#### `hinge`

`{ "side": "near", "lift": 18, "beat": 40, "rate": 1.6 }`

The picture's x axis (y = 0) is the hinge and points forward. The picture's upper side reaches out to the `side`:
`"near"` or `"far"`.

| Key | Range | What it is |
| --- | --- | --- |
| `lift` | -90 to 90 | Its middle position in degrees: 0 is level, 90 straight up. |
| `beat` | 0 to 90 | How far it swings each way, in degrees. Default 0. |
| `rate` | 0 to 10 | Beats a second. Default 1. |

For a soft wing, add a `bend` with the same rate and `"phase": 0.25`: its tip then follows a little behind.

#### `cord`

`{ "to": [-178.2, -63.7], "sag": -5.3, "wave": [10, 15.8], "waves": 1.4, "rate": 1.3, "end": "plug", "end_scale": 0.8165 }`

The part's picture is laid along a curve from `at`. Draw it as a short straight length that is the same all along x.

| Key | Range | What it is |
| --- | --- | --- |
| `to` | -10 to 10 sizes | Where the far end is at rest, from `at`. |
| `sag` | -10 to 10 sizes | How far its middle hangs below the straight line. Less than 0 is above. Default 0. |
| `wave` | 0 to 10 sizes | `[sideways, up and down]`: how far the far end swings. The near end stays put. Default none. |
| `waves` | 0 to 3 | How many waves fit along it. Default 1. |
| `rate` | 0 to 10 | Waves a second. Default 1. |
| `end` | | Optional: a picture's `id`, put on the far end and turned along the cord. |
| `end_scale` | 0.01 to 10 | Its scale. Default 1. |

A cord counts as 6 pictures drawn, and its `end` as one more.

#### `trail`

`{ "count": 4, "rate": 1.5, "from": [-106, -69], "to": [-290, -200], "scale": [0.286, 0.776], "opacity": [0.8, 0.15] }`

Copies of the picture move from `from` to `to`, evenly spaced, and start again.

| Key | Range | What it is |
| --- | --- | --- |
| `count` | 1 to 16 | How many there are at once. |
| `rate` | 0 to 10 | New ones a second. |
| `from`, `to` | -10 to 10 sizes | Where they start and end, from `at`. |
| `scale` | 0.01 to 10 | `[start, end]`. Default 1. |
| `opacity` | 0 to 1 | `[start, end]`. Default 1 to 0. |
| `phase` | 0 to 1 | Starts this trail that far between two puffs, so that two trails can take turns. Default 0. |
| `bursts` | | **(4)** Optional: `{ "every": 4.6, "lasts": 1.9 }`, in seconds: puffs only start in the first 1.9 seconds of every 4.6. `every` is 0.5 to 600. |
| `wobble` | 0 to 10 sizes | **(4)** How far puffs swing from side to side, each in its own time. Default 0. |
| `vary` | 0 to 0.9 | **(4)** Puffs are up to this share smaller than `scale`, each by its own amount. Default 0. |

Puffs move with the copy they belong to. For puffs that stay where they were let out, as bubbles or smoke do, let `to` go
back as far as the copy travels in a puff's life, which is `count` / `rate` seconds.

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
| `cross` **(2)** | `speed`, `angle`, as in `drift` | Straight across and off the screen, then back in somewhere else along the edges it flies away from. It leaves by one `size` first, so keep the art within one `size` of its middle. |
| `ground` **(3)** | `from`, `to` (0 to 1.5, shares of the screen's height) | Lies on the scene's `ground`, between those two lines. Copies are placed evenly and drawn from far to near. Not with `depth`, `spread` or `band`. |

**(3)** `drift` and `cross` also take `"both_ways": true`: about half the copies go the other way across, and are drawn as
in a mirror. Draw the picture facing the way `angle` points.

**(4)** `cross` also takes `"rest": [60, 180]`, for a visitor, in a group with `"count": 1`. It crosses the screen once, then
nobody comes for that many seconds (1 to 3600), picked anew each time. Its trails leave the screen before it counts as gone.
The first one comes sooner, within the shorter of the two. With several monitors there is one visitor on all of them
together, on a different one each time by chance. The `speed` option does not change the rest. With `variants` and
`"lineup": "shuffle"`, each visitor is a different one.

#### The ground (3)

`"ground": { "horizon": 0.755, "pan": 0.25, "pan_period": 100 }`

| Key | Range | What it is |
| --- | --- | --- |
| `horizon` | 0 to 0.95 | Where the floor would vanish, as a share of the screen's height. Copies must lie below it. |
| `pan` | 0 to 1 | How far the floor slides each way, in screen heights, at the bottom edge. Default 0. |
| `pan_period` | 5 to 3600 | Seconds to go there and back. Default 90. |

A copy has its full `size` at the bottom edge of the screen, and gets smaller towards the horizon. Everything on the
ground slides together, near things further than far ones, so no part of it stays in one place on the screen.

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
| `bob` **(2)** | `rate`, `height` (0 to 0.2, screen heights) | Rises and falls. For groups only. |
| `swing` **(4)** | `rate`, `degrees` (0 to 180) | Turns back and forth about its middle (x = 0, y = 0 of the picture), by `degrees` each way, like a knee or a pendulum. |
| `flicker` **(2)** | `rate`, `depth` (0 to 0.9) | Stretches and shrinks the picture along its x, unevenly, like a flame. For parts only. |

A group or part has at most one `bend` or `flap`; a part's own takes the place of its group's.

## Pictures

Each picture is an SVG file of at most 256 KB, and 512 KB in all. The pictures are drawn by Direct2D, so keep to plain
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

## Worked example: a visitor with joints and bubbles (4)

A turtle crosses now and then, from either side, paddling with a flipper that turns at its shoulder and breathing out
bubbles that rise from where they were let out.

```json
{
  "format": 4,
  "id": "turtle-visit",
  "name": "Turtle Visit",
  "description": "A quiet blue sea, and now and then a turtle that paddles by.",
  "sky": ["#1f86b4", "#06304f"],
  "pictures": [
    { "id": "turtle", "file": "turtle.svg" },
    { "id": "flipper", "file": "flipper.svg" },
    { "id": "bubble", "file": "bubble.svg" }
  ],
  "density": false,
  "groups": [
    {
      "count": 1,
      "low": 0,
      "size": 0.16,
      "units": 100,
      "band": [0.3, 0.6],
      "motion": { "type": "cross", "speed": 0.06, "angle": [-2, 2], "both_ways": true, "rest": [20, 60] },
      "animations": [{ "type": "bob", "rate": 0.1, "height": 0.015 }],
      "parts": [
        { "picture": "turtle" },
        { "picture": "flipper", "at": [18, 8], "angle": -35, "animations": [{ "type": "swing", "rate": 0.35, "degrees": 25 }] },
        { "picture": "bubble", "at": [56, -10],
          "trail": { "count": 12, "rate": 3, "from": [0, 0], "to": [-150, -375], "scale": [0.4, 1.2], "opacity": [0.9, 0.6],
                     "bursts": { "every": 6, "lasts": 1.5 }, "wobble": 5, "vary": 0.5 } }
      ]
    }
  ]
}
```

```
turtle.svg   <svg xmlns="http://www.w3.org/2000/svg" viewBox="-50 -30 110 60"><circle cx="46" cy="-6" r="11" fill="#7fae5a"/><circle cx="50" cy="-9" r="2" fill="#10202a"/><path d="M-42 8C-34 -30 28 -32 38 6C20 16 -24 18 -42 8Z" fill="#4d7a3a"/></svg>
flipper.svg  <svg xmlns="http://www.w3.org/2000/svg" viewBox="-44 -10 52 24"><path d="M4 -6C-14 -8 -34 -2 -42 10C-24 12 -6 10 4 6Z" fill="#7fae5a"/></svg>
bubble.svg   <svg xmlns="http://www.w3.org/2000/svg" viewBox="-6 -6 12 12"><circle cx="0" cy="0" r="5" fill="#ffffff" fill-opacity="0.25" stroke="#ffffff" stroke-width="1"/></svg>
```

- **Joints:** draw a moving part with its joint at `0 0`, and put that point on the body with `at`. `swing` turns it there. For a
  leg with a knee, use two parts; opposite legs get `"phase"` 0 and 0.5.
- **Bubbles that stay where they were let out:** one screen height is `units` / `size` = 100 / 0.16 = 625 units. A puff lives
  `count` / `rate` = 12 / 3 = 4 seconds, in which the turtle goes 0.06 x 4 x 625 = 150 units, so `to` goes back 150.
- **Seeing it:** the picture `submit_module` answers with is taken 5 seconds in, when a visitor is seldom there. To look at its
  drawing first, submit a trial with `"motion": { "type": "still" }`, then the real one under the same id.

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
most 128 files; the limits below count what is really inside.

## Limits

| What | Limit |
| --- | --- |
| scene.json | 64 KB |
| A picture | 256 KB; 512 KB in all |
| Pictures | 16; 96 from format 3 |
| Groups | 16 |
| Copies | 1000 a group, 2000 a scene, at density 1 |
| Pictures drawn | 4000 a scene: each group's most copies (`count` at the highest density, or `max_count`) times the pictures in its biggest variant. A cord counts as 6 and its `end` as one more; a trail as its `count` |
| Parts | 16 a group or variant |
| Variants | 4 a group; 64 from format 3 |
| Options | 4, besides speed and density |
| Animations | 4 a group or part |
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
