# Withdrawn designs for the bake's order across external steps (C3 V5, 2026-12-12)

This directory holds three designs that were each written, read and withdrawn on the way to the stage page (`docs/doperpowers/plans/2026-12-12-p1-c3-bake-y-stage.md`, section 9). It also holds the architectural reads that withdrew them. Each design file is the copy as it stood when its read was made. Each read cites that design by its line numbers. Nothing here is in force.

| File | What it is | Why it was withdrawn |
|---|---|---|
| `step-runs-v1.md`, `step-runs-v2.md` | **Runs inside the stage** (`V1`'s first two versions): the step stage runs the release's order as several evaluations within one frame. | `read-1.md` and `read-2.md`. The package holds one value per frame per key. An order inside the stage must then persist its versions, be lowered, or refuse, and `AD18`'s section 3.5 had chosen lowering. The reads also found provisional samples that escape into ends, starts and captures, and states that the two sides cannot name at body calls. |
| `y-session-v3-keys.md` | **Keys across one external order** (the Y page's version 3): traced updaters stay traced beside one external order E. A version crossing E gets a key the compile owns (trackers, lag keys, exports), and a placement rule puts each traced clip above or below E. | `read-3.md` found the keys and the placement unsound: a final value invisible to its reader at a seam; "before the first call" that is not the previous frame; a placement that reverses a traced edge; and sparse keys with no valid clip. |
| `y-session-v4-all-external.md` | **All external with four open states** (the Y page's version 4): every updater runs as external, the order is exact in Python, and each read names one of four states from the event order. | `read-4.md` found nothing wrong in the order among updaters, and holes at every point of the interface: a read needing a version that no state holds; composed seeds at a cut; left-side calls of a key with no ending piece; one property needed in two states in one call; and a `Do` reset to its initial value. The stage page's closed table of read versions answers these. A read is served only on an admitted, pinned row, and every other read is refused by name. |

**Notes on the copies:**
- The copies are unedited, with one exception. `y-session-v3-keys.md` cited an earlier name for this directory (`2026-12-12-p1-c3-step-runs-withdrawn/`); it now cites this one.
- Some copies cite `python/palladion/animation/updaters.py` (the updater emitter's head 1) or `schedule.py` (its schedule module). These land with head 1 and with M1's stage 1.
- The other paths they cite are in the repository.
