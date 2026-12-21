# Does centering still help over an entire authored shot window?

**Frozen before the full-frame measurements.** The moving glint was
deliberately aimed at an earlier residual. The same pair cannot decide
a general shutter policy, and a cropped ray plan cannot price a full
opening. Test five other two-frame windows at native 1920×1080, in
the original, unedited SDK scenes. This is a Screen-only generalization
check; no artificial chair, 3D surface, or fixed glint crossing.

| Input under perf/c11/library | Frames, inclusive | Reason |
|---|---|---|
| illustration | 116–117 | the earlier parallax flight, outside the lift edit |
| linearity | 522–523 | inside the camera zoom, thin counter-scaled strokes |
| standing_wave | 158–159 | a continuously driven pulse, including the low-contrast ghosts |
| standing_wave | 640–641 | the updater table indexed by rounded frame time, not a smooth sweep |
| illustration | 11–12 | held opening control |

The unit of replication is a window, **not** a pixel; these are five
windows from three scenes, not a representative distribution. Do not
replace a static or adverse case with something easier to score. The
only script files in question, relative to `perf/c11/library`, SHA-256:

```
629979eacb15f94907436908cf945f162c5805d4727d661991133f04396b7dff  illustration/scene.py
9f20ed2b2a493c13228e671931429ce49db21e827e320af9e15add3acfe192ad  linearity/scene.py
d8c107b168f06b0229fb8238c6b6623f71a0746b5daf7978199a5bac09a17701  standing_wave/scene.py
```

## Comparison

Eight original left edges, eight and sixteen synchronized midpoints,
and a common 64-midpoint comparator. Respect each frame's actual
duration. Midpoints are the odd times returned for twice the display
count, not interpolated pictures. Preserve the authored background,
stock precision, run ordering and actual exposure start. Use an
independent opening solve for MID; compare every opening label against
the left-edge image and count errors from substituting the first
midpoint. No label or comparator may select the colour samples.

Compare continuous endpoint and signed jump RGB, changes of spatial
contrast, and rounded differences at all pixels, including those
unchanged in the control. Also examine loss of narrow local extrema,
not just a mean divided by millions of untouched pixels. Distinguish
an input which holds for a frame from a frame whose motion the
candidate missed. The 64-midpoint comparison is a finite sensitivity
test; a tie against it does not establish continuous integration.
Weighted aggregation across shots is not an acceptance test.

