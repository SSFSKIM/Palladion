# Light that goes into a thing and comes out elsewhere

Study for `C5` (3D light), 2026-12-25, for whoever builds light inside skin, wax, marble, milk, jade, a leaf. What is exact is on the [light page](../../../docs/doperpowers/specs/2026-12-24-3d-light-definition.md), section "Light inside things", written from this study ([here with its known answers](DEFINITION.md)). What an author states is the record `Inside` on the page "What is inside a body" (`docs/doperpowers/specs/2026-12-25-inside-a-body.md` on `main`). This page says how to draw it fast, how far that is from the exact picture, and in what order to build it. All numbers come from the programs beside this page, run on an L4; what was not run is called so.

## In short

A body keeps the light that falls on it at 5,000 to 16,000 **places** on its surface. How much of the light at one place comes out at another, its **shares**, is found once, at build, by random walks through the body at rest. In a frame the lamps are asked at the places, their light goes through the shares, and each pixel reads what comes out about it. What is finer than the places, the edge of a shadow, a pore, is spread on the screen, and one ray through the body adds what is fine on its other side.

- It sees what the camera doesn't: the flame behind a finger, the sun behind a leaf, a lamp out of the frame. That is most of what makes wax wax, and no filter on the screen can know it.
- Nothing is taken from an earlier frame, nothing is thrown by chance in a frame, and no pattern changes by frame number. The places are tied to triangles and go along when the body bends.
- What is out of the frame or hidden still counts, and where a body leaves the frame nothing changes, since the places don't know the frame.

Recommended as the form at every level. The faster one beside it is the same with less in it (see "Faster, and what it gives up"), not another method.

## How far from the exact picture

@@STILLS@@

@@MOTION@@

## Cost

@@TIMES@@

## The form

### At build, for each body

