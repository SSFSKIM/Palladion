# C4 — From rendered layers to an output frame

> **Parent:** [Phase 1](../specs/2026-12-05-phase1-studio-visual-core.md), child `C4`, read at f00641524 with root [`I4`](../specs/2026-12-05-palladion-design.md) and the [below-package design](../specs/2026-12-11-below-package-design.md), 4.7, 4.9, 4.11, 4.12, `N3` to `N5`. Dispatched 2026-12-23 to `C4-frame-output`. Code read at 3da684447, the forty-eighth landing's tree.

## What this is for

**Aim** (the owner, 2026-12-23): a virtual camera and a finishing stage good enough for cinematic 2D and 3D. In the owner's order: one camera for everything; motion blur without ghosts; HDR as a better picture; bloom, halation, grain and grading over the whole frame, with clean edges where 2D meets glowing 3D. The Phase 1 list is the minimum. Where a rule caps the picture, the owner sees both versions with their cost and chooses.

The camera has [its own page](../specs/2026-12-23-c4-one-camera-design.md), agreed with `C3`, `C5`, `render-research` and `cinematic-2d`, and [another](../specs/2026-12-24-c4-world-layers-engine-design.md) says how the engine draws it.

## What is there

| Acceptance | State | What shows it, or what is missing |
|---|---|---|
| Overlays mix in sRGB-encoded values, light is averaged linearly, the tone map runs once per class of steps | **holds** | `shaders/regions/compose_step.slang`; the loop's composite equals today's renderer word for word (`composite_gpu_test`, job group `n4-motion`), and today's renderer passes the closed-form fixtures (`reference`) |
| Views within one code of OpenColorIO | **holds, on today's renderer** | `frame_gpu_test`, `EachOpenColorIOViewIsWithinOneCode…`, both backends. The test goes when `N7` removes that renderer |
| An sRGB colour is the same bytes on sRGB output, under every look | **holds** | the output kinds equal the CPU reference exactly on both GPUs (`output_gpu_test`); looks: `package_test`. `PlanarInWorld`: only through today's renderer |
| Rec.709, Display P3, PQ | **built** on `c4/video-outputs`, for the forty-ninth | `output-check` reads the finished file back; PQ of a frame with 3D light is refused by name until `M5` |
| Looks on PQ | **missing** | – |
| Default video transform and its tags from the standards | **holds, reason not written down** | the file says what its samples are: BT.709 primaries and matrix, sRGB transfer (H.273 code 13), limited range, chroma at the centre. `encode-check` reads them back. See "The default stays" |
| Mastering data | **missing** | belongs to PQ alone |
| `TM(mean L)`, the swapped pair in both readings, the label on a moving emitter, the edge along an outline, the overlay over 90% of a pixel | **hold on today's renderer** | `reference` and `frame-xbackend`. **Missing on the frame loop**, which draws every finished video on Linux: no runner feeds it a fixture |
| The 3D pass's buffers as a typed product | **holds** | `y10.v1`, `N3` and `N4` |
| Fused output equals unfused | **holds** | `FusedOutputsGpu`, `RasterOutputsGpu`, for the sRGB outputs there are |
| A second camera in a layer | **missing** | a composition has one camera (the first `Camera` node) and one view |
| 2D motion blur that costs what the motion does | **missing** | every distinct step of a moving overlay is a whole overlay node, always eight of them, and fast shapes show as eight ghosts. Tiles that no moving draw touches are kept, so part of the cost does follow the motion |
| Speed of `W-math` with and without blur | reported with each milestone | – |

## Rules this plan keeps

- An sRGB output's bytes do not move. Every kernel an sRGB video uses today keeps its bytes and its time; a slowdown past noise on an L4 is a defect of the milestone.
- 2D without 3D pays nothing for a feature it does not use.
- A combination that is not built is refused by name before the first frame, never drawn as something else.

## Colour on other outputs

**One working space for every output** (in `I4` since 2026-12-24; the rest of this section rests on it). `I4` had sources converted into the output's primaries first and mixed translucent overlays there. Then a half-transparent shape had another colour in the P3 file than in the sRGB one: over pairs of ordinary colours the median difference is ΔE2000 2.3 for P3 and 3.4 for BT.2020, and the largest 18 and 21 (Manim's palette: median 0.7 and 1.1, largest 8 and 9). Instead the picture stays in linear light over sRGB's primaries, graphics white at 1, and not clamped: a colour outside sRGB has a component below 0, a highlight one above 1. The output's one step at the end converts primaries, applies the transfer curve and makes the samples. So a mix looks the same in every file, no pass before the output changes, and coverage kept for one output serves another. Lost: nothing today, since every authored colour is sRGB. A P3 image or colour, when an author can write one, enters as components outside 0 to 1.

