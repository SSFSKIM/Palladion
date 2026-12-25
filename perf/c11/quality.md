# Delivered quality belongs beside delivery time

The physics raster measurements and example comparisons below
predate [Noto Serif](screen30/noto/README.md). Running these commands
with the new label geometry is a new trial, not a reproduction.

Keep like-quality speedups separate from speed–quality trade-offs.
For each selectable option retain the actual route and settings, measured
time through the same consumer, clip and reference identities, the quality
record, and the positions to review in motion. A lower error to one reference
does not measure visual richness or preference. Don't rank different
productions, devices, encoders or quality presets by a single score.

## Before encoding: 2D raster quality

[Resolution transfer across the development library](grid-transfer.md)
checks whether the preferred mode on a small grid still minimizes
each error at native size. It is a separate, later CPU sample.

```sh
tools/env cmake --preset release
tools/env cmake --build --preset release --target palladion palladiond pld-ir pld-overlay-pdl pld-tier0 pld-exact pld-compare
tools/env python3 -B perf/c11/render_quality.py physics 532 --height 2160 --out "$NEW_DIR"
```

Use a new directory per run. For a 2D [library shot](library/README.md)
and selected zero-based positions, this builds its actual package, writes
the evaluated display list at the requested resolution (one shutter step)
and compares three CPU raster modes to K4's independent exact-area
reference on **that same list**. Inspect the full-resolution PNGs and
error maps beside `report.json`. No video encoding, GPU, time estimate
or new pass threshold. The exact-area comparison isolates rasterization;
it cannot judge a wrong scene, text layout, artistic intent, motion or
features already lost in conversion to the list.

Examples with the CPU tools of `9cab1df93`. Entries are RGBA PSNR (dB)
and maximum absolute code error. A smaller picture of the same scene is
not the reference for the larger one.

| Shot : position | Size | Hybrid64 | Mask64 | Analytic |
|---|---:|---:|---:|---:|
| physics : 532 | 320×180 | 49.13 / 20 | 48.94 / 20 | 54.11 / 21 |
| physics : 532 | 640×360 | 53.48 / 17 | 51.73 / 17 | 55.75 / 30 |
| physics : 532 | 1280×720 | 58.83 / 15 | 54.52 / 16 | 58.83 / 37 |
| physics : 532 | 1920×1080 | 61.01 / 15 | 56.22 / 19 | 61.10 / 36 |
| physics : 532 | 3840×2160 | 63.80 / 18 | 59.04 / 18 | 63.81 / 37 |
| illustration : 138 | 1920×1080 | 59.21 / 20 | 58.51 / 20 | 53.60 / 55 |
| illustration : 138 | 3840×2160 | 62.44 / 20 | 61.33 / 20 | 56.58 / 55 |

At 4K on the physics frame, the analytic and hybrid modes differ by
only 0.01 dB, but the largest CIEDE2000 difference from the reference is
13.53 vs 5.81. On the illustrated frame, the analytic mode has 7,099
pixels beyond eight codes vs 2,247 for hybrid. These are review leads
from two frames, not a perceptual ranking. The 21 comparisons include
neither a timed alternative nor a claim that each mode is an available
production preset.

## One-thread CPU mechanism trial

`raster_trial.py prepare` emits a JSON bundle of six display lists
(physics 532 and illustration 138 at 720p, 1080p and 2160p). Use a
clean commit with the release builder and overlay exporter above. Pipe
the retained bundle to `tools/measure python3 -B perf/c11/raster_trial.py run`
inside a booked, isolated CPU checkout synced from that exact commit.
It needs the release pld-tier0, pld-exact and pld-compare targets there.
Keep the header, all six rows, the command's status and the booking
record. A missing row is incomplete, never a smaller winning sample.

Each mode is timed six times per list in rotated, mirrored order. Each
process builds strips and resolves once on one thread. Add those two
intervals *within one invocation*, not their separate medians. The clock
excludes parsing, compositing over the background and writing the file.
Every measured output must match the bytes compared to the same machine's
independent exact-area reference. The reported time is the median of the
three mirrored means. A mode leaves the observed frontier only if another
is faster in all three and no worse in RGBA PSNR, peak code error, pixel
count beyond eight codes, mean and maximum CIEDE2000. There is no claim
of statistical separation or perceptual interchangeability. Keep the
individual error maps for visual review: regenerate them with
`render_quality.py` above at each listed position and height, and match
the PDL, exact reference and each candidate SHA-256 to the trial before
linking them to these times. Neither CPU cost nor a single position
predicts a film's GPU or delivery rate.

