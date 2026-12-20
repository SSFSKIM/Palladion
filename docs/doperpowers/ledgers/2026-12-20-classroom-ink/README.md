# A moving Screen edge over the classroom reveal

One private analytic discriminator: keep the **same ink and runs**
but change how the backdrop is measured. Does conditioning each
visible face on screen transmission prevent the errors of both
independent averaging and four-point visibility?

This follows [root I4](../../specs/2026-12-05-palladion-design.md)
and [the composite](../../../../shaders/frame/composite_common.slang)
for the per-step quantities and run transfer. It does not change a
contract, propose an estimator for native use or take timings.
[Results](RESULT.md) separate the unquantized control from a second
pass with the verified packed Screen record. Opaque flat triangles, direct lighting, no
shadows, textures or transparency beyond this single overlay.
[Japanese Classroom by NovaZeeke](http://www.blendswap.com/blends/view/75940),
[Mitsuba version by Benedikt Bitterli](https://benedikt-bitterli.me/resources/),
CC BY 3.0. Keep the credited conversion with its full modification
and licence notice, and the AgX assets with their notice.

## [Frozen stimulus](plane.h)

Global raster X right, Y down at 1920×1080. Test all 1,152 unit
squares x=944…991, y=496…519. Original and eraser recolour at
f59 and f60, with eight uniform Mid8 poses (2j+1)/16 per frame.
Opening 3D ownership is a separate four-ray query at the integer
frame, before the overlay. Not a test of overlay entity policy.

Both frames repeat the following samples (580aaa8a:406). For each
normal (A,B) = (2,1) or (1,2), take both D ≤ 0 and the strict
complement D > 0 as ink, opacity 1 and ½, eight cases total.

    D = A(X−962) + B(Y−500) − d[j]
    d = [1,1,58,155,287,155,58,1] / 32

Straight encoded sRGB (.125,.75,.9375). At a pixel let
t = d[j] − A(x−962) − B(y−500). Forward coverage is the CDF
of the sum of uniforms on [0,1] and [0,2]: the positive-part
squares of t, t−1, t−2, t−3 with signs + − − + divided by four.
The other coverage is its complement. Evaluate b at the four
ordered standard positions even for the area arms. At (962,500)
the state sequence is A A B C C C B A: **five runs**, not three.
The opening colour pose includes a 1/4096 cap, and its complement
covers all four points. No frame-specific placement or fitting.

## [Alternatives](measure.h)

Every method accumulates one maximal consecutive run at a time,
using identical analytic (encoded premultiplied RGB, alpha, four
lane alphas). Normalize **before** the run. See [transfer](TRANSFER.md)
for the sky, scene weight, AgX, encoded over and display-linear
averaging rules. Never normalize a measured area by a packed alpha.

- **point4** uses four actual nearest ray hits and the I4 weights
  proportional to 1−b, uniform quarters at zero sum. Count both
  opaque and visible fallbacks. A visible fallback can occur
  only for opaque ink and partial coverage here.
- **independent** shades each visible face at its whole centroid,
  averaging by its whole area regardless of ink. Full overlay
  coverage still enters the final composite. This is deliberately
  wrong when visibility and ink correlate. **independentHigh** is
  the same mistake with high-order rather than centroid integration.
- **conditional** uses the [batch and split geometry](CUT.md).
  For each original face combine outside mass and first moment
  with (1−opacity) times their inside counterparts. Shade that
  face once at the resulting centroid, even if it is hidden
  there. Normalize by the measured transmitted mass including sky.
  No views merged across poses, no four-shade cap. Fully opaque
  steps have no retained contribution.
- **clipped reference**: [separate projected z partition](reference.h)
  followed by half-plane clipping, not the candidate's cone
  subtraction. Compare both per-face side masses and first moments.
  On each fan triangle evaluate the three-point rule on four
  children; **low** uses three points on the parent. Normalize the
  reference by the closed-form transmission, not the candidate
  sum. A separate backwards run reducer supplies the reference
  pictures and is checked against the streaming result. This is
  a spatial comparison at identical times, not a continuous shutter
  oracle. Both paths share the shader and view model.

## [Reading results](compare.h)

- `inkCase` heads the work per scenario. `inkRuns` counts point
  zero-weight fallbacks and their visible subset (sliver), run
  comparisons, closures and actual view counts. `inkSupport`
  records conditional eraser mass errors at partial edges before
  film, threshold 1e−9 for presence. `hiddenTarget` means the
  visible eraser lies entirely under opaque ink in that partial
  pose, not that a centroid is hidden by a triangle.
- Charge one opening pick pass in each alternative. The unweighted
  point shades are shared across all cases; a single point case
  pays all of them. Geometry work is logged per normal. One
  independent case pays discovery, visibility, whole-face moments
  and independent shades. One conditional case pays discovery,
  visibility and split work plus its own weighted combination and
  shades. Both sides and opacities share the split in this harness.
  Do not charge the three point/independent/conditional strategies
  to each other. The projected oracle, centre rechecks, independent
  high, low and batch reductions are controls. Reported payloads
  exclude allocator overhead and the audit bundle is not the
  storage of one stream.
- `inkPair` heads [error rows](compare.h) per scenario: raw
  component SSE / maximum absolute error@pixel / count above one
  rounded level; RMS = sqrt(SSE/(3n)). `different` counts any
  byte difference for original, coral, displayed edit. Left and
  right are complete frames **inside the crop**. Jump is later
  minus earlier signed error. Lost/false count missing/spurious
  nonzero rounded edits (or nonzero changes of edit for jumps).
- `edgeJump`: any partial geometric cut; `overlapJump`: eraser
  visible in the same pose as a partial cut at either endpoint;
  `hiddenJump`, `sliverJump`, `returnJump`: respectively hidden
  target, visible point fallback, and return to an earlier partial
  record after a different record. Slices overlap. Witness bits
  index poses; picture fields are base/coral/rounded edit RGB.

## Coordinator reproduction

Fresh private staging. From the source repository:

```sh
set -eu
p=docs/doperpowers/ledgers/2026-12-20-classroom
git archive "$PIN" "$p" "$p-clock" "$p-moments" "$p-pool" "$p-time" "$p-ink" cpp/render/frame/colour | tar -x -C "$ROOT"
git archive 01fd2283dc6a3cd4e1f4551232de73a8c041cbac perf/c11/library/classroom | tar -x -C "$ROOT"
```

From staging with private TMPDIR, same guarded serial CPU setup:

```sh
set -eu
p=docs/doperpowers/ledgers/2026-12-20-classroom
python3 -I "$p/fixture.py" perf/c11/library/classroom > "$TMPDIR/room.txt"
clang++-20 -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off \
  "$p-ink/study.cpp" -o "$TMPDIR/ink"
"$TMPDIR/ink" < "$TMPDIR/room.txt"
"$TMPDIR/ink" --packed < "$TMPDIR/room.txt"
```

Each invocation covers both frames and all eight cases. The shared
packing helper needs binary16 support absent in GCC 11.4.