1. **Places.** Even random points on the triangles at rest, thinned so that none are nearer than a distance `r` ([`kept.py`](kept.py), `darts`). `r` is half the way (`ℓ`, the middle one of the three colours), then
   - nearer, down to a third, where the surface turns within that distance (`by_relief`: a nose's wing, an ear, a rim);
   - further, up to three times, where a pixel of the nearest camera of the film is wider than a tenth of the way, and six times where no camera ever has it in its frame (`by_view`). The build knows the film's cameras, so a fingertip that fills the picture gets its places from the arm that doesn't. This took the error of that picture from .34 to .22 at the same count;
   - all scaled up together when they would be more than 16,384.
   Each place gets 8 **spots** in its area, as far from each other as they go, where the lamps will be asked.
2. **Groups.** Four coarser levels, each about a sixth of the one below (`Kept.level`); every group has a parent and an area.
3. **Shares.** From each place's spots, walks as defined (in by the cosine, van de Hulst's albedo from the place's colour, out where they meet the surface), each ending at the place nearest to its end that faces the same way. That gives a row of weights by colour. The row is told by at most 256 entries: it starts with the coarsest groups and opens, again and again, the one that is told worst (`thin`). A group's light is the mean over its area, so what is told wrong is how far its members' weights are from their areas. *The number of entries matters more than the number of walks:* with 96 the shaded side of a backlit hand was too bright (.85; the near side of a group sends the most, and there it is often the darkest), with 256 it is .31.
4. **What comes out, finer than the places.** Rims, folds and what lies just under the skin are finer than the places on the side where light comes *out*, where no fine light tells of them. So at the mesh's own corners (no nearer than `r`/2.5) 8,192 more walks count how much comes from near and how much from far (`1 − e^(−(d/D)²)`, `D` = 1.5 `ℓ` + `r`), and each corner keeps two factors by colour: its own number over what the picture would read there from the places (`relief` in [`ways.py`](ways.py)). A nail's rim, knuckles and a fish's bones come back by this. Numbers from walks are drawn to their neighbours' mean by as much as chance explains their difference (`sure`).

Everything here is at rest and depends on the shape, the inside and, for the distances, on the cameras. It is keyed by those, so a film that is drawn again finds it.

### In a frame

| Step | What | Where in the frame |
|---|---|---|
| 1. Light at places (`csSpots`) | 8 spots a place: one ray to a point of each lamp, two to the sky, always the same ones. Kept: all of it `E`, and the lamps' part alone `L` | after the frame's shapes and trees for rays are ready, before shading |
| 2. Groups (`csGroups`), exchange (`csExchange`) | means up the levels; each place adds up its row: what comes out from near `B₁`, from far `B₂`, its own colour divided out | right after |
| 3. Reading (`csRead`) | at each pixel (and each further surface in it, under hair) the places about it on its own side, by a smooth hat, times the corner's factors, times the *pixel's* colour. **Fine part** `D` = the light the pixel itself gets − `E` read there | in shading: it takes the light on the surface without the colour, which shading has, and replaces the matte part |
| 4. Other side (`csThrough`) | one ray from the pixel straight in, up to 5 `ℓ`; where it comes out, 4 rays a lamp; that light − `L` read there, times what a layer of that thickness lets through (the closed form on the light page) | with 3 |
| 5. Spreading (`csKey`, `csLevel`, `csDown`, `csUp`, `csPutUp` in [`fast.slang`](fast.slang)) | `D` and the other side's part over what the view sees, by a filter whose steps double; levels 0 to 2 at full size, level `l` above at a `2^(l−2)`th | before the surfaces are blended and before the tone curve |

The arithmetic of 5. Christensen and Burley's profile is exactly a mixture of Gaussians, and `share(κ, σ) = ¼ erf(κσ/√2) + ¾ erf(κσ/3√2)`, `κ = (1.9 − C + 3.5 (C − .8)²)/ℓ`, is the part of it that is narrower than `σ`. So level `l` gives `D_l` times the share between it and its neighbours, by colour, with `σ` in metres at that pixel: no tuning, and right for every distance and lens. The other side's part is one Gaussian as wide as the layer spreads it (`widthThrough`). A neighbour that isn't the same body, or lies out of the frame, counts as *no difference from the kept light*. So nothing has to be made up at an outline or the frame's border, and nothing jumps when a thing passes in front.

Why the fine part is a difference: the kept light already holds everything wide. A pixel in even light has `D` = 0, and the screen's part, which is the one that can go wrong, has only shadow edges to carry.

**Storage** per body, 15,000 places: rows 15,000 × 256 × 8 bytes = 31 MB (entry: 24 bits whose light, 8 bits how much from far, three weights on one exponent), places and spots 2.6 MB, corners 8 bytes each. In the package as built and before any compression; the rows shrink with the count of entries that are needed (a thin or opaque body fills fewer). Copies of a body share all of it and keep only their own light: 100 grapes have one.

### What depends on what

- **A body that bends** (points move, triangles stay): shares stay as found at rest. A face that acts for two seconds, a hand that closes, a fish that swims: @@BEND@@. Areas that stretch 2 : 1 are within that.
- **A body that changes its shape altogether** (melts, grows, swells): find shares at a few times and take the mean of what comes out by time, `B = (1−u) B_a + u B_b`; the places are the same ones, so this costs a second exchange and nothing else. @@MELT@@ The build's rule: compare the straight way through the body at the places (one ray in) with that at rest; where the median over `ℓ` has changed by more than a third, add a time. A body that grows evenly, by its matrix, needs none of it: the way grows along.
- **A mesh given anew in each frame** (liquids, marching cubes) has no triangles that stay, so nothing can be kept. It is drawn by steps 4 and 5 alone with the found light in place of the difference (way `bare` in `ways.py`). That is right for a leaf and wrong for a candle (table above). So the build says by a word that such a body is told without what comes from its hidden sides, and doesn't refuse.
- **`Inside` that changes in time.** *Light of its own* only: shares stay, one more number a place at each time. *Colour or way*: shares at a few times as above, the times where the way has changed by a third or the albedo's distance from 1 by a third, at most eight; a body that asks for more is refused by name (`inside changes too fast to find its light`). Not run.
- **`Inside` by place** (`Matter`, the one road for it). The definition takes the numbers of `x`, the seen place, for the whole way; the shares do so too, with each place's own numbers, and a pixel's texture multiplies at the end. With a shader for places, the walks ask `Matter` where the way *is*: fly by the greatest density in the body and at each stop count a meeting with probability density/greatest (delta tracking). It costs nothing in a frame, since the shares hold it; at build it is one call of `Matter` a stop, so the build's walks take as much longer as that function takes beside a ray (not measured). Take it whenever the inside has a shader of places: rust in wax or a dark core in jade is not seen otherwise. The fine part and the other side keep the numbers of `x`.
- **Two bodies that touch**, or two fingers of one hand: light leaves the one and enters the other through the air, as defined; no shares go across. In the exact picture it is the same, so touching and parting change nothing but the light that arrives, and there is no step. (A nail and its flesh are one mesh here. Where an author makes them two bodies that should be one to the light, the inner one is named as lying inside, as bones are.)
- **What lies inside** (bones, vessels, a wick) is met by the walks at build, so it must hold still in the body or bend with it.
- **A hidden or resting body**: places under lamps that rest, on a body that rests, needn't be asked again; the time in step 1 is then nothing. A body that no camera sees and that throws no light on others needs no places.
- **Thousands of things** (snow, grapes, cells). Copies share their shares, and the exchange can run on a coarser level where that level's distance is under a pixel (a grape 20 pixels wide needs its 400 groups, one of 5 pixels its 60). Below that, a body is the matte surface with its colour, which the definition says is the same picture. The first is what `grapes` shows; choosing the level by distance is written, not run.
- **A formula surface** is a mesh at build, with the same triangles in every frame: as a mesh.

## Faster, and what it gives up

@@FASTER@@

## What it doesn't do

- **Clear things with something in them** (a boiled sweet, cloudy glass, gel): one sees into them. They are clear solids with a density inside, and belong there.
- Light that has come out of a body falls on others only where the frame's fill asks the body for its light. The kept light is what to ask: `B` at the nearest place, no walk.
- Shadow borders under a hidden side finer than about half the way are told by 4 rays through the pixel's own line; with many small lamps behind a thin leaf, they are softer than they should be.
- @@FAULTS@@

## What an author says

The record is `Inside` (`color`, `way` in metres at rest, `light`, `forward`, `shader`), no field more. In the SDK the everyday way is a named material; these are the ready-made ones, each a colour and a way that one may override. `way` in millimetres, red, green, blue.

| Name | color | way | forward | From |
|---|---|---|---|---|
| `Skin` | the texture's, or .44 .22 .13 | 1.30 .95 .67 | 0 | Jensen 2001, skin1; for a darker or lighter skin only the colour changes |
| `Skin(soft=True)` | the texture's | 5.5 2.0 1.0 | 0 | what character films use: wider than measured, red goes far (the face and hand here) |
| `Wax` | .93 .80 .58 | 4.5 2.6 1.4 | 0 | tuned here by eye against candles |
| `Milk` | .91 .88 .76 | .39 .31 .26 | 0 | Jensen 2001, whole milk |
| `Marble` | .83 .79 .75 | .46 .38 .33 | 0 | Jensen 2001 |
| `Jade` | .50 .80 .52 | 1.2 2.2 1.3 | 0 | tuned here |
| `Leaf` | .13 .30 .035 | .16 .20 .12 | 0 | tuned here for a blade .33 mm thick; as one face: `Sheet` |
| `Flesh` | .86 .50 .44 | 3.0 1.3 1.0 | 0 | `tissue` here, for a fold 5 mm thick |
| `Snow` | .96 .975 .985 | 1.0 1.0 1.0 | .87 | from grains of .5 mm at 300 kg/m³ (ℓ = 2 r ρᵢ/3ρ); not drawn |

A scene that isn't in metres to scale (a cell a metre wide) sets one number, `size=`: how large the body is meant to be in the world; the SDK divides. That is the mistake authors will make most, since a way of 1 mm in a scene where a head is 2 units tall makes stone of skin.

`Sheet(color, through)` for paper, linen, a lampshade, a leaf of one face; from a body's stuff and a thickness by the closed form on the light page.

**glTF.** `KHR_materials_volume_scatter`: `color` = `multiscatterColorFactor`; `way` = −`attenuationDistance` / ln `attenuationColor`, by channel; `forward` = `scatterAnisotropy`. It needs `KHR_materials_volume` with a thickness, or `KHR_materials_diffuse_transmission` on a closed mesh; metres already. `KHR_materials_diffuse_transmission` alone: a sheet with `c` = (1 − k) × base colour, `T` = k × `diffuseTransmissionColorFactor`. Older files with a "subsurface" of their own: color is the base colour, `way` = their radius by colour × scale. (Both extensions were read as drafts of 2025; check them when building.)

## Tried and dropped

- **Spreading on the screen alone**, as most engines do, at its best (256 samples, the profile itself): .74 on marble and 1.7 on a face, but 14 to 36 on a fish, a leaf, a hand before a flame: it knows nothing of light from behind.
- **Walks in the frame**, a few a pixel: 4 walks a pixel are grain, 64 are far too slow, and to hide grain takes earlier frames or a filter that eats the pattern.
- **Shares by a formula** from the straight distance, without walks: candle 2.0, jade 3.5, fish 4.1, leaf 12, hand 15. A formula made for flat stone can't know a thin finger.
- **Light kept in a texture** laid on the body (as film renderers did once, and engines do for faces): needs a layout by the author, has seams, and a finger's two sides are far apart in it.
- **Smoothing far shares from groups' rows**: hid the grain of few walks and brought a bias; with more walks it is not needed.

## In what order to build

1. **The exact walk in the exact renderer**, against the known answers in `DEFINITION.md` and one scene here. Everything after is judged by it.
2. **`Inside` in the record, and sheets.** A sheet is one more light sum on the other side: small, and paper, lampshades and leaves work.
3. **Places, groups, shares at build** on the card, stored in the package. *Now, since others build on it:* the key (shape at rest, inside, distances), entries by place number, the slot for a second set at another time, walks that ask `Matter` when there is a shader. *Done when* the shares' sums agree with walks (`told` above .998 in the log of `ways.py`).
4. **Steps 1 to 3 of the frame**: candle and jade are then right but for fine shadows. *Done when* `candle` is within 1.0.
5. **Steps 4 and 5**: `leaf`, `marble` with its swinging wires, and `tissue`, watched in motion.
6. **The corners' factors.** *Done when* the nail's rim in `tip` is seen.
7. **By distance and by need**: resting places kept, coarser levels for far copies, tiles whose `D` is nowhere above a thousandth left out, places packed to 16 bytes, step 4's rays only where the layer spreads less than two pixels on every pixel and else on every fourth.
8. **More times** for bodies that melt; the word for meshes given anew.

*Later, behind the same steps:* the reading and step 4 together are half of the cost at 1080p and both ask the same few places many times; asking by blocks of 4 × 4 pixels and between them where the hat is wide should halve it.

## The programs

On the L4, with `slangpy` in a virtual environment, kernels compiled with exact arithmetic (`floating_point_mode: precise`, what the shader tool's `NO_CONTRACT` is for). `scenes.py` the scenes, `study.py` the frame and the exact walk, `ways.py SCENES [walks] [size] [time] [WAYS]` stills beside the exact picture (`fast` is the form, `full` the same with every level at full size), `film.py` motion, `melt.py` a shape between two, `times.py` times, `where.py` where a way is off, `pbrtcheck.py` against pbrt-v4. `BUILD_T=0`: shares from the first pose, as a build does; without it from the drawn one. `job.sh`, `go.sh` and `timed.sh` send work to the shared machines.

**Sources.** Christensen and Burley, *Approximate Reflectance Profiles for Efficient Subsurface Scattering* (2015); Cycles' random walk (source, 2026-12); OpenPBR 1.1; Jensen and others, *A Practical Model for Subsurface Light Transport* (2001: the measured table; the numbers above are from it, 1/(σₛ′ + σₐ)); Jensen and Buhler, *A Rapid Hierarchical Rendering Technique for Translucent Materials* (2002: light kept at points and gathered by a tree, which this is a child of); the Khronos drafts named above; pbrt-v4. The meshes: Rain by Blender Studio (CC BY), the XYZ RGB dragon (Stanford) and the bust of Max Planck, not copied into the repository.
