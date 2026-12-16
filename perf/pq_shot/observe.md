# Does exact repair matter on real command streams?

**No on six inspected positions. Stop the general quality fork here.** The
advisor reported the following on 2026-12-16 UTC (performance-quality
message d0905098:130), running `578cb6585:cpp/media/tests/sparse/observe.cpp`.
The log, reproduction commands and projected IR keys are at
`c89a9d069:cpp/media/tests/sparse/OBSERVE.md`.
I verified its source and that the observer is byte-identical to the header
here (blob e192b35e6); the counts are the advisor's run, not independently
repeated. In each case the input was the complete fresh Hybrid64 first step
at 1920×1080, not recoloured, simplified or cropped. They checked all
complex pixels against **both** the original CPU mirror and the uncapped
64-lane sum and required matching overflow counters.

| Original positions | Complex pixels by frame | Merges | Pixels changed |
|---|---:|---:|---:|
| illustration 181–183 | 207,936 / 208,368 / 209,152 | 0 | 0 |
| recap 677–679 | 304 / 304 / 304 | 0 | 0 |

That is 626,368 complex pixels with no effect. It does not negate the
historical S1 overflows or the stress cases; these are different shots.
It does remove the motivation to pay a permanent shader occupancy cost
for the change on current evidence. Revisit only with representative
material showing a visible error.

The [all-mask experiment](peel.md) found a large but rare difference on
W-illus-flat. This does not imply that authored scenes using Hybrid64 need
a different resolve. A standalone observer for a **completed, dense**
StripBuffer can answer that question without retaining any capture files.
It requires only [observe.h](observe.h), not the harness or other headers
here. The interface matches `cpp/render/tier0` at `7d5ae66b8`.

```cpp
auto stats = pq_shot::observe(strips);
std::cout << stats << '\n';
```

Optional second argument: pointer to exactly width × height × 4 contiguous
floats of the CPU mirror's premultiplied RGBA for **this strip buffer**.
The observer then requires the six-slot arithmetic to agree with the mirror
in every complex pixel. The third argument defaults false; true also runs
the 64-lane reference on the non-spill complex pixels. Neither simple colour
nor point alpha nor picks are recomputed. Feed only complete ordinary
4-word tile headers, the CPU paint table and addresses in original
coordinates. For an independently computed mirror, the reported
`merges` should equal its `overflows`, **not** the distinct pixel count.

Each pixel with a first overflow runs the [continuation](peel.md) just
before the approximate merge; finish the approximate path normally too.
Read actual opacity flags, not whether an alpha is numerically close to one.
FILL and scaled ALPHA are equivalent to applying a full mask on the live
slots; empty-slot colours cannot influence a subsequent insertion. Compare
the continuation against 64 independent source-over loops and throw on
disagreement, including in release. The reference is over those same
commands after the same coverage construction, not against continuous area.

* `complex`: number of in-frame pixels using the six-slot algorithm.
  `checked`: number verified against the independent 64-lane reference.
* `changedQ24`: at least one premultiplied RGBA channel after rounding to
  2^-24 differs from the uncapped result. `gt1` and `gt4`: at least one
  such absolute difference exceeds 1/255 or 4/255 respectively.
  `maxQ24` is in 2^-24 units; multiply by 255/16,777,216 for codes.
  `xy` is the first maximum encountered in tile order (irrelevant when zero).
  Not an error in a finished picture or after Y5 storage.
* `activeReads`: suffix visits to nonempty commands covering the current
  column. `tileReads`: if every peeled class must rescan the complete
  remaining wide-tile list including commands for other columns and zero
  masks. Neither counts memory transactions. Maxima count visits on the
  most expensive pixel. Discovery and ordinary prefix work remain common.

Historical cross-check only: at `5197ba019` under
`spikes/s1/results/l4/2f895c6/verify_3f44d10/` the two lines each of
`verify_W-illus_s{1,2}_{hybrid64,mask64}.jsonl` report **the same**
`cpu_overflows` for both modes: 1,137 / 1,105 at 1080 and 959 / 903 at
4K for positions 0 / 30. This is the old S1 workload with 51 targets,
not W-illus-flat or the shipping implementation. No pixel-difference
magnitude is inferable from those totals. Structural reason to expect
agreement when other inputs match: complexity is decided before lone-edge
analytic coverage; that shortcut never runs on the complex cells that can
overflow. The evidence that matters is the actual error on current strips.

## Standalone reader control

Private `f31d8f034`, GCC 11.4. Run `bash perf/pq_shot/probe.sh observe_check`
on a granted lane, no input archive. The test constructs a 19×7 buffer
with 8×4 tiles, ragged right and bottom, empty and non-empty masks, offset
bases and three opcodes. It uses the separate finite model on the original
per-pixel commands **before** packing as the expected mirror, plus the
64-lane reference inside the observer. Two unused-function warnings came
from helpers in the other harness, not the observer. All 93 complex pixels
checked, 4,967 merges, first failures 41 opaque and 52 translucent. The
last line below is the intended negative: corrupting one channel in the
expected array triggered the mirror guard; test exit 0.

```
complex=93checked=93 merges=4967 spillPx=93 firstOpaque=41 changedQ24=86 gt1=28 gt4=1 maxQ24=282832 xy=17,0 seedTests=558 pending=104 resumed=104 classes=5888 activeReads=84973 tileReads=93227 maxActive=1088 maxTile=1152
six-slot result differs from CPU mirror
```

These deliberately crowded synthetic pixels test the decoder and both
continuations. They are not an incidence estimate for an authored shot.
