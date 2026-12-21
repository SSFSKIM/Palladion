# Do changed keys mean changed pictures?

Count adjacent changes of `pld-ir keys --steps 1` where **every float
byte** in the CPU color buffer is identical before and after. This is
not a test of whether the renderer can decide that before doing the
work. A reused picture does not necessarily preserve picking, shutter
integration, arbitrary backdrops or the GPU result.

Use the [library setup](library/README.md). The additional CPU-only
target is opt-in. Each name runs its entire original timeline, with
the stage and private daemon of the shot library. The probe streams
results, retaining only the previous picture for comparison. Omit
names for all shots; reference rendering of dense illustrations can
be very slow. Keep full-length runs even when most frames are refused.

```sh
tools/env cmake --build --preset release --target pld-picture-pairs
tools/env python3 -B -m perf.c11.picture_pairs exact linearity camera_pixels
tools/env python3 -B -m perf.c11.picture_pairs overlay linearity camera_pixels
```

Both modes use 1920×1080 and one shutter step. **exact** is the
independent 2D area reference over the PDL background, with the same
stroke and flattening defaults as `pld-overlay-pdl` and `pld-exact`.
PDL v1 refused off-grid RGB. [PDL v2](../../tests/reference/PDL-FORMAT.md)
can carry float solids but still requires a byte background. The
historical refusals below have not been reclassified. **overlay** is the
renderer’s CPU Hybrid64 transparent overlay, including its alpha,
without compositing a background. It can accept fractional colors.
Compare within one mode only. Both refuse Tier 1 draws and cards.
A refused position makes both neighboring comparisons unavailable.
A same-key pair that renders differently aborts the probe.

The separate [movie comparison](panel/chain/README.md) uses
`pld-picture-pairs PACKAGE luma` to stream one 1920×1080 byte plane
per position over stdout. This takes the same CPU path as **overlay**,
including fractional paints, but requires black behind the overlay
and fails the whole comparison on Tier 1. It measures neither float
equality nor the encoded product.

## Full library: where can a changed key hide the same overlay?

The adjacent-picture rows below, the partial arm64 subset and the
edit footprints all predate the [Noto Serif recording](screen30/noto/README.md).
The counts and pixel comparisons stay with those builds. In particular
do not join their producer writes to a new key stream by position.

[Linux x86-64 rows](picture-pairs-linux.jsonl) from `af966fac2`, one
original timeline per shot. The two narrated examples use the locked
fixtures from `ci/blobs/k9.json`. All 31,668 positions accounted for;
3,468 had Tier 1 draws or cards. This is a census of that build's
library, **not** a random sample of productions. An identical overlay
is a possible opportunity, not a proof of reusable output or saved time.

| Split | Shots with comparisons / tried | Positions | Adjacent key changes | Unobservable changes | Equal / observable changes |
|---|---:|---:|---:|---:|---:|
| Development | 17 / 19 | 23,823 | 15,473 | 734 | 147 / 14,739 |
| A1 anchors | 3 / 4 | 7,845 | 5,220 | 1,336 | 18 / 3,884 |

The development result is **1.00%** weighting each observed key change
equally. The median shot has just **1 / 1,765** (mvt, 0.057%); eight
have none. Omitting linearity leaves **54 / 13,474** (0.40%). In
contrast, on the 16 fully comparable development shots alone, 6,919
adjacent pairs already have the same key (21,407 positions minus 16
first frames minus 14,472 changes). Keep that ordinary hold opportunity
separate from the additional 147. Whole-picture equality says nothing
about the frequency of small local edits with most tiles unchanged.

Only six development runs span more than one changed-key transition:
linearity (85 matches), row_swap (14 at 1081–1084, 1086–1087 and
1092–1099 during the arc reveal), projectile (2 at 2720–2721). The
other 46 matches and all 18 anchor matches are singletons. cube_shell,
expr_surface and discs have no comparable pairs. foundation_seams has
267 comparable changes and 75 unavailable; none of the 267 match.

The ten shots also tried in overlay mode on arm64 agree on change
counts and equal runs. Their ordered row hashes agree in only four
cases; a key can differ across builds. This comparison does not check
cross-machine pixel identity.

### Reproducing the counts offline

Each Linux row includes one `transitions` character per position:
s = start (including a restart), e = equal, d = different, t = Tier 1,
c = color refusal. Uppercase means the key differs from its predecessor.
This preserves the comparison and key-change information needed to
recount even the two sides of a refusal. See `test_replay_linux_census_without_rendering`
in [test_picture_pairs.py](test_picture_pairs.py). It does not reconstruct
the keys or pixels themselves.

The initial run retained digests, not raw position rows. To recover them
we regenerated the original key sequences, combined them with the equal
runs and whole-shot refusal status, and reran the mixed-refusal shot
foundation_seams. **All 23** reconstructed or rerun streams matched
the original SHA-256s before compaction. That establishes a match to
the earlier record, not a second independent rendering of the library.

## Initial subset

[Partial rows](picture-pairs-partial.jsonl) on arm64 at the SDK of
`82ab68e85`. The run stopped for host load. Absent shots are unknown,
not zero. The first run is not a representative draw. The denominators
below count **observed key changes**, not all frames. `equal_runs`
lists inclusive zero-based destination positions, so [622,667] means
positions 621 through 667 are identical while every frame key changes.
`rows_sha256` hashes the tool's ordered position, frame key and result
stream. Key digests need not survive a new engine build.

