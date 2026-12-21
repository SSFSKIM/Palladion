# Can a smaller grid choose the best raster mode?

[All four previously missing positions](#filling-the-missing-positions-changes-the-result)
now have native measurements, reported separately from the original
counts below.

**Use 1080p for the first screen of 4K raster choices, then check
4K itself.** At 320×180 the lowest-error mode was wrong on 15 of
53 comparable frames at 4K. Using 1080p cut that to five. The
remaining misses span five different origins, and the mode with
the lowest average error need not have the best worst pixel.

Predict the lowest-error mode at native 1080p and 2160p from a
320×180 test, then predict 2160p from 1080p. This compares **raster
accuracy**, not appearance, GPU speed or video quality after encoding.
Re-evaluate the scene and draw a new exact-area reference on each
native grid. Never compare one size to an enlarged or downsampled one.

## Before the run

Use every development math and illustration original in the library
at this pin. Three time strata per shot. Select the position with the
lowest SHA-256 of `c11-grid-v1/NAME/INDEX` in each third, boundaries
floor-rounded. No filtering on visual activity, motion, tag, key
uniqueness, edit or PDL support. Keep refusals. The pairwise sample
for all three transfers is the intersection of complete three-size
observations. No A1 or AMC 10. Use the existing independent K4
reference, one step, CPU modes Hybrid64, Mask64 and Analytic. No
changes of preset or shooting conditions in the booked experiments.

Primary metric: mean squared error in RGBA byte codes. Separately
check largest absolute code error, pixel count over eight codes,
mean and peak CIEDE2000. Do not combine metrics. At a proxy tie for
best make no prediction. At a native tie accept any best mode but
report these hits separately. Report rank misses and added error
relative to the best mode on the target, with ties and missing data.
Include a fixed Hybrid64 comparison. Count shot and chapter dependence:
these are not independent frame trials. Neither the selected time
slices nor the shots estimate a studio-wide distribution.

## Observed transfer

Plan and collection code at `e8a1f91a1`, including the native chapter
pair and the empty-glyph fix. [Raw evidence](grid-transfer.json.gz)
from the Linux x86-64 release tools: 18 shots (12 math and six
illustration), 14 origin labels, 54 positions, one refused at all
three extents. At `tetrahedron` 616 PDL v1 can't represent fractional
paint; no rounding, substitution or retry. **159** evaluated display
lists and exact-area references, **477** mode comparisons. All observed
fragment merges are retained: Hybrid64 and Mask64 each reported
overflows on seven frames at 180p, four at 1080p and none at 4K.
No reported gap violations. This tests each mode on the same list
at a given size, including its approximations. It does not test
whether the drawing itself is correct.

| Metric | 180p → 1080p | 180p → 4K | 1080p → 4K |
|---|---:|---:|---:|
| RGBA mean squared error | 10 / 53 | 15 / 53 | 5 / 53 |
| Largest code error | 2 / 10 | 2 / 10 | 1 / 33 |
| Pixels over eight codes | 11 / 45 | 14 / 45 | 7 / 51 |
| Mean CIEDE2000 | 8 / 53 | 11 / 53 | 3 / 53 |
| Peak CIEDE2000 | 4 / 11 | 3 / 11 | 2 / 31 |

Entries: wrong choices / unique predictions. The rest of the 53
are **abstentions**, not successful predictions. The full report splits
correct calls on tied targets from strictly correct ones. Compare
primary error to a fixed Hybrid64 choice using exactly the same frames:

| Proxy → target | Misses by origin | Mean excess MSE, proxy / fixed | Equal-origin mean, proxy / fixed |
|---|---:|---:|---:|
| 180p → 1080p | 6 / 14 | 848 / 1,305 | 903 / 1,495 |
| 180p → 4K | 9 / 14 | 353 / 328 | 410 / 441 |
| 1080p → 4K | 5 / 14 | 42 / 328 | 52 / 441 |

Units: millionths of a squared byte code **above the best available
mode on that target frame**. For equal origins, average the frames
within each project first. The 180p screen at 4K beats the fixed choice
under one weighting and loses under the other. In a follow-up check
omitting one origin at a time, equal-origin differences (proxy minus
fixed, same units) range from −173 to +139 for 180p → 4K, versus
−428 to −247 for 1080p → 4K. Not a confidence interval. Sparse
drawings dilute image-wide means; inspect outliers too.

At `recap` 38, Analytic beats Hybrid64 at 180p (largest error 13 vs
18 codes; 9 vs 36 pixels over eight). At 4K the comparison reverses:
**54 vs 17 codes; 629 vs 374 pixels**. Peak CIEDE2000 at 4K is
12.57 vs 6.57. This is not a proposal to switch mode frame by frame;
temporal quality, speed and GPU transfer are separate questions.

## Replay

The first command needs no binaries or reference movies. For the
other two, use the [raster tools](quality.md) and the locked circle
area narration blob. Compare the raw JSON SHA-256 to `ARCHIVE` only
on the same build; executable hashes are part of the record. Tool
settings and package hashes alone don't prove a frame was delivered.

```sh
tools/env python3 -B -m perf.c11.grid_transfer
tools/env python3 -B -m perf.c11.grid_transfer --collect > "$NEW_JSON"
tools/env python3 -B perf/c11/render_quality.py recap 38 --height 2160 --out "$NEW_IMAGES"
```

## Prospective replication on new science shots

With the [science draw](panel/science.md), repeat the same choice
on just the three new originals. Keep this nine-position development
follow-up separate. Before measuring: expect lower mean excess
4K MSE for a choice from 1080p than for one from 180p or always
using Hybrid64. Compare over the common frames where both proxy
winners are unique. Use the same cutoffs, tie handling and three
unfiltered time strata. Leave in every refusal and do not choose
an easier frame. Compare the earlier 18-shot report separately with
the no-argument command above; --collect follows the live library.

```sh
tools/env python3 -B - <<'PY' > "$NEW_JSON"
import json
from perf.c11 import grid_transfer as gt
names = {"thin_film", "impulse", "squeeze"}
rows = [gt.measure(item) for item in gt.draw() if item["name"] in names]
assert {r["name"] for r in rows} == names and all(r["tools"] == rows[0]["tools"] for r in rows)
print(json.dumps(dict(tools=rows[0]["tools"], shots=[{k: v for k, v in r.items() if k != "tools"}
                                                    for r in rows]), separators=(",", ":"), allow_nan=False))
PY
```

**The predicted advantage over 180p did not repeat.** At
`494e0b8c6`, the 180p and 1080p screens chose the same mode on all
six comparable frames, both wrong twice at 4K. Both beat always
choosing Hybrid64 on average, by only 13 millionths of a squared
code (237 vs 250 excess). Impulse transferred on all three. On
Thin film, both chose Analytic instead of Hybrid64 on positions 545
and 852. These two frames show the same diagram and aren't independent
examples. No overflows or gap violations were recorded.

All three Squeeze positions (409, 1096, 1288) were refused at all
sizes for fractional paint: a whole family of content within this
small repeat is absent. Do not pool the six comparable positions
with the old 53 or conclude that thumbnail choice is equally good.
[Raw data](panel/science-grid.json.gz), uncompressed SHA-256
`ed6a939aeef98b9d0ee8dad54c2bccb2cb57a37f0fb634f224c9cf998675e763`.
Read the JSON with `grid_transfer.report` as for the original.

## Filling the missing positions changes the result

**The chemistry refusals hid exactly the cases where the screens
disagreed.** The [float-solid follow-up](panel/float-solid.json.gz)
at `c1c910f87` revisits the same three science originals and
Tetrahedron. No redraw of the sample, changes to the packages or
snapping to byte colours. [PDL v2](../../tests/reference/PDL-FORMAT.md)
lets the exact-area and Tier 0 readers take the evaluated float32 RGB.

| Science choice at 4K | Incorrect / 9 | Mean excess MSE × 10⁶ |
|---|---:|---:|
| Select at 180p | 5 | 2,489 |
| Select at 1080p | 2 | 158 |
| Always Hybrid64 | 5 | 2,498 |

All nine lower-resolution predictions were unique at each size.
On all three Squeeze positions 180p picked Hybrid64; 1080p and 4K
picked Analytic. The two Thin film misses remain. At Squeeze 409
the native 4K Analytic MSE is 0.02252 vs 0.02912 for Hybrid64,
but its largest channel error is **24 vs 15**. The mean result does
not settle that trade-off. The whole new contrast comes from one
shot. This is a **follow-up after seeing missing data**, not a new
blind replication or a speed comparison.

On Tetrahedron 616, Analytic won by MSE at all sizes. Hybrid64 and
Mask64 each had 49 fragment overflows at 180p, eight at 1080p and
none at 4K, with no gap violations. Filling that one position in
the earlier 18-shot study gives 15/54 and 5/54 misses respectively.
Keep the two studies separate.

On Linux x86-64, re-exporting all 21 originals at the selected
positions reproduced all **177** previously available PDL hashes.
For the four remeasured shots, all 24 previously comparable
frame/size results matched in full, including the reference image
and the three candidate image hashes. The other 12 frame/size
results in this capture were previously refused.

Rebuild with the science command above adding `"tetrahedron"` to
`names`. The uncompressed archive digest is
`0769c7747ac65cdfed18cec55cbf42dc8515892a803ca5bf911372d19a3c459e`. To replay offline:

```sh
tools/env python3 -B - <<'PY'
import gzip, json
from perf.c11 import grid_transfer as gt
with gzip.open("perf/c11/panel/float-solid.json.gz") as f:
    rows = json.load(f)["shots"]
science = [s for s in rows if s["name"] != "tetrahedron"]
print(json.dumps(gt.report(dict(shots=science)), indent=2))
replacement, = [s for s in rows if s["name"] == "tetrahedron"]
initial = [replacement if s["name"] == "tetrahedron" else s for s in gt.load()["shots"]]
print(json.dumps(gt.report(dict(shots=initial)), indent=2))
PY
```