### Results on palladion-cpu

[Raw rows](raster-8d6c06e18.jsonl), 2026-12-15, release at
`8d6c06e18`. Host-alone booking, nice 10, lock held from before
the first list through the final comparison. First and last samples
14:58:04–14:58:51 UTC, one-minute load 0.10–0.61, zero stolen ticks.
Exit 0; all 108 measured images had the corresponding local candidate
hash, and all six independent reference images also matched across
hosts. Each cell below is **milliseconds / peak CIEDE2000 error**
for one frame. These are not video rates.

| Frame | Size | Hybrid64 | Mask64 | Analytic |
|---|---:|---:|---:|---:|
| physics : 532 | 720p | 24.16 / 5.07 | 22.63 / 5.81 | 22.33 / 13.47 |
| physics : 532 | 1080p | 44.65 / 5.55 | 43.00 / 6.48 | 42.59 / 13.05 |
| physics : 532 | 2160p | 146.64 / 5.81 | 142.51 / 6.75 | 138.98 / 13.53 |
| illustration : 138 | 720p | 60.64 / 7.48 | 57.05 / 7.48 | 54.47 / 21.55 |
| illustration : 138 | 1080p | 98.12 / 7.08 | 91.17 / 7.08 | 86.45 / 21.44 |
| illustration : 138 | 2160p | 256.70 / 7.27 | 229.02 / 7.27 | 223.35 / 21.36 |

On the 4K illustration, Mask64 used **10.8% less time** than Hybrid64
with the same peak error to two decimals, but 3,166 rather than 2,247
pixels differed by more than eight codes. Analytic used **13.0% less
time** than Hybrid64, but 7,099 pixels exceeded eight codes. Its typical
time was lowest on all six lists, though it lost one of three mirrored
comparisons with Mask64 on the 4K illustration. All three modes remained
on the observed frontier at every point. This does not select an engine
default or establish that the differences matter in motion.

## Existing evidence: the five preview scenes

