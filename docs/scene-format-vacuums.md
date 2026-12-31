# Proposed: the scene format for Flying Vacuums

**For review. Nothing here is built yet.** These are the keys that [scene-format.md](scene-format.md) needs so that
the vacuums can be a scene like the others. Once they work, they move into that guide and this file goes away. The
guide is what the host gives to AI agents, so it only describes what works.

They join **format 2**, which no release has yet, so there is no format 3. Everything stays optional: a scene that
uses none of this looks the same as before. As now, there is no code, every number has a range and every list a limit.

## The whole scene

| Key | Range | What it is |
| --- | --- | --- |
| `speed.affects` | | `"all"` (default) or `"motion"`: the speed option then changes how fast things travel, but not their animations. The wings beat the same at any speed. |
| `density` | | `false` leaves the density option out, for a scene that has a better way to choose how many. |

### Drop-down options

`{ "key": "style", "label": "Flight", "choices": [{ "value": "wings", "label": "Wings" }, ...], "default": "mix" }`

`choices` replaces `min`, `max` and `step`. 2 to 8 choices; `value` is a lower-case name, `label` up to 24 characters.
A drop-down can only be used by `lineup_by`, below.

## Groups

| Key | Range | What it is |
| --- | --- | --- |
| `count` | 1 to 1000 | May now be `"$key"`, an option whose `min`, `max`, `step` and `default` are whole numbers. The option's `max` counts towards the limits. |
| `low` | 0 to 1000 | The most copies in low mode (a few things at 2 frames a second). 0: none. Without it, half of them, as now. |
| `units` | 1 to 4096 | How many drawing units one `size` is. With it, `at` and lengths in parts are in drawing units, and a picture is drawn at its own drawing size times `scale`. So pictures drawn to fit together do fit, with no sums. |
| `spread` | | `"random"` (default) or `"even"`: copies are spaced evenly through the `depth` range and drawn from far to near. A single copy is 0.6 of the way to near. |
| `light` | 0 to 1 | `[far, near]`: darkens far copies. Parts that add light (`additive`) are not darkened. |
| `variants` | 2 to 4 | Different things in one group, below. Replaces `picture` and `parts`. |
| `lineup` | 1 to 8 | Which variant each copy is, in turn, over and over: `["wings", "wings", "jets"]` makes every third one a jet. |
| `lineup_by` | | `"$key"`, a drop-down. `lineup` is then an object with a list for each of its choices. |

A variant is `{ "id": "wings", "speed": 0.23, "parts": [...] }`. `speed` is optional and replaces the motion's.

### A new motion: `cross`

`{ "type": "cross", "speed": 0.23, "angle": 30 }`. Flies straight across and off the screen, then comes back in
somewhere else along the edges it flies away from. `drift` wraps round instead, so the same copy keeps the same line.
`speed` is 0 to 2 and `angle` -360 to 360, as in `drift`. It leaves by one `size` before it comes back, so keep the
art within one `size` of its middle.

### A new animation: `bob`

`{ "type": "bob", "rate": 0.127, "height": 0.0067 }`. Rises and falls. `rate` is 0 to 10 cycles a second, `height` 0 to
0.2 screen heights. For groups only.

## Parts

At most **16** a group or variant (8 now).

| Key | Range | What it is |
| --- | --- | --- |
| `scale` | 0.01 to 10 | May now be `[x, y]`, to stretch the picture. |
| `tint` | | A colour that multiplies the picture's. |
| `additive` | | True or false; the group's if left out. |
| `low` | | `false`: not drawn in low mode. |
| `animations` | | Up to 4: any but `bob`. The parts of a copy keep time with each other, so two wings beat together. `"phase"`, 0 to 1, starts one that far into its cycle. |
| `plane` | | `"screen"` (default) or `"floor"`: the picture lies flat in the isometric view. Its x runs forward (down to the right) and its y towards the viewer (down to the left). |
| `hinge` | | A wing or a lid, below. |
| `cord` | | A waving cord, below. |
| `trail` | | Puffs left behind, below. |

A part has at most one of `streak`, `plane`, `hinge`, `cord` and `trail`.

**The view.** `floor` and `hinge` use the one isometric view the art is drawn in: forward is down to the right at 30
degrees, the near side is down to the left, and up is up. A scene that uses neither has no view.

