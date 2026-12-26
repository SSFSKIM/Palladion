# Light that goes into a thing and comes out elsewhere

Study for `C5` (3D light), 2026-12-25, for whoever builds light inside skin, wax, marble, milk, jade, a leaf. What is exact is on the [light page](../../../docs/doperpowers/specs/2026-12-24-3d-light-definition.md), section "Light inside things", written from this study ([here with its known answers](DEFINITION.md)). What an author states is the record `Inside` on the page "What is inside a body" (`docs/doperpowers/specs/2026-12-25-inside-a-body.md` on `main`). This page says how to draw it fast, how far that is from the exact picture, and in what order to build it. All numbers come from the programs beside this page, run on an L4; what was not run is called so.

## In short

A body keeps the light that falls on it at 5,000 to 16,000 **places** on its surface. How much of the light at one place comes out at another, its **shares**, is found once, at build, by random walks through the body at rest. In a frame the lamps are asked at the places, their light goes through the shares, and each pixel reads what comes out about it. What is finer than the places, the edge of a shadow, a pore, is spread on the screen, and one ray through the body adds what is fine on its other side.

- It sees what the camera doesn't: the flame behind a finger, the sun behind a leaf, a lamp out of the frame. That is most of what makes wax wax, and no filter on the screen can know it.
- Nothing is taken from an earlier frame, nothing is thrown by chance in a frame, and no pattern changes by frame number. The places are tied to triangles and go along when the body bends.
- What is out of the frame or hidden still counts, and where a body leaves the frame nothing changes, since the places don't know the frame.

Recommended as the form at every level. The faster one beside it is the same with less in it (see "Faster, and what it gives up"), not another method.

## How far from the exact picture

One frame of each scene at 960 × 540, on the body alone, averaged over 9 × 9 pixels: the distance in OKLab × 100 (1 is about what an eye tells side by side). Shares from the *first* pose of the film, as a build makes them, not from the pose drawn. The last column is two halves of the exact picture against each other: below about half of it nothing can be told.

| Scene | today: no inside | screen spread | nothing kept (`bare`) | **the form** | exact halves |
|---|---|---|---|---|---|
| `face`: her face by a candle, curls' shadows | 2.00 | 1.74 | 1.68 | **.38** | .07 |
| the same at 1920 × 1080 | 2.14 | | | **.42** | .10 |
| `hand@cut`: fingers before a flame | 36.8 | 35.5 | 17.2 | **.38** | .19 |
| `tip`: a fingertip that fills the picture | 5.5 | 4.1 | 3.9 | **.25** | .07 |
| `candle`: lit by its own flame | 30.2 | 19.6 | 20.9 | **.45** | .28 |
| `jade`: a carved dragon, sun from behind | 12.0 | 10.7 | 8.2 | **.53** | .10 |
| `marble`: a bust and a block, hard sun | 1.33 | .74 | .73 | **.16** | .05 |
| `leaf`: blades .33 mm thick, sun behind | 21.1 | 21.1 | .57 | **.22** | .06 |
| `tissue`: folds with vessels in them | 6.6 | 5.2 | 4.0 | **.48** | .06 |
| `fish`: fins, bones, bent by swimming | 14.6 | 14.4 | 2.5 | **.41** | .04 |
| `grapes`: 100 copies of one | 6.1 | 4.7 | 4.7 | **.19** | .07 |
| `mouth`: open, in the dark, a lamp beside the cheek | 2.8 | | | **.24** (places alone .35) | .17 |

![exact, ours, today](light-inside-things.jpg)

By eye, at normal size: I could not tell the form from the exact picture in any of the ten. Enlarged two to four times one finds: ribs that lie deeper under a fish's skin are missing (the outer ones and the spine are there), the edge of a hair's shadow on skin is a trace too soft in green and blue, marble's folds (eyes, the corner of the mouth) are a trace too bright, and the lashes' line at the eyelid.

**In motion**, 24 frames a second, 32 to 48 frames, 9 × 9 pixels. How much the *error* changes from a frame to the next says whether something shimmers; beside it how much the exact light itself changes there.