The monolithic reference exceeded the 1 GiB guest ceiling in the
[earlier study](PHASE.md#cost-of-a-dense-control). Keep that ceiling
and all self-checks. Realize the same requested instants in bounded
groups where the snapshot representation permits it, and report any
window that cannot be admitted. No wall-time or native performance
claim follows from this controller.

## Outcome

**Carry 16mid forward as a separate quality option in the CPU
experiments. Do not replace the preset.** It reduced the error in
frame-to-frame changes in all three smoothly moving pairs, without
losing or adding a single strong narrow extremum (threshold 16)
in any of the ten frames. The other two pairs tied at every tested
rate. The result concerns the five windows chosen above, not all
animation and not elapsed time.

[Full receipt](holdout-full.counts), [score definitions and zoom
detail](../../../../perf/c11/pq_incremental/n1/holdout_score.md).
Each triple is 8left / 8mid / 16mid. Jump RMS is in continuous
RGB codes over all pixels. The >1 count instead rounds each endpoint
before subtracting; any channel qualifies.

| Pair | Jump RMS | Jump off by >1, pixels | Peak absolute jump error, codes |
|---|---:|---:|---:|
| Parallax | 2.748 / .849 / .197 | 150,527 / 45,717 / 15,154 | 84.36 / 36.10 / 11.54 |
| Zoom | 2.845 / .655 / .190 | 28,658 / 18,935 / 7,986 | 100.37 / 40.55 / 11.94 |
| Pulse | .710 / .103 / .033 | 6,545 / 1,356 / 522 | 46.83 / 14.29 / 5.22 |
| Frame table | 0 / 0 / 0 | 0 / 0 / 0 | 0 / 0 / 0 |
| Held | 0 / 0 / 0 | 0 / 0 / 0 | 0 / 0 / 0 |

The lower RMS at **eight** is not a uniform improvement. On the
zoom, 8mid missed 1,934 of the reference's 38,869 rounded changes
between pictures; 8left missed 1,386. At 16mid that fell to 191.
Even at 16mid the pulse lost seven weak extrema under the threshold-1
test. These are not object counts.

### What happened inside each exposure?

The separate `holdWithin` diagnostic compares consecutive instantaneous
composited linear RGB values before integration, not point alpha, owners
or rounded frame differences. Count a varying site once per exposure,
then sum the two exposures. A miss here means the 64 samples vary but
all of the candidate's samples agree. Even very small differences
count. Conversely 16mid saw variation absent from 64mid at nine
parallax sites and two zoom sites: the grids are not nested.

| Pair | Varying at 64mid | Misses at 8left / 8mid / 16mid | Incorrect picks using first 8mid |
|---|---:|---:|---:|
| Parallax | 420,512 | 19,719 / 18,481 / 7,751 | 15,373 |
| Zoom | 54,323 | 3,239 / 3,100 / 736 | 2,749 |
| Pulse | 9,793 | 827 / 741 / 344 | 418 |
| Frame table | 96,113 | 0 / 0 / 0 | 0 |
| Held | 0 | 0 / 0 / 0 | 0 |

The frame-table pair is **not static**. Its [rounded frame
index](../../../../perf/c11/library/standing_wave/scene.py#L250)
switches at the midpoint. All three schedules captured the same
mixture, and both endpoint images matched 64mid. Four 16-step
reference batches per exposure each collapsed to a single stored
step, while a single 16mid batch spanning the switch stored 16.
The pair therefore took **8** full reference resolves versus **32**
at 16mid. Exploit adjacent identical poses before preparing strips;
do not assume the sample count predicts the work. The held pair
matched at both endpoints too, with only two 16mid solves.

Opening-only selection matched all **20,736,000** labels in the
independent 8left check. Using the first centre instead would change
18,540. See [what still needs an opening](CLOCKS.md).

### Reproduction and limits

Source `1c3d0d852`, Linux release, `pq-holdout palladiond pld-ir`.
On one pinned CPU at nice 18 with a private short TMPDIR,
PALLADION_ROOT set and `ulimit -v 1048576`, run
`tools/env python3 -Bu perf/c11/pq_incremental/n1/holdout.py SHOT FIRST`
once per row. The program checks the source, SDK timeline, package,
ordinary eight-step keys, full snapshot and independent realizations.
The 64mid groups carry open runs across boundaries. Where a resource
could switch representation, all 64 ticks are checked before slicing.
This is not a monolithic 64-step snapshot or key.

An earlier pair of [measurements](holdout.counts) ended with the guest
guard yielding after the zoom driver passed (shell status 77). Review
also found that frame differences alone could not answer the within-
exposure question. The complete run adds that diagnostic, checks the
inherited address-space ceiling and resets retained strip capacity per
arm. Scores, opening checks and frame identities matched the original
two rows. All five complete runs exited cleanly; highest child RSS
574,024 KiB. These work counts include neither a native comparison nor
a measurement of how long the extra opening costs.

## Inspection at output resolution

These are **diagnostic crops**, chosen after scoring near large
8left jump residuals. They do not select the scoring population.
Each row is one frame; earlier above later. Within each row, left
to right: **8left · 8mid · 16mid · 64mid**. View at 100%.

![Wing in flight, 116 and 117](parallax.png)

The pale sweeping outline in the second frame shows separate stripes
in both eight-sample pictures. Moving the samples helps alignment,
but does not remove the repeated edge. Sixteen smooths it substantially;
a faint ripple remains compared with 64. Art from the SDK's
[illustration](../../../../perf/c11/library/illustration/scene.py)
uses Microsoft Fluent artwork under the
[MIT licence](../../../../perf/c11/library/illustration/FLUENT-LICENSE.txt).

![Camera zoom, 522 and 523](zoom.png)

![Pulse, 158 and 159](pulse.png)

The zoom's cross and the crown of the pulse look much closer across
columns than the wing does. A high peak at a single edge does not
imply a comparably large change across a whole object.

At `e47d56148`, set `PLD_HOLDOUT_CROPS` to a fresh absolute directory
for each of the three moving pairs. The holdout driver writes P6
RGB directly from the scored images at (696,440), (360,96) and
(1504,432) respectively. Each panel is 256×144, joined without
scaling or a second transfer. The 45 score rows per pair matched
the earlier full measurement exactly. The exports are optional;
the two control pairs have no diagnostic crop.

## Does the improvement last beyond one frame change?

For these two actions, **yes**. The same pair centred in a run of
six consecutive frames shows much smaller fluctuations at 24mid
than at 8mid. This is a [dense schedule comparison](cadence.counts),
not a claim about the cost of computing either schedule.

At each pixel subtract the 64mid reference first, then compare
successive changes of that signed residual. A smoothly moving edge
can cause large, real acceleration in a pixel. The second difference
of the *error* does not charge the shared acceleration against the
candidate. Each row covers 8,294,400 pixel triples. RMS and peak
are continuous RGB codes. Alternations count distinct pixel-channels
whose rounded error changed sign twice in a row. A zero breaks the
sequence. Strong turns are rounded temporal peaks or troughs with
both steps larger than one code.

| Shot and frames | Midpoints | Second difference RMS / peak | Alternations | Missing / extra strong turns |
|---|---:|---:|---:|---:|
| Parallax 114–119 | 8 | 1.378 / 71.34 | 7,323 | 5,131 / 2,734 |
| | 24 | .134 / 9.88 | 211 | 44 / 25 |
| Zoom 520–525 | 8 | 1.303 / 88.60 | 1,952 | 677 / 284 |
| | 24 | .137 / 13.63 | 100 | 12 / 10 |

For example, at zoom (205,633) the red channel across frames
523–525 went 0 → 2 → 255 at eight samples, 0 → 45 → 255 at
24 and 0 → 46 → 255 in the reference. The two outer frames
agree; a single late rise changes the apparent motion. Not every
site improves. Counting largest absolute rounded channel error in
the second difference per pixel triple, parallax had 436,983 better,
38,641 worse; zoom had 143,551 better, 6,549 worse. The others tied.
The worst increase was four codes in each sequence. Of 49 opposite
turns at eight samples on parallax none remained at 24.

At `02974dd7b`, build `pq-cadence palladiond pld-ir` and run
`cadence.py illustration 116` and `cadence.py linearity 522`
under the [same guard](#reproduction-and-limits). All twelve
central image hashes (two shots × two frames × three schedules)
matched the [earlier uniform run](refine.counts). The
[streaming diagnostic](../../../../perf/c11/pq_incremental/n1/cadence.md)
retained 157,755,416 B excluding current images; highest process
peak was 656,724 KiB. These are fixed screen positions over four
three-frame windows, not tracked features, a perception threshold
or a proof of convergence against a continuous shutter.
