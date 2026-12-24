# The looks on PQ (C4, `M5`)

How 3D light looks on an HDR10 output: the curves as reference code, their checks, and what made the pictures for the owner's choice. Nothing here is in the engine. The plan: `docs/doperpowers/plans/2026-12-05-p1-c4-frame-pipeline.md`, "Looks on PQ".

| File | What |
|---|---|
| `looks.py` | the three looks with the display's peak as a parameter; at peak 1 they are today's sRGB looks |
| `alternatives.py` | `steady` and `pale`, the other sides of the two questions of taste |
| `checks.py` | tone, hue, range, the sRGB film's middle, a table's size, on grids and random colours; `plots.png` |
| `engine-light.patch` | a debug path for `c5/surface-light` at 8dd1c6961: six views of `PLD_VIEW` that give a frame's parts through `pld-sky-frames` |
| `lamps_light.py` | the same light from the lamps' study (`perf/tools/shadows` on `c5/lamps-study`) |
| `clips.py`, `sheet.py` | the HDR10 clips and the sRGB sheets |

    python checks.py OUT ../../cpp/render/frame/colour/agx.ocio      # numpy, matplotlib, opencolorio
    python clips.py DIR SCENE && python sheet.py DIR                 # numpy, pillow, imageio-ffmpeg

**The engine's light.** The patch adds formula views `debug:radianceHigh` and `debug:radianceLow` (the light as the view transform gets it, 16 bits of log2 over 2^-16 to 2^16), `debug:inkColour`, `debug:inkAlpha`, `debug:drawnLight` and `debug:sceneShare`. From them `looks.py` gives the engine's own `film` frames again within one 8-bit code at every pixel of 16 frames of four scenes. The scenes' sun, sky and fill are those of C5's `sky.py` variants.

## The choices

Proposed: `film`, `vivid` and `soft` of `looks.py`. Two questions are taste, and `alternatives.py` holds the other side of each:

1. `steady`: only what is brighter than a white surface opens, so sunlit surfaces keep the ordinary screen's palette (a white surface at 131 nits, not 171). The slope of its grey falls and then rises again, which the proposed curve's does not. Clips `choice-1-white-*`.
2. `pale`: coloured lamps get as bright but stay as pale as on the ordinary screen. Clip `choice-2-colour-street`.

## What the checks say (2026-12-24)

Nits on a display with graphics white at 203 and a peak of 1,000. Light 0.18 is a grey card, 1 a white surface in the scene's key light.

| Light | 0.18 | 0.5 | 1 | 2 | 4 | 16 | 64 |
|---|---|---|---|---|---|---|---|
| `film` today | 44 | 89 | 123 | 154 | 177 | 194 | 194 |
| **`film`** | 44 | 101 | 171 | 275 | 412 | 703 | 888 |
| `vivid` today | 28 | 93 | 176 | 195 | 200 | 202 | 203 |
| **`vivid`** | 28 | 93 | 193 | 343 | 522 | 818 | 948 |
| `soft` today | 44 | 86 | 118 | 149 | 172 | 195 | 195 |
| **`soft`** | 44 | 96 | 159 | 251 | 373 | 653 | 855 |
| Godot 4.6's AgX at this peak | 37 | 99 | 182 | 309 | 473 | 790 | 976 |
| ACES 2.0, 1,000 nits | 15 | 51 | 107 | 206 | 355 | 705 | 915 |
| Blender 5's AgX HDR, its white (100 nits) put at 203 | 37 | 121 | 301 | 658 | 1145 | 2015 | 2030 |

- At peak 1: `film` and `soft` within 0.03 of an 8-bit code of OpenColorIO's processor of `agx.ocio`, `vivid` equal to Khronos's text.
- Where no channel after the inset passes 0.18 (`vivid`: no channel of the light passes it) the picture equals today's exactly.
- Grey rises everywhere above 2^-9 (the toe below dips slightly, as today), its slope only falls above middle grey, and no colour's luminance falls with more light (3,013 colours over 22 stops).
- Hue: `film` and `soft` turn back by up to 6 degrees more than today where one channel opens before the others (median 0.9, worst on orange and flame), `vivid` by no more than today. About 1% of colours in `film`, 0.2% in `soft` and none in `vivid` have a sharper corner in their path than today (by more than 5 degrees); most have a gentler one.
- Shader: today's operations; the curve is a table of 1,024 entries over log2 of light up to 2^12, within 0.35 of a 10-bit code. `vivid` is its formula with one constant changed.

Sources read for the comparison: Godot's `tonemap.glsl` and `environment_storage.cpp` with pull request 106940; Blender's `config.ocio` and EaryChow's `AgXHLG.py`, which darkens middle grey and mixes hue in HSV; `Lib.Academy.Tonescale.ctl`; Report ITU-R BT.2408-7, sections 2.1, 5.6 and annex 2; E. Lalish's notes on the Neutral operator, which name the start of its compression as the place to adjust for HDR and give no HDR form.
