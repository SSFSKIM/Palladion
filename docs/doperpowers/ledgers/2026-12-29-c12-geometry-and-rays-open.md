# Geometry, rays' structures and memory of the 3D frame: what was measured, and what is open

Written by gpu-driven-rendering at the owner's pause of 2026-12-28, so that the work can go on without the session that did it. The design it belongs to is section 7 of [the 3D picture](../specs/2026-12-24-c12-3d-picture-design.md). Triangles by the picture have [a ledger of their own](2026-12-25-triangles-by-the-picture-trial.md), whose last section names its open items.

All times are an L4's at 1080p with eight shutter steps, unless said otherwise.

## Rays' structure of a bent or recorded shape

It is refitted each frame, and a refit keeps the tree of the pose that it was built from. The crowd of 40 acting people, clocks held at 1,200 MHz, ms a frame:

| Structure | Frame | Of it, refit or build and the rays |
|---|---:|---|
| Refitted from the pose at rest, as before | 44.2 | the farther the pose, the slower the rays |
| Built anew each frame, quick / slow build | 55.9 / 60.6 | the build costs more than the rays win |
| Refitted from the film's own pose at the nearest whole second (`c12/n4-refit-keys`) | 40.2 | shadows' own rays 3.0 → 1.75, sky's 2.2 → 1.35 and 1.8 → 1.2 |

Those four are one series (pool job 12714). A second series of the engine's own code (job 16365) had a neighbour on the card, so its frames scatter (37.2, 41.0, 46.9 against 40.8 and 42.7). The passes that don't trace rays agree within 0.1 ms; the sum of all passes in the two undisturbed runs is 38.5 and 37.3 against 41.1 and 40.4. So it is about 3 to 4 ms of 41, and **building each frame is answered with no.**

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

`c12/n4-memory-order` chooses, among passes that may go next, the one that lets most memory go. On an earlier version one film's frame went from 2,783 to 1,509 MB of buffers that live within it, its images from 561 to 979, at the same time (97.9 and 96.7 ms against 100.0 and 96.3).

*Open:*
- It joins a landing after a walk of films under both fills (`walk.py`, #1245), sharp and at eight steps.
- A frame drawn again for want of room keeps what the first try held.
- The sea's stream of points lives beside the mirrors' own: two slots by nature of the pass.
- `PALLADION_GPU_QUEUE_MEMORY=1`, off by default: seven cases of `pld_loop_trace_test` state sizes that are smaller with it. They are to be restated if it becomes the default.

## Where the time is now

In `life_and_the_body` and `history` most of a frame is `many_lamps`, `lamp_shares` and `lit3d`: light, not geometry (incremental-animation's table of the 54th's films, on `c12/films-54-table`). In the crowd it is the lamps' shares and the sky's light, about 13 of 37 ms. More work on triangles gains little in these films until that is less.

*Weighed and left:* clusters for rays (`c12/n4-clusters`): built and faster in a trial, not in use, because an L40S stalled under them and the cause isn't known. One raster's fold on `c12/n4-raster-fold`: an unfinished trial with its measuring arms. Motion read from the triangle's number where one view serves the shutter.

## Not known

Nothing of this has been timed on a Mac, and `engine.copy_rungs` has not run on one.
