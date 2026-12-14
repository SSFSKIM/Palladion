# Following numbers: what a number that follows a value costs

C3 `V6` M2 (execution file `docs/doperpowers/plans/2026-12-05-p1-c3-v6-math-text.md`, "M2 — numbers that
follow a value"): the evidence `C1` asked for once the glyph-choice member is built. A following number is one
equation whose composed source holds every glyph its range can show; each digit slot is one `Glyph` node that
names its ten items and draws the one its `Choice` selects, placed by a `Translation` over a few `Tracker`
registers (`python/palladion/tex/following.py`). The default format (|v| < 10^6, two places) is 12 glyph nodes,
11 registers and the value tracker: 24 nodes per number.

- `following_numbers.py` builds a scene of ten numbers in one of two forms through the daemon:
  - **following:** each counts from 0 to its own target over the whole scene (`ChangeDecimalToValue`, linear), so
    every frame shows new digits;
  - **candidates:** the following form with each slot spelled as the glyph-choice member replaced it: one glyph node
    per item the slot may draw, each drawing only where `Visible` (an expression of the same registers) says the value
    chooses it. It is the like-for-like pair of the following form: `measure.py --same` checks that the two draw the same
    outlines with the same transforms at frames through the counting;
  - **constant:** the same ten numbers at their targets, held: a glyph node per character, no registers. The control.
- `measure.py` builds the three and times, per frame over every frame, `pld-ir keys --steps 1`, `pld-ir keys --steps 8`
  (the snapshot producer: evaluation and the frame key, at one and eight shutter steps) and `pld-ir evaluate` (the
  evaluator with its full scene dump: it formats every node's transform and properties each frame, hidden candidates
  too, so its column is no evaluator-alone figure and decides no comparison of evaluation cost), the arms' order rotating from run to run, each timed command under the machine's measurement lock
  (`tools/measure`), the load average beside it.

The row to compare against is the form this one replaced, ten numbers as ten glyph nodes per slot with nine hidden
(V2's tiling at 966 glyph nodes on `palladion-l4` under load 8 to 10): 2.0 ms a frame with all drawing and 2.1 to
2.4 ms with one in seven drawing; 8.9 and 6.0 to 6.5 ms at eight shutter steps.

Timed runs go on a quiet machine, on the coordinator's word, never as a side effect: no pass or fail number.
Both need a release build of the targets `palladion`, `palladiond`, `pld-ir` and `pld-measure`; the daemon runs in a
short runtime directory of its own under the system's temporary directory. `--check` builds both forms and runs
each command once, untimed and without the lock, to show the workload runs:

    tools/env python3 perf/workloads/following_numbers/measure.py <out> --check

## Rows

**2026-12-14, `palladion-l4`, at 15b098ceb** (its engine bytes are 297bde3f4's). One booked quiet line, built for the
release preset. The one-minute load was 0.74 at the start, 0.78 before timing and 0.78 to 0.87 while timing. The run
used 300 frames and 9 runs, arms alternating. Values are ms per frame, the median over 9 runs (min to max):

| form | `keys --steps 1` | `keys --steps 8` | `evaluate` |
|---|---|---|---|
| following (ten numbers counting, 24 nodes each) | 0.588 (0.587–0.596) | 3.221 (3.217–3.289) | 4.236 (4.230–4.620) |
| constant (the same ten held, a glyph node per character) | 0.139 (0.137–0.143) | 0.138 (0.137–0.141) | 1.371 (1.362–1.378) |

**Across loads, not like for like:** V2's tiling, the form this one replaced, measured 2.0 ms at one step and 8.9 ms
at eight shutter steps, under a load of 8 to 10. This row ran under 0.78. The ratio is about 3.4 at one step and 2.8
at eight, but it is not a speedup until both forms are timed in one quiet line. The tiling would have to be built
at this head, with its arm interleaved with this one's.