| Film | error, mean | its worst frame | the error's change: mean, 99th | the exact light's own change: mean, 99th |
|---|---|---|---|---|
| `face`, she turns and acts | .37 | .39 | .23, 1.4 | 1.93, 11.2 |
| `hand@cut`, the fingers move | .62 | .91 | .31, 1.4 | 1.98, 12.3 |
| `tip` | .41 | 1.00 | .28, 1.3 | 2.69, 21.1 |
| `candle`, the flame flickers | 1.25 | 1.30 | .17, 1.2 | .46, 1.7 |
| `tissue`, a lamp and the camera move | .51 | .53 | .11, .65 | .54, 5.3 |
| `marble`, wires' shadows swing over it | .19 | .20 | .07, 1.2 | .14, 1.3 |
| `leaf`, one sways, its shadow crosses the others | .20 | .20 | .04, .33 | .27, 2.2 |

The exact films have 512 ways a pixel, so part of the first three columns is *their* grain (all of it for the candle's foot and much of the hand's). I looked at each as a time slice, one line of pixels through all frames, and at single frames: no flicker, no steps as a shadow passes over places, no crawling. Jade, fish and grapes were filmed with an earlier number of entries only (.79, .36, .30, no shimmer either). The first five films were drawn before the last change to the corners' factors.

## Cost

On `palladion-l4`, alone under its lock, warm, the best tenth of 40 frames, milliseconds for all of it and nothing else (no shapes, no lamps on the surface itself). The card's power limit let the clock fall to 1.3 to 1.6 GHz of 2.04 asked, so these are not held rows.

| Scene | body covers | bodies, places | 1080p | light at places | exchange | reading | other side | spreading | 4K |
|---|---|---|---|---|---|---|---|---|---|
| `face`, hair over it | 41 % | 2, 29,154 | **6.8** | 1.40 | .63 | 1.01 | 1.69 | 2.09 | **20.0** |
| `tissue` | 77 % | 1, 14,219 | **7.6** | .32 | .32 | 1.07 | 2.22 | 3.63 | **27.0** |
| `tip` | 62 % | 1, 14,554 | **5.0** | .21 | .36 | .78 | .59 | 3.04 | **17.5** |
| `grapes` | 16 % | 100, 34,500 | **3.5** | .33 | .86 | .67 | .58 | 1.04 | |
| `jade` | 14 % | 1, 15,515 | **3.1** | .20 | .38 | .67 | .81 | 1.04 | **9.8** |
| `candle` | 17 % | 2, 6,510 | **2.8** | .11 | .18 | .61 | .72 | 1.16 | |
| `hand@cut` | 15 % | 1, 15,063 | **2.5** | .13 | .39 | .46 | .49 | 1.08 | **8.0** |
| `fish` | 16 % | 1, 4,890 | **2.3** | .13 | .14 | .49 | .54 | .99 | |

So the cost is set by **covered pixels**: about .5 ms for the bodies themselves (more with many lamps or a thick crowd of hair to ask rays through), and 2 ms for each fifth of a 1080p picture that they fill; 100 grapes take 1.2 ms for all of them, in any size of picture. The wide levels of the spreading on smaller pictures made the face 9.1 → 6.8 and the fingertip 8.3 → 5.0 with the same picture to the third digit.