### `hinge`

`{ "side": "near", "lift": 18, "beat": 40, "rate": 1.6 }`

The picture's x axis (y = 0) is the hinge and points forward. The picture's upper side reaches out to the `side`:
`"near"` or `"far"`.

| Key | Range | What it is |
| --- | --- | --- |
| `lift` | -90 to 90 | Its middle position in degrees: 0 is level, 90 straight up. |
| `beat` | 0 to 90 | How far it swings each way, in degrees. Default 0. |
| `rate` | 0 to 10 | Beats a second. Default 1. |

For a soft wing, add a `bend` with the same rate and `"phase": 0.25`: its tip then follows a little behind.

### `cord`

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

### `trail`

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

### A new animation for parts: `flicker`

`{ "type": "flicker", "rate": 4.93, "depth": 0.33 }`. Stretches and shrinks the picture along its x, unevenly, like a
flame. `rate` is 0 to 10, `depth` 0 to 0.9 of its length.

## Limits that change

| What | Now | Then | Why |
| --- | --- | --- | --- |
| A picture | 64 KB | 256 KB | The two vacuum bodies are 150 and 165 KB |
| Parts | 8 | 16 | A jet has 11 |

The total for pictures stays 512 KB (the vacuums need about 325), the pictures drawn stay at 4000 (they need 702), and
a scene stays at 4 options.

## The vacuums, written this way

The whole `scenes/vacuums/scene.json`. The positions come from `art/tools/views3d.py`, which will write them here.

