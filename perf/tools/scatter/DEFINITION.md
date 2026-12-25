## Light inside things

*(Proposed by the scatter study, 2026-12-25, for this page; no picture is judged by it yet. Two cases: a **body**, a closed thing that light enters, wanders in and leaves elsewhere, such as skin, wax, marble, milk, jade, snow; and a **sheet**, a surface without a thickness that lets part of its light through spread, such as paper, linen or a leaf drawn as one face. Glass and clear water are neither.)*

### What an author states

For a body, by colour channel:

- `C`, its colour: what a thick, flat piece of it sends back of even light. It is the surface's base colour, from an image too, after all that is multiplied in. `m` and `r` stay what they are, and a metal has no inside: the matte part alone is replaced.
- `ℓ`, its mean free path, in units of the scene: how far light goes on average before it meets something. `σ = 1/ℓ`.
- `g`, from −1 to 1, 0 unless stated: whether light goes on forwards after a meeting (0.8 for tissue as measured) or evenly.
- `w`, from 0 to 1, 1 unless stated: how much of the matte part is this; the rest stays matte.

From `C` and `g` follows the share of light that goes on at each meeting (van de Hulst's formula, as in OpenPBR 1.1 and glTF's `KHR_materials_volume_scatter`), with `C` held to 0 to 0.999:

`s = 4.09712 + 4.20863 C − √(9.59217 + 41.6808 C + 17.7126 C²)`, `a = (1 − s²) / (1 − g s²)`.

For a sheet: `c`, what it sends back, and `T`, what it lets through, each by channel, `c + T ≤ 1` held by scaling both.

### A body

In place of `d/π · (light)` the matte part sends from `x`

`(1 − E(v)) / π · [ (1 − w) d · H(x) + w · (1 − m) · S(x) ]`,

`H(y) = ∫ light(y, l) · open(y, l) · max(n(y)·l, 0) dl` over the half sphere of `y`, and `S(x)` the mean of `W · H(y)` over **ways** that begin at `x`:

