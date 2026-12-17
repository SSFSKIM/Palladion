# After a view change, what remains of lighting reuse?

[Probe](pair.h) at `e8f578249`; runner modes `build pair` then `pair`.
Separate from [frozen eight-light edits](MANY.md): the rig now stays
fixed and the camera and objects move. Take single poses at frame f,
f+1/16 and f+1 (f51 full 320 and f17 1920 crop at (768,336) of size
192×144). Reacquire **all** intersections, order, coverage, depth and
shading inputs on each pose. No frame history in the image. The old
normal census is for counting possible matches only. No assumption
that a screen location, draw, triangle or surviving lane implies the
same colour.

There is an important arithmetic change in the diagnostic reference.
Previously a centre view was the signed normalized ray. Here form
the centre world point from the ray and plane distance, round it
and camera position separately to float32, subtract and round again
to float32, then normalize in double and store as float32. This
models one way perspective shading can depend on depth despite
mathematically collinear hits, not the native vertex/interpolation
pipeline. A degenerate delta retains the signed ray. `unsafe` counts
pixels with nonpositive extrapolated depth or degenerate delta. The
last stress translates both positions by (1024,−1024,1024) metres
**only before these rounding operations**; no change to geometry,
coverage or lighting. Not a second rendered shot.

**Scope:** Tier 1 and W3d already use the opening camera as origin.
See [ORIGIN1](ORIGIN.md) for that policy, actual residual motion and
the rounded model/view path. The absolute translation stress below
does not describe the existing frame of reference.

## Separate the terms, not the fragment

- With these dielectric materials, the half-vector H and Schlick F
  depend on stored view V and lamp direction, not normal N or material.
  Within each pixel find exactly equal V triples by a linear scan,
  ignoring signed zero. Lazily compute H,F once per positive-cosine
  lamp encountered in a group. `eyeTerms` counts those evaluations
  versus `lit` without sharing. `idealTerms` would assume one V per
  pixel. Negative controls: force the first V on all hits, or use
  each hit's signed ray instead. Test the packed half4 of each
  fragment **and** final diagnostic colour after the same lane folds.
- The positive cosine N·L and the light-side Smith radical depend
  only on N, roughness and direction. Tabulate all six signed axial
  normals × three actual roughnesses × eight lamps. Demand exact
  axis equality, including both zeros; no snapping. Compute other
  entries fresh. Hoist the view-side Smith radical across lamps in
  the ordinary fresh budget as well. Even with both tables every
  lit pair still owes N·H, GGX D, the combined visibility denominator,
  diffuse/specular colour and ordered accumulation.
- `distinctNormals` counts distinct raw float words of (N, roughness),
  including signed zero, in the current capture; `previousDistinct`
  is the intersection with the immediately preceding capture.
  `previousHits` counts hit occurrences with such a key; the non-axis
  subset excludes those the static table already handles. The census
  uses sets, not a claim that a resident cache can afford every entry.

The exact split checks the **float RGB sums** before alpha against
fresh unshared evaluation on every hit and checks resolved colour.
It doesn't license a change of compiler, coordinate arithmetic or
render key. Changing a lamp direction invalidates its column; changing
energy does not. A new roughness must fall back or extend the table,
and the view-only F is not independent of material for general F0.

## Results and decision

[Raw output](pair.txt). All split-vs-fresh checks passed. The normal
set from one pose had **zero non-axial hits** at the next, even across
only 1/16 frame, on both tracks. At full 320 f51, 183,878 keys
produced just nine matches in the next set. Those serve 45,790
occurrences, all already covered by the axis table. In the 1920 crop
175,674 keys produced six matches, serving 1,123 occurrences. This
doesn't mean static geometry changed everywhere; the shaded points
and interpolated normals can change on a static triangle.

An all-normal table at f51 would need about 26.5 MB before indexing
(16-byte key and eight 16-byte double pairs per normal), plus hashing,
lookups and invalidation. The static axis table takes 2,304 bytes
in the same representation. But on f17 only 4,240 of 792,099 lit
pairs are axial; even if their light-side radicals were free that
would barely affect that crop. At f51 the count is 266,438 of
1,203,845. Do not retain a general normal dictionary for this motion.

| pose | hits | distinct V within pixels, summed | V comparisons | fresh H,F | exact shared | one V/pixel |
|---|---:|---:|---:|---:|---:|---:|
| 320 f51 | 230,807 | 93,321 | 481,257 | 1,203,845 | 564,624 | 222,440 |
| 1920 f17 crop | 176,803 | 81,035 | 277,587 | 792,099 | 440,938 | 173,282 |
| same, shifted | 176,803 | 116,513 | 473,043 | 792,099 | 513,201 | 173,282 |

Sharing by V is real *within* the current pose, not across frames.
The exact variant pays up to 20 groups in one pixel on these tests.
Keeping even just eight (H,F) double tuples for each of those groups
takes 5,120 bytes in that pixel, before views and masks. A different
schedule could process one lamp at a time with a group directory and
multiple passes over the hit list, but must preserve the order within
each hit. Visibility discovery remains substantial: 2,044,640 face
candidates at f51, 577,450 at f17, tested on four lanes. Reuse of an
H,F pair isn't reuse of a whole light or an intersection.

**Don't key this sharing by pixel alone.** In the untranslated f17
crop even the signed-ray version changes 14 packed fragments; using
the first V changes 11. Neither changes a final byte there. At f52
signed rays change 26 fragments and a final pixel. Under translation,
first V changes 2,599 fragments and 11 pixels, signed rays 4,792 and
19. Code peaks below .05 in the shifted test distinguish a precision
failure from a claim of large visible degradation. The translated
reference itself is not an ideal optical target. Adopting a common
camera ray might be attractive as a **different arithmetic contract**,
but is not a lossless implementation of this one.
