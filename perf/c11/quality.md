# Delivered quality belongs beside delivery time

Keep like-quality speedups separate from speed–quality trade-offs.
For each selectable option retain the actual route and settings, measured
time through the same consumer, clip and reference identities, the quality
record, and the positions to review in motion. A lower error to one reference
does not measure visual richness or preference. Don't rank different
productions, devices, encoders or quality presets by a single score.

## Existing evidence: the five preview scenes

`bench.py quality GATE_RUN --host mac` (or `l4`) reads the completed
K9 encode-check, not the examples job. K9 renders a package without frame
cache into each sink and compares the decoded HEVC on that device against
**its own** NV12 conversion of that same package. It separately checks the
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
- The gate's normal output without detail remains readable. Missing
  local and temporal measurements are not inferred from PSNR. Inspect
  source and result around flagged positions before attributing a
  quality problem or choosing between options.