| Shot | Exact equal / observed | Overlay equal / observed |
|---|---:|---:|
| linearity | 93 / 1,167 | 93 / 1,265 |
| camera_pixels | 0 / 150 | 0 / 150 |
| circle_area | 0 / 90 | 0 / 90 |
| area_scale | — | 0 / 351 |
| illustration | — | 0 / 285 |
| physics | — | 0 / 1,102 |
| tetrahedron | — | 0 / 818 |
| vertex_form | — | 0 / 486 |

The two modes agree on all ten runs in linearity. 98 more key changes
touch a color refusal in exact mode. The two sustained runs (579–617
and 622–667) account for 85 of 93 matches. Both occur during the
zoomed tangent reveal. The other eight matches are isolated. This
supports investigating the visibility of **parts of paths**, not
expecting comparable whole-picture reuse on other timelines. A full
camera move, local change or fade that alters even one float fails
this equality test, even if most tiles can be reused.

## How local is a revision that changes the key?

At native 1080p, the 16 development edits changed **1.11% of pixels**
among 8,324 changed nonholds. At least one RGBA float bit differed in
2.45% of 64×4 cells. The experimental Worker path wrote 7.98% of cells,
including clears and full fallbacks. These are three different costs:
actual bit changes, the area touched at this grid size, and the area
covered by the producer's decisions. None measures elapsed time.

```sh
# Read the frozen join without building or rendering:
tools/env python3 -B -m perf.c11.footprint
# With release tools above: remeasure CPU changes on the current SDK.
tools/env python3 -B -m perf.c11.footprint camera_pixels linearity zoom
```

To feed the same verified CPU pairs to a separate consumer without
rendering overlays, use `tools/env python3 -B -m perf.c11.footprint
--export "$NEW_DIR" physics linearity zoom`. Omit names for the 16
base edits. Use a new directory; never join data from a partial export.
Each shot supplies `input/NAME.pldn`, `edits/NAME-edit.pldn`,
`edits/NAME-edit.json` and `edits/NAME.keys.gz` (JSON original/edit key
arrays). The optional zoom variant keeps the label `zoom` in filenames,
metadata and manifest, distinct from `linearity`. Check the final
`manifest.json`: a false
`matches_archive` means these are new inputs, not a reproduction of
the frozen join. The command needs the CPU package tools, the SDK and
any locked assets, not a GPU or the picture comparison executable.

Compare original and edit at the **same position**, not neighbors.
Exclude equal IR keys without rendering them. For every different key,
render both independent CPU Tier 0 overlays at one step. Of 11,326 such
positions, 3,002 have the same edit key as the preceding edit position.
Keep their measurements in the record but omit them from the nonhold
comparison: a continuously staged edit can repeat that picture.
A reader skipping whole file parts may lose that predecessor. Only five
of the 8,324 comparisons were bit-identical. Weight by changed nonhold
position here, **not** by independent project or production frequency.

| Workload | Nonholds | Changed pixels | Touched cells | Worker writes | Dense cells |
|---|---:|---:|---:|---:|---:|
| 16 development shots | 8,324 | 191,026,051 | 1,650,794 | 5,377,891 | 67,424,400 |
| standing_wave | 1,160 | 10,513,784 | 298,370 | 2,333,766 | 9,396,000 |
| projectile | 2,104 | 3,091,639 | 56,148 | 492,630 | 17,042,400 |
| physics, 612–629 only | 18 | 884,742 | 8,415 | 10,016 | 145,800 |
| camera_pixels | 45 | 2,256,016 | 31,723 | 364,500 | 364,500 |
| Extra zoom edit, **not** in total | 258 | 1,116,100 | 137,012 | 2,057,456 | 2,089,800 |

**Why keep camera negatives?** The extra linearity edit changes the final
zoom width from 0.15 to 0.1501 about the same center, moving a point at
the old horizontal edge by about 0.64 pixels. It changes only 0.209%
of pixel values on the nonholds but the producer still writes 98.45% of
cells. Do not extrapolate from the ordinary linearity edit (result highlight padding:
1,750 touched vs 3,340 written cells). Conversely, standing_wave alone
accounts for 54.6% of the 16-shot excess of writes over touched cells.
Test changes to the producer there alongside physics and both camera
cases. A scalar count cannot prove that the right cells were written.

### Provenance and replay limits

[Compact join](footprints.json.gz), Linux x86-64, SDK and engine at
`9a3bec1a0` with C11 probes. Original and revision packages were built
once per input pair. Checked all 23,801 pairs of frame keys and positions
against both the independent CPU key lists and the Worker projection to
IR. The consumer study (`14b4f48f0`, identical decompressed routes at
`6bf4d6202`) used adaptive groups, 4 MiB of metadata per shot and
full-selection packing. Its decisions use description digests, not
the projected IR keys. Only the extra zoom has description changes at
equal IR keys (four, all zero writes). They are listed in `excluded`.
Each `counts` entry is [zero-based position, pixels, cells, route,
writes]. A hold's zero writes are **not** a claim that its source
matches the old version. The archive includes package, key stream,
probe and consumer CSV digests. Remeasurement rebuilds the CPU side,
not the experimental Worker or its commands.

Relative to the [earlier key archive](parts.md), refreshed builds retained
the same within-shot equality patterns for all 16 pairs, but changed
actual keys in flask, projectile, row_swap and tetrahedron. An unchanged
script and equal hit counts cannot justify joining another build's
position-level producer data. Do not equate transparent float changes
with a change in final 8-bit codes, decoded video, depth or selection IDs.
