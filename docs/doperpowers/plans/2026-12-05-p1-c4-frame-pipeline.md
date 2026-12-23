# C4 — From rendered layers to an output frame

> **Parent:** [Phase 1](../specs/2026-12-05-phase1-studio-visual-core.md), child `C4`, read at f00641524 with root [`I4`](../specs/2026-12-05-palladion-design.md) and the [below-package design](../specs/2026-12-11-below-package-design.md), 4.7, 4.9, 4.11, 4.12, `N3` to `N5`. Dispatched 2026-12-23 to `C4-frame-output`. Code read at 3da684447, the forty-eighth landing's tree.

## What this is for

A film's colours are the ones its author wrote, whatever file it is delivered in; 2D meets 3D by one rule; and a film can show the same scene through a second camera, enlarged in a corner or side by side. The first two are felt only when they are wrong. The third is a shot authors cannot make today.

## What is there

| Acceptance | State | What shows it, or what is missing |
|---|---|---|
| Overlays mix in sRGB-encoded values, light is averaged linearly, the tone map runs once per class of steps | **holds** | `shaders/regions/compose_step.slang`; the loop's composite equals today's renderer word for word (`composite_gpu_test`, job group `n4-motion`), and today's renderer passes the closed-form fixtures (`reference`) |
| Views within one code of OpenColorIO | **holds, on today's renderer** | `frame_gpu_test`, `EachOpenColorIOViewIsWithinOneCode…`, both backends. The test goes when `N7` removes that renderer |
| An sRGB colour is the same bytes on sRGB output, under every look | **holds** | the output kinds equal the CPU reference exactly on both GPUs (`output_gpu_test`); looks: `package_test`. `PlanarInWorld`: only through today's renderer |
| Rec.709, Display P3, PQ | **missing** | both renderers refuse them by name (`FRAME_OUTPUT_TRANSFORM_UNAVAILABLE`) |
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

**One working space for every output** *(a change to `I4`, proposed; the rest of this section rests on it).* `I4` has sources converted into the output's primaries first and mixes translucent overlays there. Then a half-transparent shape has another colour in the P3 file than in the sRGB one: over pairs of ordinary colours the median difference is ΔE2000 2.3 for P3 and 3.4 for BT.2020, and the largest 18 and 21 (Manim's palette: median 0.7 and 1.1, largest 8 and 9). Instead the picture stays in linear light over sRGB's primaries, graphics white at 1, and not clamped: a colour outside sRGB has a component below 0, a highlight one above 1. The output's one step at the end converts primaries, applies the transfer curve and makes the samples. So a mix looks the same in every file, no pass before the output changes, and coverage kept for one output serves another. Lost: nothing today, since every authored colour is sRGB. A P3 image or colour, when an author can write one, enters as components outside 0 to 1.