1. *In.* The way goes in from `x` in a direction spread by the cosine about `−n(x)`. `W = 1`. All its numbers (`a`, `σ`, `g`) are those of `x`, to its end *(choice: a spot of colour stays the colour that was painted, as in Cycles and in Disney's walk; light from beside it is not tinted by where it came in)*.
2. *Inside* it flies a distance `t` of density `σ e^(−σ t)`. If it meets nothing on that stretch, there is a meeting: `W` is multiplied by `a`, and the way goes on in a direction by Henyey and Greenstein's function of `g`. Then again.
3. *Out.* Where the stretch meets the body's own surface from within, at `y`, it ends, and takes `H(y)` there. Nothing is thrown back inside and nothing is bent *(choice, see below)*.
4. *Where it meets another surface within the body:* a solid without an inside (a bone, a vessel) sends the way back by the cosine about its normal, `W` times that solid's `d`; what is see-through lets it pass by `1 − opacity` and does this by its opacity. Another body it enters as in 1, and goes on with that body's numbers until it leaves it, then with its own again. Display-referred things are not met.
5. *A way that meets nothing more* (the mesh is open and it left through a hole) brings nothing. A body should be closed; the engine says so to an author whose mesh loses more than a hundredth of its ways.

- The shape is that of the instant, as everywhere on this page.
- `y` is any place of the body, whether the camera sees it, whether it faces `x` or not. Another thing that touches or crosses the body is never entered by the way out: a finger on a cheek takes no light from it but by the light it sends through the air.
- **With all the light** `H(y)` gathers all that arrives at `y`, by the same rule on. So a body lights what is near it, a candle's wall the table, and light that came through an ear falls on the shoulder. In the engine's rule for surfaces, light arrives once: at `y`, from lamps and sky; the fill gives `H(y)` its part, leaning and darkened by what is near as at any surface.
- **It blocks light as before**, by its opacity. What comes through it does so as light that it sends, never as a paler shadow.
- **As `ℓ → 0` it becomes the matte surface** with `d = C (1 − m)`, exactly. So a body far away, or one with an `ℓ` far under a pixel, is an ordinary surface, and the engine may draw it as one.
- *`x` within the pixel, lens and shutter* is averaged as for any surface.

**The border (choice).** What light does at a real border is left out: part of what comes from within is thrown back, and what enters at a slant is bent. `C` then would no longer be the colour seen, by up to a third, and an author would tune it by eye. Hyperion, Cycles by default and OpenPBR's own formula for `a` make the same choice. The gloss on top is the surface's own, and the inside gets what the gloss leaves, `1 − E(v)`, once, as the matte part does. It is wrong for a body that one sees into (cloudy glass, a boiled sweet, clear gel); those are clear solids with something in them, and come with refraction.

### A sheet

With `n` on the side of the viewer, the matte part is

`(1 − E(v)) / π · (1 − m) · [ c · H₊(x) + T · H₋(x) ]`,

`H₊` the light on the viewer's side and `H₋` the same integral over the half sphere of `−n`, with what is in the way on that side. Light passes without going sideways. A sheet blocks light by its opacity, and what it lets through is light that it sends (so a lampshade glows and its shadow stays a shadow). glTF's `KHR_materials_diffuse_transmission` is `c = (1 − k) · baseColor`, `T = k · diffuseTransmissionColor`.

*A sheet from a body's numbers.* A layer `h` thick of a body's stuff, in even light, sends back and lets through, with `k = q / √(1 + q²/1.82) · h/ℓ`, `q = 0.75 (1 − g)(1 − C²) / (2C)`:

`c = C (1 − e^(−2k)) / (1 − C² e^(−2k))`, `T = (1 − C²) e^(−k) / (1 − C² e^(−2k))`.

(Kubelka and Munk's two streams, the rate bent for dark colours. Against walks at `g = 0`, `C` 0.1 to 0.95 and `h/ℓ` 0.25 to 8: within 0.02 nearly everywhere, 0.03 at the most.) This is for authors, to state paper or a leaf by what it is made of; the exact renderer takes `c` and `T` as they come.

### Known answers, to prove a walk by

An endless flat layer `h` thick in even light `H` on one side: what comes back, and what comes through, each over `H`. One million ways a number, one standard error in the last digit's place ±5 or less. These are independent of our shaders (a program of thirty lines for flat layers).

| g | C | a | back, through at h/ℓ = 0.5 | at 2 | at 8 | endless: back |
|---|---|---|---|---|---|---|
| 0 | 0.1 | 0.384240 | .0780, .5091 | .1011, .0907 | .1019, .0002 | .1020 |
| 0 | 0.4 | 0.850796 | .2261, .6407 | .3781, .2274 | .4011, .0052 | .4019 |
| 0 | 0.8 | 0.990589 | .2910, .6997 | .5898, .3737 | .7797, .0980 | .8000 |
| 0 | 0.95 | 0.999505 | .2955, .7040 | .6096, .3884 | .8535, .1387 | .9500 |
| 0.8 | 0.1 | 0.757285 | .0527, .7453 | .0900, .3534 | .0990, .0232 | .0985 |
| 0.8 | 0.4 | 0.966115 | .0902, .8769 | .2219, .6552 | .3718, .2528 | .4000 |
| 0.8 | 0.8 | 0.998103 | .0978, .9003 | .2623, .7302 | .5455, .4249 | .7999 |
| 0.8 | 0.95 | 0.999901 | .0978, .9021 | .2646, .7350 | .5592, .4392 | .9502 |

Two more checks. In light that is even from all sides a body of `C → 1` (`a = 1`) sends back all of it, whatever its shape. And pbrt-v4's `volpath` draws the same picture with a `diffusetransmission` surface (reflectance 0, transmittance 1) about a homogeneous medium: our walk on the GPU and pbrt agree on a slab 6 mm thick with `ℓ` = 2.2 mm behind black rods, within 1 % over its bright and dark parts (scene and program: `perf/tools/scatter/pbrtcheck.py` on `c5/scatter-study`).