```json
{
  "format": 2,
  "id": "vacuums",
  "name": "Before Light Flying Vacuums",
  "description": "A fleet of 1950s vacuum cleaners with satin wings or twin jets, flying over a starry sky.",
  "sky": "#080c1c",
  "pictures": [
    { "id": "star", "file": "star.svg" },
    { "id": "body-wings", "file": "body-wings.svg" },
    { "id": "body-jets", "file": "body-jets.svg" },
    { "id": "wing", "file": "wing-metal.svg" },
    { "id": "flame", "file": "jet-flame.svg" },
    { "id": "puff", "file": "exhaust-puff.svg" },
    { "id": "beam", "file": "headlight-glow.svg" },
    { "id": "rush", "file": "speed-streak.svg" },
    { "id": "cord", "file": "cord.svg" },
    { "id": "plug", "file": "cord-plug.svg" }
  ],
  "speed": { "min": 0.25, "max": 3, "affects": "motion" },
  "density": false,
  "options": [
    {
      "key": "style", "label": "Flight", "default": "mix",
      "choices": [
        { "value": "wings", "label": "Wings" },
        { "value": "jets", "label": "Jets" },
        { "value": "mix", "label": "Mix" }
      ]
    },
    { "key": "count", "label": "Vacuums", "min": 1, "max": 24, "step": 1, "default": 11 }
  ],
  "groups": [
    {
      "picture": "star", "count": 50, "low": 0, "size": 0.00391, "opacity": [0.3, 0.9],
      "motion": { "type": "drift", "speed": 0.00444, "angle": 210 },
      "animations": [{ "type": "fade", "rate": [0.175, 0.334], "depth": 0.4 }]
    },
    {
      "picture": "star", "count": 50, "low": 0, "size": 0.00658, "opacity": [0.3, 0.9],
      "motion": { "type": "drift", "speed": 0.01222, "angle": 210 },
      "animations": [{ "type": "fade", "rate": [0.175, 0.334], "depth": 0.4 }]
    },
    {
      "picture": "star", "count": 50, "low": 0, "size": 0.00924, "opacity": [0.3, 0.9],
      "motion": { "type": "drift", "speed": 0.03556, "angle": 210 },
      "animations": [{ "type": "fade", "rate": [0.175, 0.334], "depth": 0.4 }]
    },
    {
      "count": "$count", "low": 3,
      "size": 0.4889, "units": 1000,
      "depth": [0.32, 1], "spread": "even", "light": [0.62, 1],
      "motion": { "type": "cross", "speed": 0.2333, "angle": 30 },
      "animations": [{ "type": "bob", "rate": 0.1273, "height": 0.00667 }],
      "lineup_by": "$style",
      "lineup": { "wings": ["wings"], "jets": ["jets"], "mix": ["wings", "wings", "jets"] },
      "variants": [
        {
          "id": "wings",
          "parts": [
            {
              "picture": "cord", "at": [-78.81, 30.91],
              "cord": { "to": [-178.2, -63.7], "sag": -5.3, "wave": [10, 15.8], "waves": 1.4, "rate": 1.3, "end": "plug", "end_scale": 0.8165 }
            },
            {
              "picture": "wing", "at": [-102.35, -256], "scale": 0.95, "tint": "#8c8c99",
              "hinge": { "side": "far", "lift": 30, "beat": 40, "rate": 1.6 },
              "animations": [{ "type": "bend", "rate": 1.6, "depth": 0.0872, "waves": 0.26, "phase": 0.25 }]
            },
            { "picture": "body-wings", "animations": [{ "type": "bend", "rate": 0.9, "depth": 0.00996, "waves": 0.717 }] },
            { "picture": "beam", "at": [86.72, -24.72], "scale": 1.2, "plane": "floor", "additive": true },
            {
              "picture": "wing", "at": [-184.38, -208.65],
              "hinge": { "side": "near", "lift": 18, "beat": 40, "rate": 1.6 },
              "animations": [{ "type": "bend", "rate": 1.6, "depth": 0.0872, "waves": 0.26, "phase": 0.25 }]
            }
          ]
        },
        {
          "id": "jets", "speed": 0.4333,
          "parts": [
            {
              "picture": "puff", "at": [94.86, -43.31], "low": false,
              "trail": { "count": 4, "rate": 1.5, "from": [-106.1, -69.4], "to": [-289.9, -200.1], "scale": [0.286, 0.776], "opacity": [0.8, 0.15] }
            },
            {
              "picture": "puff", "at": [-86.16, 61.2], "low": false,
              "trail": { "count": 4, "rate": 1.5, "from": [-106.1, -69.4], "to": [-289.9, -200.1], "scale": [0.286, 0.776], "opacity": [0.8, 0.15], "phase": 0.5 }
            },
            { "picture": "rush", "at": [-99, 40.8], "scale": 1.3, "angle": 30, "opacity": 0.5 },
            { "picture": "rush", "at": [-99, -32.7], "scale": 0.9, "angle": 30, "opacity": 0.4 },
            { "picture": "rush", "at": [-99, -114.3], "scale": 1.4, "angle": 30, "opacity": 0.45 },
            { "picture": "rush", "at": [-99, -179.6], "angle": 30, "opacity": 0.3 },
            {
              "picture": "cord", "at": [-70.94, 45.26],
              "cord": { "to": [-178.2, -63.7], "sag": -5.3, "wave": [10, 15.8], "waves": 1.4, "rate": 1.3, "end": "plug", "end_scale": 0.8165 }
            },
            {
              "picture": "flame", "at": [94.86, -43.31], "scale": [0.85, 1], "angle": 180, "plane": "floor", "additive": true,
              "animations": [{ "type": "flicker", "rate": 4.93, "depth": 0.33 }, { "type": "flap", "rate": 4, "depth": 0.0249, "waves": 1.05 }]
            },
            { "picture": "body-jets", "animations": [{ "type": "bend", "rate": 0.9, "depth": 0.01039, "waves": 0.748 }] },
            { "picture": "beam", "at": [76.86, -43.61], "scale": 1.2, "plane": "floor", "additive": true },
            {
              "picture": "flame", "at": [-86.16, 61.2], "scale": [0.918, 1], "angle": 180, "plane": "floor", "additive": true,
              "animations": [{ "type": "flicker", "rate": 4.93, "depth": 0.33 }, { "type": "flap", "rate": 4, "depth": 0.0249, "waves": 1.05 }]
            }
          ]
        }
      ]
    }
  ]
}
```

## What would differ from today

- **Order of the options:** every scene lists Speed first, so it moves above Flight and Vacuums in the settings window.
- **The farthest vacuums** fly about 4% slower, because one `depth` sets both size and speed.
- **Coming back in:** a far vacuum returns a little sooner, because the distance off screen follows its size.
- **Speed lines** of far jets are darkened rather than faded.
- Saved settings still fit: the same id, keys, values and ranges.