`bench.py quality GATE_RUN --host mac` (or `l4`) reads the completed
K9 encode-check, not the examples job. K9 makes a package's finished and
lossless videos without cache (`palladion master`) and compares the decoded
HEVC on that device against **its own** lossless frames as NV12. (Runs before
the 52nd took them from the encode job's NV12 sink.) It separately checks the
lossless output against RGBA. Its [K4 comparator](../../tests/reference/README.md)
supplies the measurements and existing gate verdict. Neither the archive nor
this adapter supplies a paired timing.

At `a356a2b7b`, run `20261214-164602-thirtieth-a356a2b-2633`, 640×360,
each host rendered 1,612 fresh frames for hardware encode and reused
1,657 positions. The table shows each clip's **lowest** per-frame plane
PSNR (dB), with zero-based review position and plane. Different devices'
source images and encoder choices may differ: these are not paired options.

| Clip | mini | palladion-l4 |
|---|---:|---:|
| foundation_seams | 54.02 (1320 Y) | 51.74 (1680 Y) |
| expr_surface | 53.68 (360 Y) | 51.49 (480 Y) |
| vertex_form | 55.61 (480 Y) | 53.09 (480 Y) |
| circle_area | 57.14 (306 Y) | 54.69 (300 Y) |
| camera_pixels | 54.88 (99 V) | 49.82 (95 V) |

Two reasons to keep individual positions, not just an average:

- On `camera_pixels`, the worst plane on both hosts was **chroma**. Luma
  alone would have sent a reviewer to frames 91 and 60 instead.
- During reuse, at least one plane's PSNR changed on 112 of 1,657
  transitions on the mini and 297 on the L4. These are **review leads**,
  not counts of visible flicker. The archived K4 output has no signed
  residuals. Equal PSNR can hide equal and opposite errors; matching
  render keys do not independently verify identical source bytes.
  Temporal error for those historical clips is unknown, not zero.

## Original and edit: validation-only delivery diagnostic

In a booked `c11-revision-check` job, add `--decode-quality` to the
`pilot.py` command (requires release `pld-ir` and `pld-compare` with
`--quality-detail`). Never add it to the timed job. It needs a direct
redraw in validation, so it works with the ordinary two-arm plan but not
the seeded-only study. The [three-arm cue comparison](cue.md) includes
one direct redraw and **requires** this option on its check. Otherwise
this is opt-in: an absent report means unmeasured, not bit-exact delivery.

After normal validation, use the actual HEVC files from the direct
redraw and replay each original package losslessly without cache
(`palladion master --sink readback`), converted to NV12 by
`examples/tools/encode_check.py`. Require a matching package, binary, device,
driver, validation level, preset key, render epoch and ordered render
keys. Decode the verified files without changing rate, resolution or
bit depth. This reference is a deterministic replay, **not** a capture
inside the hardware encoder. It cannot establish correct rendering or
distinguish encoder damage from a nondeterministic source.

`decode-quality/pair.json` points to the two files by hash and records
per-plane spatial and temporal errors. Compare only with an accepted
timing that names this validation run and has the same plan, binary,
boot and parity reference (including the decoded hashes of both files).
A matching decoded hash does not imply matching bitstream bytes or
equal quality before encoding. The producer does not report every
encoder setting; this does not identify a selectable codec option.

K4 loads both files in memory. Its raw JSON reports under `first/` and
`edit/` use windows of at most 128 MiB per input stream, named by
zero-based start with exclusive ends in the index. The last position
of each window is the next window's first; it contributes context but
is scored once. `all_windows_pass` is the conjunction of existing K4
verdicts. A low PSNR is retained, not a capture failure or a new C11
threshold. The merged metrics have no separate K4 verdict. Raw NV12
planes stay in private scratch (two full files for one version at a time).

## New comparisons

Use the pinned decoder and K4 path as in K9. Compare a candidate against
a matched pre-encode source from its own renderer path, not another path
whose compositing or transfer function may differ. This isolates damage
during delivery; check rendering against an appropriate independent
reference and compare pre-encode color and IDs separately.

```sh
tools/env build/release/bin/pld-compare yuv "$SOURCE" "$DECODED" \
    --size "$SIZE" --pix-fmt nv12 --timestamps "$SOURCE_PTS" "$DECODED_PTS" \
    --profile decode-scene --quality-detail --json "$REPORT"
tools/env python3 -B perf/c11/bench.py quality-clip "$REPORT"
```

`--quality-detail` is opt-in. It reads the same planes as the verdict;
no second conversion. `quality-clip` keeps the comparator's verdict even
for a failing quality threshold, but refuses an incomplete or mistimed
sequence. It is not a new gate. A single comparator report cannot
establish the renderer, package or speed; preserve its provenance beside it.
The result keeps `k4_checks`; with no checks, `k4_pass` is null rather than
promoting a comparator invocation without a profile to a pass.

For a selectable path, give `quality-clip` an additional `--option FILE`.
This JSON object records the **active** `preset`, `preset_key`, render
`output_kind`, `dither` (name or "off"), `codec`, `encoder_settings`
(object), `positions`, `reference_format` (nv12 or yuv420p), and
`source_sha256`, `review_clip_sha256`, `comparator_sha256` of the reference
planes, delivered file, and original K4 JSON bytes respectively. Use that
same clip identity in the associated timing evidence. The adapter checks
report identity and length; the producer must supply the actual settings,
review material and matching inputs. The old K9 archive lacks some of these
fields: `option` stays null, not a guess at today's defaults. K4 measures
8-bit samples here. Do not cast a higher-depth reference to 8 bits and
label the result a native high-depth comparison.

- Pool per-plane **squared errors**, not dB, treating a null per-frame
  PSNR as an identical plane with zero error. Null pooled dB denotes
  bit identity. Peak code errors include position and row-major sample
  index in that plane (half resolution along each axis for U and V).
- Temporal RMS measures consecutive changes in the signed error
  `decoded - source` per plane, in 8-bit codes. A static bias is not
  motion. The first frame has no previous sample. On byte-identical
  adjacent source frames, any nonzero change in residual is a change
  in the decoded image. Record these positions without declaring a
  perceptual threshold. Across cuts or motion this is not a measure of
  motion-compensated flicker.
- New paired validation records retain a SHA-256 per position of
  **tight NV12** (active Y rows followed by active interleaved UV),
  first for the staged source replay, then the decoded output. These
  are not a capture of the hardware encoder's pitched input surface.
  The archive preserves each pair as `nv12_sha256` in the frame data
  and reports half-open change ranges in `picture_changes`. Older pairs
  omit these fields; never infer equality from matching error scores.
  See the [cue control](cue-run/reconstruction.md) for a case where the
  unchanged prefix and suffix both matter.
- The gate's normal output without detail remains readable. Missing
  local and temporal measurements are not inferred from PSNR. Inspect
  source and result around flagged positions before attributing a
  quality problem or choosing between options.