**The outputs** (`settings.output_transform`, already in the preset's key; no schema change):

| Name | Samples | Tags (primaries, transfer, matrix) | Chroma sits |
|---|---|---|---|
| `sRGB` | as today | 1, 13, 1 | centre, as today |
| `Rec.709` | gamma 2.4 (BT.1886, how a reference display reads such a file) | 1, 1, 1 | centre, tagged |
| `Display P3` | sRGB curve over P3-D65 | 12, 13, 1 | centre, tagged |
| `PQ` | graphics white at 203 nits, peak 1,000 | 9, 16, 9, with ST 2086 and light-level data | top left, which H.265 asks of BT.2100 |

- All but sRGB are **10-bit video only**: `engine.out.surface10`. An 8-bit video, a still or a sheet of another output is refused by name, and a sheet of such a film is drawn in sRGB.
- One kernel for all three. It reads a 3×3 matrix and a table of straight segments, the form the 10-bit sRGB curve has now, so an output is data and not a pipeline. sRGB keeps its own path in the kernel.
- PQ's chroma at the top left reads more pixels than the centre's. On an L4 one pass over a 3D view is then 11% slower than the stored picture (4K: 3.26 and 2.93 ms) and for 2D alone much faster (0.72 and 1.27), so it stays one pass there. On the Mac, in two planes, it took 1.5 to 1.9 times the stored form, which it therefore takes.
- The BT.709 file's curve is a choice: with the camera curve of BT.709 in place of BT.1886 the same samples would be shown lighter on a reference display. `Rec.709` is for whoever is told to deliver that; the default is not it.

**The default stays** sRGB samples tagged as such. The tag is a standard code point and states exactly what the samples are, so whoever follows it shows the authored colour. YouTube's upload page says that it converts this transfer to BT.709's (read 2026-12-23).

**Looks on PQ.** The picture up to about mid-brightness is the sRGB film's, and what the ordinary screen squeezes under white opens up to 1,000 nits. `vivid`: its own formula with the higher peak. `film` and `soft`: the same chain with a longer curve. `ACES 2.1`, which no look names, is refused on PQ. The curves are taste: the owner chooses on pictures, and until then PQ of a frame with 3D light is refused by name.

An overlay that adds light saturates at white today, which on PQ would darken a highlight under a glow; there it stops at the brighter of white and what lies below.

## The finish

Whole-frame effects of the engine's own, at stage 6 (display-linear, white at 1, not clamped): bloom, halation, a grade whose values may change over a scene, grain last. Up to white a flat colour passes the screen's step unchanged; above it light rolls off towards white and pales, on an ordinary screen at once and on a PQ one up to 1,000 nits.

**Bloom must not flicker.** The usual chain of halved pictures does: `cinematic-2d` found a test in which a small light that moved by a pixel changed the result by up to 98 of 255 codes, and by 0.13 in a careful version at about the same cost. So the judgement moves a small bright light by fractions of a pixel and compares the glow, shifted back; a still picture does not show it.

**What bloom starts from** *(settled with the [3D picture's design](../specs/2026-12-24-c12-3d-picture-design.md), section 5a)*. The look doesn't change under a finish, and a finish at strength zero gives the bytes of no finish. Beside the composed light the last drawing step writes a small picture, one value for each 4 x 4 pixels: 3D as the look would show it with a higher peak (100 times white, one constant for all outputs, so that a scene glows alike in SDR and HDR), layers and drawings as they are, by their visible share, without what is fixed to the frame. The level above which light glows is taken off there, for each class of samples and before the mean. Taken off the mean, a one-pixel light at 12 times white would not glow at all, and a larger one would flicker as it moves.

A mean over 16 pixels also forgets where in its cell a light sat: a 3-pixel light at 70 times white then changes its glow by 13 to 23 of 255 codes as it moves. So each cell has one more word, the light's centre and its spread in the cell, which brings that to about 1 (a numeric model, 2026-12-24; not yet on a GPU). The order at the end is: grade, author's effects, the bend of what is above white to the output's peak, grain, what is fixed to the frame, the codes. A half-transparent caption laid on before the bend would vanish over a flame.

**Exposure** is one factor a frame that acts before the look on 3D, and on the light of layers and flat drawings; after the look, a darkened highlight would be flat grey. Contrast with its pivot comes after bloom.

**Clean edges where 2D meets glowing 3D** *(the rule `I4` leaves open; proposed)*. Bloom is split in two: `(1 − k)` of the sharp light and `k` of the spread light. The sharp part keeps `I4`'s rule sample by sample, so an edge along a bright outline has no fringe. The spread part is smooth across a pixel, so adding it once a pixel errs by no more than `k` times its own slope there. The shot shows it: a drawn ray over the sun in the well.

## 2D motion blur

For layers it is rule 7 of the camera's page: a layer is added up over as many instants as it moves pixels, so the cost follows the speed and fast things leave no ghosts. A kept layer makes each instant one read. For flat drawings, which change by themselves, two forms are measured before one is chosen: as many steps as the fastest shape moves pixels, tile by tile; and one pass in which each of a pixel's 64 sample points has its own instant.

## Milestones

| | What | Judged by |
|---|---|---|
| `M0` | **The shot.** Shot 3 of the owner's set with `cinematic-2d` (Syene at noon, through palms and people to a well), drawn by a prototype outside the engine: all four parts, the Phase 1 list alone, and each part left out; mixing as light and as displayed values, per use; with and without the shutter; in HDR too | the owner |
| `M1` | **The fixtures on the frame loop.** Every closed-form fixture through the loop's own source, engine and outputs, one pass and unfused, on both GPUs; each view against OpenColorIO there. New: `PlanarInWorld` colour, a 12-layer stack | within 1 code of the CPU's expectation and across GPUs, the exact pixels exact. In the gate |
| `M2` | **The camera, first part:** standing layers with a distance, travel, focus, aperture, the shutter layer by layer | against a reference that adds up samples over lens and shutter; a scene without distances: same bytes, same time; the time of a layered frame on an L4 beside its picture |
| `M3` | **The finish** | each effect against its definition on the CPU, on both GPUs; a light moved by fractions of a pixel changes its glow, shifted back, by 1 code at most; a frame that asks for none pays nothing; the edge rule on the closed-form fixtures with a glow added |
| `M4` | **`Rec.709`, `Display P3`, `PQ`** to the finished file on NVENC and VideoToolbox | samples equal to a CPU reference on both GPUs, stored and fused; in the decoded file ΔE2000 under 1 for flat colours, on 4,096 random ones and every palette colour; tags and mastering data read back by a parser that is not ours |
| `M5` | **The looks on PQ** | the GPU within one 10-bit code of the curve's CPU definition; the owner's choice |
| `M6` | **The camera, second part:** leaning layers, 3D in the same space, views | a leaning layer against the reference; no line at a layer's plane; a view at the scene's own camera equals the frame without it; two unseen scenes, a zoomed inset and a split screen |
| `M7` | **Blur of flat drawings** | against 256 steps; time against speed in pixels a frame |
| `M8` | **One thing lit, the rest dimmed, in 3D.** `Brightness` on a solid and a group of 3D: a factor on the light that leaves a surface, before the look; beside it `Greying`, 0 to 1, that takes its light `L` to `(1 − g)·L + g·Y(L)`, `Y` its luminance, for drawings too; down a group what is left of the colour multiplies, `1 − (1 − g₁)(1 − g₂)`. On a drawing `L` is the draw's decoded colour; a layer's own `Greying` acts on its finished picture, as its `Brightness` does (both to be said in the property's comment). Both belong to the light that a point sends towards whoever looks: camera, mirrored ray and see-through surface alike, so a dimmed thing is dim in polished metal too. The matte light it throws into a room stays as it was, so no kept light is made again (`palladion-architecture-design`). What stays lit can be a named part of a model or a group of copies, never a patch of a surface: a number for each part's node and for each row of a table is enough. A film measured by that study takes its background to 6% of its light over 7 seconds. Science films do it in 23% of 204 moments counted by `science-animation`; opacity is the wrong picture and the dearest | the blood shot of that study; a scene that doesn't ask pays nothing; a dimmed group stays opaque, casts its shadows and stays under its glow's level |
| with `M3` | **Sharp from here to there:** two distances or objects `n` and `f` give the focus `2nf/(n + f)` and the aperture at which both ends are one pixel soft at 1080 lines. **An exposure measured, not followed:** a command measures a thing, or by default what is in focus with weight to the middle, towards .18, and prints the number to write, with the shares of the frame above white and below black. One number a shot; nothing follows by itself, since that pumps. A meter over the whole frame is wrong: in the clock the median of the scene's light before the look is .03 and is meant to be (`C5-cinematic-3d`) | the clock: within half a stop of the number found by eye; then the candle scene, whose face stands one stop under the middle |
| elsewhere | the lens over 3D solids: `C12-lens-3d`, since 2026-12-24. Here stay the camera's values and words, the lens over drawn layers, and the finish; they meet at the planes of blurred layers | |
| with `M5` | **`film` that keeps a strong colour.** In strong light `film` takes a scarlet to coral (linear .98 .04 .02 comes out as 237 93 68); `vivid` holds it (240 52 33) but turns dark reds purple and a warm glow brown. `science-animation` and the shot's maker chose `film` over a whole shot and wish for its darks with `vivid`'s hold. More saturation in the finish isn't it: the red stays towards orange and loses its form. In 23% of the moments that study counted, a colour carries a meaning. *First form* (`spikes/c4-camera/hold.py`): `film`'s darks and its brightest channel, and in the lights the light's own ratio of channels, paling only far above white; the scarlet is 235 50 34 with all of it. All of it flattens the brightest bodies a little, so 0.6 to 0.8 as the default is what the study would take, and an author may ask for all | the owner, on the blood shot and on scenes it wasn't made with: a face by candlelight, a sunset sky, a saturated blue lamp, a lit scene without a strong colour |
| 51st | **Light is averaged over the shutter and the lens, the picture over the pixel's area** (root `I4`, 2026-12-25), in today's composite: a lamp's streak over a bare background is as bright as before a wall (121 to 230 of 255 for a lamp of 12 seen a fifth of the time), and a bright thing's still edge is smooth. `c4/look-order`; `C12-densities` fills its part of `C` | the lamp, the spokes and examples before and after; no step where a bright edge starts to move; flat 2D and the inside of resting surfaces keep their bytes |
| after `C12-densities` | **A scene's haze over drawn layers too:** at distance `z` a layer keeps `2^(−z/half_at)` of its light and takes the rest from the haze, mixed as light; one haze for solids and drawings, as painters' aerial perspective | the market shot with and without |
| after `sharp_between` | **The camera's roll, and a free place.** `roll` is a value beside azimuth and elevation, an angle about the line of sight; `at` puts the camera at a point of the world, from which distance and angles follow; `turn` beside `at` takes a flown or tracked camera (names and rules: `C3`, 2026-12-25). Asked for by both shots that `C5-cinematic-3d` drew in the engine: from a photograph of the Earth to a clock face seen from the Pole there is no other way than the core's node. `project`, `label`, `travel` and layers at a distance follow the roll | the Earth shot's path, said in words, gives the same poses as its table |
| by `C12-densities` and `C12-package-shaders`, after the clouds | **An author's own air.** Today a pixel effect comes after the look and has no depth, so the Earth shot's air is laid over the finished picture as a screen, and a bright sun behind it would be wrong. *Agreed with both leads, 2026-12-25:* no second stage before the look, since one value a pixel would mix the air before an edge with the air behind it. Instead a package's shader answers what every layer of the [3D picture](../specs/2026-12-24-c12-3d-picture-design.md) answers: for a ray, from this depth to that one, the light it adds and the share it lets through. `Range air(Ray ray, float from, float to)`, light and share by channel; two ranges one after the other are the whole one. Then depth, edges, the shutter and the order with glass are the fold's, and `I4` holds as it stands | the Earth's air moved into it: the same picture where it passes today, right before a bright sun, and a frame without one pays nothing |
| later | **a veil** (`glare`, off by default) for a source thousands of times brighter than white: a star, a flash, a welding arc. Bloom starts from a look that ends at 100 times white, so such a source gives a disc with a soft edge where an eye sees a veil over the whole frame. From the light without that end, falling as one over the angle squared | the owner, from `science-animation`'s shot with and without; its light, veil and formula are kept in that study's `data/s1_veil` and `notes/s1.md` |
| later | the look hook, `static float3 eval(Params, float3 light, float peak)`, with `C12`'s `N6` | after `M5`'s picture is chosen |

For `M0`'s judgement to count as evidence of the built engine, one more shot, not seen before `M2`, `M3` and `M6` are frozen, is drawn by the engine itself.

`M0` and `M1` are done, `M4` is in its last checks. The owner chose all of `M2` and `M3` on 2026-12-24, in this order.

## Not built, and why

- **8-bit video, stills or sheets in another output.** PQ in 8 bits shows bands, and a P3 still has no user yet.
- **MaxCLL and MaxFALL measured over the film.** They are written as unknown (0), which CTA-861.3 allows. Measuring them needs a reduction per frame and a value that crosses stored chunks.
- **HLG, Dolby Vision, HDR10+.** Nobody asked.
- **Playback checks** on phones, sites or players: ruled out by the owner, 2026-12-22.

## Progress

- 2026-12-23: the list above, from the code and the gate's jobs. The aim raised by the owner; the camera's page agreed after three drafts; `M0`'s prototype draws stand-ins (layers, a leaning floor, a traced well, shutter, lens, finish); `M1` under way on `c4/fixtures-on-loop`. Nothing is built in the engine.
- 2026-12-23, later: `M0` drawn from `cinematic-2d`'s layers, whole and with each part left out; what it showed is in the camera's page, the source in `spikes/c4-camera`. It goes to the owner in `cinematic-2d`'s set, with the question whether to build all four. `M1` is done but for its run on Metal, which waits for the mini; an independent review found nothing to fix.
- 2026-12-24: the owner chose all four. `M1` is taken for the forty-ninth landing (0 of 29 fixtures fail on the L4; Metal at the merged head is in the queue). The working space, layers in the world and the order of the finish are in root `I4`. `M2`'s engine design is proposed and out for reading.
- 2026-12-24: `M4` is built, measured and offered for the forty-ninth: sRGB takes the time it took (4K fused 2.387 and 2.386 ms on an L4), `Rec.709` and `Display P3` about 0.1 ms less, `PQ` 0.9 more over a 3D view. Metal at the merged head is in the queue. `M2`'s record in the package is settled and its first step under way.
- 2026-12-24, later: `M1` passes on both GPUs and across them; `M1` and `M4` are merged into the forty-ninth. `M5`'s curves are written and checked outside the engine (branch `c4/pq-looks`, `spikes/c4-pq-looks`): the looks take a peak as a parameter and equal today's at peak 1 (`film` within 0.024 of an 8-bit code); on `PQ` a white surface in the key light stands at 171 nits in `film`, 193 in `vivid` and 159 in `soft`, all under the text's 203. Two choices of taste are with the owner. The same parameter gives bloom its light above white from 3D (`M3`). Under way for `M2`: the evaluator, the GPU passes, the author's words.
- 2026-12-24, `M2`: the package, the evaluator and a CPU reference are built (`c4/world-layers`, schema 49, under review); a scene without layers keeps its frame keys and its time to describe a frame within a few percent of noise. The passes draw sharp, blurred and smeared layers as the reference does (`c4/world-pass`). On an L4 at 1080p an average frame of a landscape (6 layers, 2.8 screens laid down) takes 1.7 ms and the busiest (18 layers, 7 screens, all moving, most out of focus) 5.9; estimated had been 5 and 10 to 15. The words are written (`c4/camera-words`) and C3 accepts them; a review found six silent faults, being fixed. `M3` has begun (`c4/finish`).
- 2026-12-24, evening: whole scripts are drawn on an L4 with the camera, sharp and blurred over the shutter, within 0.25 of 255 on average of the slow reference; two reviews (evaluator, passes) found 38 faults, being fixed. `exact-2d` derived the camera's arithmetic anew and agrees to 1 part in 10⁹. The finish is built: 0.15 ms at 1080p and 0.40 at 4K on an L4, equal to the approved lamp and noon pictures to the eye. **Metal:** nothing of the layers in the world is drawn on a Mac yet; it is refused by name and is the step after the landing. Step 2, drawings on planes, is designed and read by all it touches ([page](../specs/2026-12-24-c4-leaning-layers-design.md)).
- 2026-12-25: layers in the world and the camera's words are in the fiftieth's line (`c4/world-pass`, `c4/camera-words`); the finish passes all its tests on Vulkan and on Metal and comes with the fifty-first; the planes' evaluator is begun (`c4/planes`). On a Mac nothing of layers in the world is drawn yet.
- *Known and left, from the reviews:* two refusals whose message names a wrong cause (a step that reads a layout not yet made; `Seen` of an unbaked camera), a self-check that names a double fault differently on its two paths, the declared cost of `world2d`'s dispatch (nothing reads it on Vulkan), and no budget for changing layers before the refusal at 4 GB.
- *Later, with its gain:* a layer that holds a painted image or a soft picture is drawn again in every frame, since kept pictures don't take images yet. One that is a single image could be read directly as its picture. Worth it for painted scenes: it spares their whole drawing while only the camera moves. To be measured on the market shot.
- *Later, with its gain:* describing a plain 2D frame takes about 6% longer since layers in the world (0.282 to 0.300 ms on one processor, 2.25 to 2.44 at 8 steps). About 2% is more instructions, half of them in the overlay's paint walk; the rest is where the compiler places the code: a walk with fewer instructions measured slower. Gained back by a walk that does less, or by a build that places code by a profile, which would help every program.
