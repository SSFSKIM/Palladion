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