**At build**, a body takes 384 million walks: .9 s (the face's head), 1.9 s (fish), 2.4 s (jade), 3.0 s (hand), 4.8 s (candle, whose ways are long) on the L4 alone; the corners' factors about 1 s more (on the shared card). Placing the points and choosing the rows' entries is done here in Python and numba on the processor: 3 to 10 s and 5 to 15 s a body; both belong in C++ on the processor, deterministic and in threads (decided). *Give each place many threads:* a dispatch of one thread a place left the card nearly idle and took 13 to 40 times as long.

## The form

### At build, for each body

1. **Places.** Even random points on the triangles at rest, thinned so that none are nearer than a distance `r` ([`kept.py`](kept.py), `darts`). `r` is half the way (`ℓ`, the middle one of the three colours), then
   - nearer, down to a third, where the surface turns within that distance (`by_relief`: a nose's wing, an ear, a rim);
   - further, up to three times, where a pixel of the nearest camera of the film is wider than a tenth of the way, and six times where no camera ever has it in its frame (`by_view`). The build knows the film's cameras, so a fingertip that fills the picture gets its places from the arm that doesn't. This took the error of that picture from .34 to .22 at the same count (.25 with all that came later);
   - all scaled up together when they would be more than 16,384.
   Each place gets 8 **spots** in its area, as far from each other as they go, where the lamps will be asked.
2. **Groups.** Four coarser levels, each about a sixth of the one below (`Kept.level`); every group has a parent and an area.
3. **Shares.** From each place's spots, walks as defined (in by the cosine, van de Hulst's albedo from the place's colour, out where they meet the surface), each ending at the place nearest to its end that faces the same way. That gives a row of weights by colour. The row is told by at most 256 entries: it starts with the coarsest groups and opens, again and again, the one that is told worst (`thin`). A group's light is the mean over its area, so what is told wrong is how far its members' weights are from their areas. *The number of entries matters more than the number of walks:* with 96 the shaded side of a backlit hand was too bright (.85 off; the near side of a group sends the most, and there it is often the darkest), with 256 it is .38 off. A group's size over its distance counts as well (`+ .3 · part · (size/distance)²`), however even its shares are: half of it may lie in shadow, as a leaf's far side does. 384 million walks a body, shared among its places.
4. **What comes out, finer than the places.** Rims, folds and what lies just under the skin are finer than the places on the side where light comes *out*, where no fine light tells of them. So at the mesh's own corners (no nearer than `r`/2.5) 8,192 more walks count how much comes from near and how much from far (`1 − e^(−(d/D)²)`, `D` = 1.5 `ℓ` + `r`; what comes from a side that faces away is far), measured from where the walk begins, and each corner keeps two factors by colour: its own number over what the picture would read there from the *places' own walks of the same kind* (not from their rows, whose groups would put their own error into it) (`relief` in [`ways.py`](ways.py)). A nail's rim, knuckles and a fish's bones come back by this. Numbers from walks are drawn to their neighbours' mean by as much as chance explains their difference (`sure`).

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

**Storage** per body, 15,000 places: rows of 256 entries of 8 bytes are 31 MB (entry: 24 bits whose light, 8 bits how much from far, three weights on one exponent; this is what the kernels here read), places and spots 2.6 MB, a corner's two factors 8 bytes (counted, the study keeps them wider). Before any compression; rows end where their entries do (a face fills 190 to 210, a leaf 40), so store their lengths. Copies of a body share all of it and keep only their own light: 100 grapes have one.

### What depends on what

- **A body that bends** (points move, triangles stay): shares stay as found at rest. A face that acts for two seconds, a hand that closes, a fish that swims: shares from the first pose instead of the drawn one cost .06 to .20 on a face (.33 → .39 to .53, with an earlier number of entries), .07 on a fish, and nothing that can be measured on a hand (.87 and .85, the same). Areas that stretch 2 : 1 are within that.
- **A body that changes its shape altogether** (melts, grows, swells): find shares at a few times and take the mean *of the logarithms* of what comes out by time, `B = B_a^(1−u) · B_b^u`; the places are the same ones, so this costs a second exchange and nothing else. Tried on a candle that sinks to half its height within a film and grows thicker (`melt.py`), at the middle of it: shares from the start alone 8.0 off, from the end alone 7.6, the mean of both 3.6, **the mean of their logarithms .93**, with a second pair at half the distance .60, and shares found in that very shape .50. Light through a body falls by a factor with each length, so it is the logarithms that go evenly. The build's rule: compare the straight way through the body at the places (one ray in) with that at rest; a halving or doubling of it between two times is the most that one pair carries, and half of that is safe. A body that grows evenly, by its matrix, needs none of it: the way grows along.
- **A mesh given anew in each frame** (liquids, marching cubes) has no triangles that stay, so nothing can be kept. It is drawn by steps 4 and 5 alone with the found light in place of the difference (way `bare` in `ways.py`). That is right for a leaf and wrong for a candle (table above). So the build says by a word that such a body is told without what comes from its hidden sides, and doesn't refuse.
- **Which space.** Everything at build (places, distances, walks, `Matter`'s places) is in metres in the space the body was *made* in: `RestSize · (at_rest · place)` of its surface, since an SDK solid is a unit mesh that its node stretches and an imported model many parts under one scale. A `RestSize` that changes in time is a change of shape, on all three axes alike too: a larger body of the same stuff lets less through. In a frame the places go through the surface's matrix or its points like any vertex, and a way is longer in the scene by `|det(M · (RestSize · at_rest)⁻¹)|^(1/3)`, `M` from the surface's own space: that factor goes on `ℓ` in steps 4 and 5, and the shares need nothing, since they are parts of light and have no length. A body stretched unevenly by its matrix is one that changes its shape (above).
- **A body in several surfaces** that share one `Inside` (a face and its scalp, a hull and its caps) is ONE closed body: the walks meet all their triangles, go out through any, and the places, rows and factors number through all. In `kept.slang` that is one list of triangles for the body and, for each, the surface it is of.
- **`Inside` that changes in time.** *Light of its own* only: shares stay, one more number a place at each time. *Colour or way*: shares at a few times as above, a new time where the way, or the albedo's distance from 1, has changed by a factor of 1.4, at most eight times; a body that asks for more is refused by name (`inside changes too fast to find its light`). Not run.
- **`Inside` by place** (`Matter`, the one road for it). The definition takes the numbers of `x`, the seen place, for the whole way; the shares do so too, with each place's own numbers, and a pixel's texture multiplies at the end. With a shader for places, the walks ask `Matter` where the way *is*: fly by the greatest density in the body and at each stop count a meeting with probability density/greatest (delta tracking). It costs nothing in a frame, since the shares hold it; at build it is one call of `Matter` a stop, so the build's walks take as much longer as that function takes beside a ray (not measured). Take it whenever the inside has a shader of places: rust in wax or a dark core in jade is not seen otherwise. The fine part and the other side keep the numbers of `x`.
- **Two bodies that touch**, or two fingers of one hand: light leaves the one and enters the other through the air, as defined; no shares go across. In the exact picture it is the same, so touching and parting change nothing but the light that arrives, and there is no step. (A nail and its flesh are one mesh here. Where an author makes them two bodies that should be one to the light, the inner one is named as lying inside, as bones are.)
- **What lies inside** (bones, vessels, a wick) is met by the walks at build, so it must hold still in the body or bend with it.
- **A hidden or resting body**: places under lamps that rest, on a body that rests, needn't be asked again; the time in step 1 is then nothing. A body that no camera sees and that throws no light on others needs no places.
- **Thousands of things** (snow, grapes, cells). Copies share their shares, and the exchange can run on a coarser level where that level's distance is under a pixel (a grape 20 pixels wide needs its 400 groups, one of 5 pixels its 60). Below that, a body is the matte surface with its colour, which the definition says is the same picture. The first is what `grapes` shows; choosing the level by distance is written, not run.
- **A formula surface** is a mesh at build, with the same triangles in every frame: as a mesh.

- **A figure's skin** gets this without a word from the author (wanted from landing 1 on; from its two makers' answers, 2026-12-26, none of it run but `mouth`):
  - *Which meshes.* The figure's card names those that are flesh; the SDK gives them one `Inside`, so they are one body. A figure without such a list gets nothing: a robot is a figure too.
  - *They lie over each other and are open* at necks, sockets and sleeves, a face a few millimetres over a head. So where a walk meets a sheet of its own body, and within a few millimetres further the inner side of another one, that sheet is not the outside: it goes on. A walk that leaves by a hole is lost, as absorbed.
  - *Skin, hair and cloth can be one mesh and one picture.* A mask then says how much is flesh: the light page's amount `w`, which `Inside` has no field for. Where it is 0 nothing enters and nothing comes out.
  - *Size.* Ways of 5.5, 2.0, 1.0 mm times the width of the face over .145 m, not times the height: a drawn child of 1.22 m has a face 20 cm wide. A number in the card overrules.
  - *Rest is open.* Find shares with the lips and lids apart: closed lips that touch would let light straight across.
  - *Mouth and nostrils:* in `mouth` the nostril's far side glows red where today it is black, as in the exact picture; the depth of the mouth stays black in both, since here no light reaches it but by the air.

## Faster, and what it gives up

| | face | hand | jade | marble | leaf | candle | tissue | gives up |
|---|---|---|---|---|---|---|---|---|
| the form | .38 | .38 | .53 | .16 | .22 | .45 | .48 | |
| **the places alone** (steps 1 to 3) | .55 | .41 | .55 | .37 | .28 | .46 | .84 | a third to under a half of the time (face 3.0 ms, tissue 1.7, jade 1.3 at 1080p). Shadows' edges on lit skin and stone are as soft as the places are apart: seen on marble under a hard sun and on tissue, hardly elsewhere |
| 4,096 places, 128 entries, all steps | .59 | 1.02 | 1.13 | | .26 | | | about .5 ms (estimated), and three quarters of the bytes and of the choosing at build. Not worth it but for bodies that stay small in the picture |

So the option for speed is to leave out steps 4 and 5, for a preset or for a body that is small, thick and softly lit. Nothing else has to change, and it is what the first landing draws.

## What it doesn't do

- **Clear things with something in them** (a boiled sweet, cloudy glass, gel): one sees into them. They are clear solids with a density inside, and belong there.
- Light that has come out of a body falls on others only where the frame's fill asks the body for its light. The kept light is what to ask: `B` at the nearest place, no walk.
- Shadow borders under a hidden side finer than about half the way are told by 4 rays through the pixel's own line; with many small lamps behind a thin leaf, they are softer than they should be.
- What lies less than about a place's distance under the skin and is thinner than that (the deeper ribs of the fish) is lost: a corner's factor knows it only where the mesh has corners fine enough, and as one number for light from everywhere.
- Where two parts of one body touch and shade each other within a few pixels (lids and lashes, the corner of a mouth), the picture is up to 3 off in a line a pixel or two wide.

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
| `Tissue` | .86 .50 .44 | .060 .026 .020 | 0 | tuned here for folds a tenth of a millimetre thick, as under a microscope |
| `Snow` | .96 .975 .985 | 1.0 1.0 1.0 | .87 | from grains of .5 mm radius at 300 kg/m³ (ℓ = 2 r ρᵢ/3ρ); not drawn |

A scene that isn't in metres to scale (a cell a metre wide) sets one number, `size=`: how large the body is meant to be in the world; the SDK divides. That is the mistake authors will make most, since a way of 1 mm in a scene where a head is 2 units tall makes stone of skin.

`Sheet(color, through)` for paper, linen, a lampshade, a leaf of one face; from a body's stuff and a thickness by the closed form on the light page.

**glTF.** `KHR_materials_volume_scatter`: `color` = `multiscatterColorFactor`; `way` = −`attenuationDistance` / ln `attenuationColor`, by channel; `forward` = `scatterAnisotropy`. It needs `KHR_materials_volume` with a thickness, or `KHR_materials_diffuse_transmission` on a closed mesh; metres already. `KHR_materials_diffuse_transmission` alone: a sheet with `c` = (1 − k) × base colour, `T` = k × `diffuseTransmissionColorFactor`. Older files with a "subsurface" of their own: color is the base colour, `way` = their radius by colour × scale. (Both extensions were read as drafts of 2025; check them when building.)

## Tried and dropped

- **Spreading on the screen alone**, as most engines do, at its best (256 samples, the profile itself): .74 on marble and 1.7 on a face, but 14 to 36 on a fish, a leaf, a hand before a flame: it knows nothing of light from behind.
- **Walks in the frame**, a few a pixel: a pixel's walk ends anywhere in the body, so 4 of them are grain (drawn, `walk:4`), and to hide it takes earlier frames or a filter that eats the pattern.
- **Shares by a formula** from the straight distance, without walks: candle 2.0, jade 3.5, fish 4.1, leaf 12, hand 15. A formula made for flat stone can't know a thin finger.
- **Smoothing far shares from groups' rows**: hid the grain of few walks; with more walks it changes nothing.
- *Not tried:* light kept in a texture laid on the body. It needs a layout from the author, has seams, and a finger's two sides are far apart in it.

## In what order to build

1. **The exact walk in the exact renderer**, against the known answers in `DEFINITION.md` and one scene here. Everything after is judged by it.
2. **`Inside` in the record, and sheets.** A sheet is one more light sum on the other side: small, and paper, lampshades and leaves work.
3. **Places, groups, shares at build** on the card, stored in the package. *Now, since others build on it:* the key (shape at rest, inside, distances), entries by place number, the slot for a second set at another time, walks that ask `Matter` when there is a shader. *Done when* the shares' sums agree with walks (`told` above .998 in the log of `ways.py`).
4. **Steps 1 to 3 of the frame**: candle and jade are then right but for fine shadows. *Done when* `candle` is within .6.
5. **Steps 4 and 5**: `leaf`, `marble` with its swinging wires, and `tissue`, watched in motion.
6. **The corners' factors.** *Done when* the nail's rim in `tip` is seen.
7. **By distance and by need**: resting places kept, coarser levels for far copies, tiles whose `D` is nowhere above a thousandth left out, places packed to 16 bytes, step 4's rays only where the layer spreads less than two pixels on every pixel and else on every fourth.
8. **More times** for bodies that melt; the word for meshes given anew.

*The time to aim for:* a face in 2 to 3 ms at 1080p and 6 to 8 at 4K, from 6.8 and 20.0. The fine part is even away from shadow edges, so steps 3 to 5 needn't run on every pixel: read and ask through on coarser places (render-delivery's) and on its list of fresh places, whole pixels only in tiles where `D` differs between neighbours. The lamps at the places (1.4 ms on the face, for rays through hair) needn't be asked again where lamp, body and what stands between rest. First the places alone.

### As landings in the engine, for the 53rd

Where it goes: `engine.lit3d` shades a pixel's surfaces from the lamps' arriving light (`shadows/arrives.slang`). A body's surface is left with its matte part open: a node between the two, `engine.inside`, turns "light that arrives here, without the colour" into "light that comes out here", and `litLight` takes that in place of the matte sum. The rays are `rays::add_scene`'s, with the bodies' own triangles told apart by a bit of the mask (step 4 meets only its own body).

0. **The sheet,** first and smallest: `c` · the light on the seen side + `T` · the light on the other (light page, "A sheet"). `C5-3d-content` writes the word and the record in the material (one share, one colour, a map each); the engine asks lamps, sky and measured fill on the far side too, with what is in the way there, *for such surfaces alone*, and lights the scene's fill with what the sheet sends, both ways. No places, no build. The far side has no fine part to spread, so its shadow borders are as sharp as the near side's; right for paper and linen, and for a leaf under about two pixels thick. Cost: a second set of lamp rays on the pixels that are sheets, so at most the lamps' part of the frame once more where a tree fills the picture; what faces away from every lamp on both sides asks none. *Judged on* a tree against the sun that fills the picture (its time), a lampshade with a lamp in it, a petal, a curtain before a lit window. The kernels here leave sheets out but for `Obj.pass` in `frame.slang`, which is this rule in one line.
   *How it may go in, from reading the 52nd's code (not tried):* a small lamp stands on one side of a sheet only, so one share a lamp serves both sides and no second set of rays is needed. In `shadows/trace.slang` a lamp's point weighs `max(dot(normal, d), 0)`; for a sheet `|dot(normal, d)|`, with the ray started on the side that `d` points to. `litLight` then gives such a surface `c` × (lamp at `n`) + `T` × (lamp's matte part at `−n`), both times that share. Only a large lamp that the sheet's own plane cuts gets a mean of two sides; weigh its points by `c` and `T` there. The sky and the measured fill do need a second half sphere (`sky/around.slang` and the fill's read, asked at `−n`), and that is the cost to measure on the tree. Tiles without a sheet must not pay for it: a kernel of its own, as for `GLASS`. `c5/far-side-52` (what a see-through thing's near side lets by) changes the same lines of `shared_rays.slang` and `trace.slang`, so it comes first.
1. **A hand before a candle.** `Inside` with constant `color`, `way`, `forward` on a mesh, whole or posed by points; a node of data `engine.inside_shares` (places, groups, walks, rows) keyed by the mesh at rest, `Inside`, lengths and the version of its code; then `engine.inside_light` (steps 1 and 2: lamps and sky at the places, exchange) each frame, and step 3 in `lit3d`, with the fine part left out ("the places alone" above: .28 to .84 off, where today is 1.3 to 37). One set of shares, one moment (the middle of the shutter) for the kept light. New shaders: `kept.slang` less its last kernel. *Done when* `hand@cut` and `candle` are within .6, drawn by the engine from the same scene. A shadow's edge on lit skin is softer than it should be. SDK: `Skin`, `Wax`, `Marble`, `Milk`, `Jade`. It touches `lit.slang` in one place, and needs nothing of `C5-cut-open`'s but the record. Refused by name: `shader`, a change in time, translucent bodies.
   *Where the shares live* (decided 2026-12-26): walks thrown on two kinds of card differ in the third digit, and a film whose frames come from both would show it. So the first worker that needs a body's shares writes them to the blob store under a key of (shape at rest, `Matter`, sheet of places, the walk's version), and all others read them.
2. **Fine shadows and thin things:** steps 4 and 5 (`fast.slang` as it is), for both views of a blurred frame (the kept light is shared between them, the fine part isn't). Leaves, fins, the red rim of a hard shadow on skin.
3. **Rims and folds, and close-ups:** the corners' factors, places by the film's cameras.
4. **glTF's two extensions** and the named materials in the guide for authors. Independent of 1 to 3.
5. **Copies and crowds, resting places, several surfaces as one body.** After it a bunch of grapes costs what one costs, and what rests costs nothing.
6. **Shapes and insides that change**; `Matter` by place in the walks.

1 to 3 give the pictures on this page.

## The programs

`build_times.py` how long the walks take. On the L4, with `slangpy` in a virtual environment, kernels compiled with exact arithmetic (`floating_point_mode: precise`, what the shader tool's `NO_CONTRACT` is for). `scenes.py` the scenes, `study.py` the frame and the exact walk, `ways.py SCENES [walks] [size] [time] [WAYS]` stills beside the exact picture (`fast` is the form, `full` the same with every level at full size), `film.py` motion, `melt.py` a shape between two, `times.py` times, `where.py` where a way is off, `pbrtcheck.py` against pbrt-v4. `BUILD_T=0`: shares from the first pose, as a build does; without it from the drawn one. `job.sh`, `go.sh` and `timed.sh` send work to the shared machines.

**Sources.** Christensen and Burley, *Approximate Reflectance Profiles for Efficient Subsurface Scattering* (2015); Cycles' random walk (source, 2026-12); OpenPBR 1.1; Jensen and others, *A Practical Model for Subsurface Light Transport* (2001: the measured table; the numbers above are from it, 1/(σₛ′ + σₐ)); Jensen and Buhler, *A Rapid Hierarchical Rendering Technique for Translucent Materials* (2002: light kept at points and gathered by a tree, which this is a child of); the Khronos drafts named above; pbrt-v4. The meshes: Rain by Blender Studio (CC BY), the XYZ RGB dragon (Stanford) and the bust of Max Planck, not copied into the repository.
