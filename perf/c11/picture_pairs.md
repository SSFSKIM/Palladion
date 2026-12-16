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
PDL v1 cannot carry fractional color codes. **overlay** is the
renderer’s CPU Hybrid64 transparent overlay, including its alpha,
without compositing a background. It can accept fractional colors.
Compare within one mode only. Both refuse Tier 1 draws and cards.
A refused position makes both neighboring comparisons unavailable.
A same-key pair that renders differently aborts the probe.

## Full library: where can a changed key hide the same overlay?

[Linux x86-64 rows](picture-pairs-linux.jsonl) from `af966fac2`, one
original timeline per shot. The two narrated examples use the locked
fixtures from `ci/blobs/k9.json`. All 31,668 positions accounted for;
3,468 had Tier 1 draws or cards. This is a census of the current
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
