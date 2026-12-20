# The missing quantity is the visible area on each side of the ink

**On this crop, conditioning visible faces on the moving edge
reproduced every rounded edit jump of the clipped reference.**
Integrating unconditioned area much more accurately did not do
that. This is a comparison of backdrop estimates, **not** parity
with the four-point I4 output, a stock packed-only implementation,
or an estimate of continuous shutter error.

[Analytic study](README.md) `ccb3b72e2`; coordinator's joint source
`df7d026e4` adds the optional packed-transfer seam. Both runs PASS,
`e23c49497:docs/doperpowers/ledgers/2026-12-20-classroom-ink/{analytic,packed}.counts`.
Japanese Classroom by NovaZeeke via Benedikt Bitterli, CC BY 3.0.
Fixed Mid8 poses, f59→60. In the packed run the overlay colour
and alpha are quantized for final transfer and run comparison.
The geometric clip and normalization **still use the analytic
edge**, which is not recoverable from one packed RGBA and four
point alphas. Every error below is against the reference with
the **same transfer**. The columns do not measure packing error.

## Error where the geometric edge moves through a pixel

1,088 case×pixel transitions: 120 per (2,1) case and 152 per
(1,2) case, four cases per normal. Not 1,088 independent pixels.
Root the sum of component SSE divided by 3×1,088. Edit is the
change from original to coral after display. Compare signed
frame-to-frame jumps of that quantity, not whole-picture motion.

| Estimate | Analytic edit RMS | Packed edit RMS | Packed peak | Different rounded / >1 | Lost / spurious rounded jumps |
|---|---:|---:|---:|---:|---:|
| Four-point | .504880 | .504900 | 5.255 | 306 / 97 | 11 / 0 |
| Independent area | .204927 | .205028 | 3.146 | 119 / 11 | 2 / 4 |
| Independent high-order | .204927 | .205028 | 3.146 | 119 / 11 | 2 / 4 |
| Conditioned area | 1.48e−8 | 1.48e−8 | 1.04e−7 or less | 0 / 0 | 0 / 0 |

Original and coral picture jump RMS with packed transfer:
.29404/.56289 point, .07841/.22701 independent, both below
7.18e−8 conditioned. Parent vs child quadrature sensitivity in
the clipped reference is below 3e−13 RMS on all three fields.
This is not a bound on less smooth shaders or other scenes.

- The worst four-point edit jump is **not** a zero-weight fallback.
  At (962,502), (1,2) ≤, half opacity, all point weights are
  positive. Blue changes 0→−71 vs 0→−66 reference. Independent
  happens to match here. This arm also changes spatial sampling,
  so its whole error cannot be attributed to loss of correlation.
- At (962,499), (2,1) >, opaque, five runs and no visible
  fallback, blue jumps −38 point, −36 independent, −39 conditioned
  and reference. Independent high-order and independent centroid
  RMS differ by <1e−9 over the edge cohort: resolving the **wrong
  distribution** more accurately leaves the error.
- Opacity matters. Independent packed edit RMS .26527 opaque,
  .11707 half; point .48635 opaque, .52279 half. Conditioning
  is not simply dropping everything under a translucent mark.

## Runs, support and work

Across 147,456 scenario-steps, 5,072 are geometrically partial.
Both runs have 36,114 zero-weight point cases. Only 518 analytic
and 304 packed remain visible: 214 saturate to opaque, not newly
corrected point classifications. Of 25 geometric partial steps
with the eraser entirely behind opaque ink, the independent arm
leaks it 25 times analytically and 15 with the packed transfer;
the latter count excludes saturated records. Conditional has zero
partial leaks or misses. Threshold 1e−9 in normalized target mass.

There are 25,776 maximal runs, 7,344 boundaries and 3,672 returns;
opaque runs 5,328→5,490. Per arm, original view calls therefore
fall 20,448→20,286, with the same additional edit work. Streaming
vs offline reference gap ≤8.53e−14 codes. The 18.514-code cost
of collapsing a return into the first run is a **synthetic**
negative, not a classroom peak. All 9,216 underlying 3D opening
picks match, not a test of final Screen entity priority.

For one case over both frames, the point arm pays 73,728 four-lane
sample evaluations; each independent arm shades 27,047 whole
owners. Each partial-opacity conditioned case also shades 27,047;
opaque cases use 5,613–22,288. These are not time measurements.
Per normal, discovery visits 13,770 boxes, 181,050 local candidates
and visibility performs 201,962 polygon splits. Conditioning adds
779 or 911 edge splits, plus reduction of transmitted moments
per face. The two normals share neither coverage nor an inferred
lane-to-area conversion. The harness shares each normal's cut
across its four styles. No production or contract changes.
