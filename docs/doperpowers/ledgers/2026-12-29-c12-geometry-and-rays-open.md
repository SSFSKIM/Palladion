# Geometry, rays' structures and memory of the 3D frame: what was measured, and what is open

Written by gpu-driven-rendering at the owner's pause of 2026-12-28, so that the work can go on without the session that did it. The design it belongs to is section 7 of [the 3D picture](../specs/2026-12-24-c12-3d-picture-design.md). Triangles by the picture have [a ledger of their own](2026-12-25-triangles-by-the-picture-trial.md), whose last section names its open items.

All times are an L4's at 1080p with eight shutter steps, unless said otherwise.

## Rays' structure of a bent or recorded shape

It is refitted each frame, and a refit keeps the tree of the pose that it was built from. The crowd of 40 acting people, clocks held at 1,200 MHz, ms a frame:

| Structure | Frame |
|---|---:|
| Refitted from the pose at rest, as before | 44.2 |
| Built anew each frame, quick / slow build | 55.9 / 60.6 |
| Refitted from the film's own pose nearby, a trial | 40.2 |

That is one series (pool job 12714): the build costs more than the rays win, so **building each frame is answered with no.** The farther a pose is from the one that its tree was built from, the slower the rays.

*As it is in the engine* (`c12/n4-refit-keys`, the pose at the nearest whole second; job 18715, alone on a card, three runs each): 36.8, 37.2 and 36.6 ms against 39.3, 39.9 and 39.6 from rest, **7 % less, with the same bytes** in the three frames compared. It is all in the passes that trace rays: the sky's own rays 1.92 → 1.26 and 1.62 → 1.01, the shadows' 1.60 → 1.20.

*A lesson:* the first version took the film's end in frames where Flicks were asked, so every figure rested at the film's first pose. It was faster than rest all the same, by about 3 of 41 ms, so the timing looked right. The test that compares the pose itself said it, once its suite ran to the end.

The pose goes by time alone: a frame is the same whichever were drawn before it. Shapes under 8,192 triangles share one second, since they lie in one product; larger ones go by their rig's node, so that a crowd isn't made anew in one frame.

*Open:*
- **A rig that reads what is worked out in the scene** (a value of another node) keeps that input at rest in the nearby pose, and its rays gain less. It would need the scene evaluated at the other second.
- **Another period than one second.** Not tried. Half a second helps fast motion and doubles the builds.

## Coarser copies

A copy that stands far away is drawn from a list with fewer triangles, for raster and rays alike (`cpp/render/view3d/src/copies.cpp`, kernel `engine.copy_rungs`; `PALLADION_COARSER_COPIES=0` turns it off).

| Film | Full | Coarser | Picture |
|---|---:|---:|---|
| `life_and_the_body` | 1,431 | 1,347 | single pixels of fine detail, rms ≤ .73 codes, not seen at 4x |
| `history` | 340 | 341 | same bytes: its copies stand too near |
| `chemistry` | 763 | 764 | same bytes |

*Open,* the first two by what they'd give:
- **Copied shapes that are posed** (a flock, reeds) draw every triangle at any distance.
- **Copied formula surfaces** keep their grid at any size. The rule should be one with triangles by the picture.
- Copies that let light through or have holes; lines on copies, which are drawn from the full mesh.
- The list of chunks is sized for the worst case.
- A last list by clustering, or a looser limit: not worth it on these films.

## Memory by the order of the passes

`c12/n4-memory-order` (6cef8b45ca, for the fifty-sixth) places a pass that opens a large buffer of its frame's own (from 64 MiB on, and only where several do) next to the pass that reads it. Before, all such writes went ahead of every reader that waits for a judgement, so large buffers lay side by side. L4, 1080p, a film's shutter, before and after, on the fifty-fifth's state d88adff3c8:

| Film | Largest unit: buffers within a frame + images, MiB | GPU, ms a frame | Bytes |
|---|---:|---:|---|
| `buildings_and_cities` | 544 + 478 → 274 + 522 | 54.5, 54.6 → 54.2, 54.4 | equal, 40 frames |
| `language_and_letters` | 234 + 411, the same | 50.9 → 50.9 | equal, 8 frames |

On the fifty-fourth, a film with five streams of 429 MiB alive at once went from 2,783 + 561 MB to 1,509 + 979 with an earlier version; the fifty-fifth no longer makes five there, so that case wasn't measured again. So it is worth much where several large streams overlap and nothing elsewhere. **The frame pool's peak in `buildings_and_cities` stayed at about 2,842 MB:** another unit or two frames at once set it, so a card gets no room back there yet. The walk of 122 films under both fills, sharp and at eight steps, found no difference in 244 runs (pool job 19013).

*Open:*
- What sets the pool's peak, now that the largest unit no longer does.
- `wide-1-astronomy` and `wide-2-history` weren't in the walk, since their generated pictures were missing.
- A frame drawn again for want of room keeps what the first try held. Slots kept so can't be shared: with five streams that is up to four of them. Making the cheap ones again instead would give the room back, for the time of making them.
- The sea's stream of points lives beside the mirrors' own: two slots by nature of the pass.
- `PALLADION_GPU_QUEUE_MEMORY=1`, off by default: seven cases of `pld_loop_trace_test` state sizes that are smaller with it. They are to be restated if it becomes the default.

## Where the time is now

In `life_and_the_body` and `history` most of a frame is `many_lamps`, `lamp_shares` and `lit3d`: light, not geometry (incremental-animation's table of the 54th's films, on `c12/films-54-table`). In the crowd it is the lamps' shares and the sky's light, about 13 of 37 ms. More work on triangles gains little in these films until that is less.

*Weighed and left:* clusters for rays (`c12/n4-clusters`): built and faster in a trial, not in use, because an L40S stalled under them and the cause isn't known. One raster's fold on `c12/n4-raster-fold`: an unfinished trial with its measuring arms. Motion read from the triangle's number where one view serves the shutter.

## The curve between samples, and the faces under it

`c12/n4-samples-between`, for the fifty-sixth: a surface that reads a given field goes through its samples by a curve, with slopes that are stored once a moment. The exact renderer's own writing of the rule agrees with it to rounding, slopes too (exact-3d), and C9 accepted its pictures against the exact ones: `field_paints` 20 at .23 codes RMS at 1080p, `relief` 100 at .24. Slopes for a map of 1000 x 1000 that changes every frame cost 1.9 ms on twelve threads.

On an L4 at 1,200 MHz, a 1080p picture of a field of 512 x 288 samples (job 16074, on 46b240a1ed): read straight .276 ms, by the curve as it was before .746, by this one .326. The paint that films use went from .795 to .407. It lands with `c3/field-folds`, which holds it.

*Open:*
- **`mends`' blue ring shows teeth along its crest** (C9). The curve isn't the cause: the ring as a plain formula has them as well. It has 32 faces each way, under four across the crest, and its light follows the formula more finely than its faces do. With 128 faces the error over the ring falls from 9.1 codes RMS to 3.2, and a dark dotted line on the crest and a too dark inner wall are left, neither traced. It is the test of triangles by the picture as the default, and then for surfaces that read a field, which have a fixed grid of 129 x 129 today.
- **A field seen from far away costs more:** at 2.13 samples a pixel 2.61 ms in place of 1.72, with nine reads in both. The cause isn't traced; each read brings four numbers now. The smooth passage between one and two samples a pixel has to stay.
- **How far normals carried at the corners lie from the curve's own** on `mends` and `relief`: the largest angle, promised to C9. exact-3d has both packages and their exact pictures.

## Not known

Nothing of this has been timed on a Mac, and `engine.copy_rungs` has not run on one.