**The outputs** (`settings.output_transform`, already in the preset's key; no schema change):

| Name | Samples | Tags (primaries, transfer, matrix) | Chroma sits |
|---|---|---|---|
| `sRGB` | as today | 1, 13, 1 | centre, as today |
| `Rec.709` | gamma 2.4 (BT.1886, how a reference display reads such a file) | 1, 1, 1 | centre, tagged |
| `Display P3` | sRGB curve over P3-D65 | 12, 13, 1 | centre, tagged |
| `PQ` | graphics white at 203 nits, peak 1,000 | 9, 16, 9, with ST 2086 and light-level data | top left, which H.265 asks of BT.2100 |

- All but sRGB are **10-bit video only**: `engine.out.surface10`. An 8-bit video, a still or a sheet of another output is refused by name, and a sheet of such a film is drawn in sRGB.
- One kernel for all three. It reads a 3×3 matrix and a table of straight segments, the form the 10-bit sRGB curve has now, so an output is data and not a pipeline. sRGB keeps its own path in the kernel.
- *Advisory:* the table goes where the one-pass outputs already keep the views' tables. Chroma at the top left reads 15 pixels where the centre reads 8; whether PQ is then fused or stored is decided by its time on an L4.
- The BT.709 file's curve is a choice: with the camera curve of BT.709 in place of BT.1886 the same samples would be shown lighter on a reference display. `Rec.709` is for whoever is told to deliver that; the default is not it.

**The default stays** sRGB samples tagged as such. The tag is a standard code point and states exactly what the samples are, so whoever follows it shows the authored colour. YouTube's upload page says that it converts this transfer to BT.709's (read 2026-12-23).

**Looks on PQ.** The picture up to about mid-brightness is the sRGB film's, and what the ordinary screen squeezes under white opens up to 1,000 nits. `vivid`: its own formula with the higher peak. `film` and `soft`: the same chain with a longer curve. `ACES 2.1`, which no look names, is refused on PQ. The curves are taste: the owner chooses on pictures, and until then PQ of a frame with 3D light is refused by name.

An overlay that adds light saturates at white today, which on PQ would darken a highlight under a glow; there it stops at the brighter of white and what lies below.

## A second camera

**A view is a 2D node.** It has a shape, a place in the drawing order, an opacity and may move, as any drawing does, and shows the scene through a camera of its own: a window onto the 2D scene, a 3D camera, or both. Without a 3D camera it uses the scene's, cropped to its window, which is the zoomed inset. Two views side by side are a split screen. A view shows no views.

- **2D content is drawn again, not copied.** The view's draws are the scene's under another placement, in a clipped group (schema 42), so an enlarged formula is sharp. This is evaluation alone; the renderer has everything.
- **3D content is a second `engine.view3d`** over the same 3D section, so meshes, shadows and formula surfaces are shared, on a raster of its own. A nested composite turns it into sRGB-encoded colour with coverage, with the same tone map and resolve, and the overlay reads that as a paint. The nested raster is laid on the frame's own pixels wherever the view is upright, so nothing is resampled; a turned view is read through a filter.
- *What this fixes for others:* `NX1` gains a list of views beside the one there is, `engine.overlay2d` an input list, and stage 5 one kind.
- *Alternative kept for measuring:* two halves of the 3D raster drawn with two cameras in one pass. It keeps the 3D samples under a caption and saves a pass, but cannot fade a view or put drawings under it. It becomes a fused form if a split screen costs more than its pixels.
- *Left open on purpose:* a camera that moves through layers at different depths, with focus. The study `cinematic-2d` decides what it must do. A view's window is therefore a camera value and not a baked transform, so that a layer's depth can enter it later.

## 2D motion blur

Measured before it is designed. Three forms compete, on a slow pan, a fast title and one small mover over a still page:

1. as many steps as the fastest shape moves pixels, tile by tile, equal steps shared;
2. one pass in which each of a pixel's 64 sample points has its own instant of the shutter, so that an edge costs what it sweeps and 64 instants replace 8;
3. today's eight steps, the baseline.

The second would also end the ghosts. It has to keep `b_s` correlated with moving 3D (root `I4`, "Correlated resolve across the shutter"). Finished 2D videos stay sharp by default, by the owner's ruling, so this comes last.

## Milestones

| | What | Judged by |
|---|---|---|
| `M1` | **The fixtures on the frame loop.** Every closed-form fixture as a frame description through the loop's own source, engine and outputs, one pass and unfused, on both GPUs; and each view against OpenColorIO on the patch set there. New: `PlanarInWorld` colour, a 12-layer stack over the swapped pair | within 1 code of the CPU's expectation, within 1 code across GPUs, the exact pixels exact. In the gate |
| `M2` | **`Rec.709`, `Display P3`, `PQ` for 2D and display-referred content**, to the finished file on NVENC and VideoToolbox | the samples equal a CPU reference exactly on both GPUs, stored and fused. In the decoded file: ΔE2000 under 1 for flat colours, on 4,096 random ones and every palette colour, in `Screen` and `PlanarInWorld`; tags and mastering data read back by a parser that is not ours. sRGB kernels: same bytes, same time |
| `M3` | **The looks on PQ** | the GPU within one 10-bit code of the curve's CPU definition; equal to the sRGB film's within 1 ΔE below the knee; the owner's choice, on two scenes seen before and, once frozen, one new |
| `M4` | **A second camera**: 2D window, then 3D, then both; SDK names with `C3`; an example of each | a view at the scene's own camera and full size equals the frame without it, byte for byte in 2D and within 1 code in 3D; a view of a 2D scene equals a render through that camera, cropped; ids; reuse of a still view. Times beside pictures on an L4. Two unseen scenes, one zoomed inset and one split screen, written by a session that has not seen the examples |
| `M5` | **2D motion blur** | against 256 steps, per pixel; time against speed in px a frame; the still parts' bytes unchanged |
| later | the look hook, with `C12`'s `N6` | – |

`M1` first, because it guards everything after it. `M2` and the schema half of `M4` then run side by side.

Colour is a property checked over an input space, so `M1` and `M2` need no unseen scenes. `M3` and `M4` are open-ended, and name theirs above.

## Not built, and why

- **8-bit video, stills or sheets in another output.** PQ in 8 bits shows bands, and a P3 still has no user yet.
- **MaxCLL and MaxFALL measured over the film.** They are written as unknown (0), which CTA-861.3 allows. Measuring them needs a reduction per frame and a value that crosses stored chunks.
- **HLG, Dolby Vision, HDR10+.** Nobody asked.
- **Playback checks** on phones, sites or players: ruled out by the owner, 2026-12-22.

## Progress

- 2026-12-23: the list above, from the code and the gate's jobs. Nothing built.
