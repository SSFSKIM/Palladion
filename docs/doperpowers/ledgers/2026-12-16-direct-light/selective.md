# Select whole blocker families, not a traversal prefix

**For slats and wires, condition on bands in the emitter, with a stable
choice of coordinates. For arbitrary meshes keep the point query.** This
is a CPU follow-up to the [bounded-prefix test](README.md), not a native
render or a timing result. It needs authored families of disjoint rectangular
strips in planes parallel to a uniform square emitter, each family sharing
orientation, height and end caps. They are the same opaque quads as the
triangle reference; there is no detector for such families in a triangle
soup. No card opacity, coloured transmission or indirect contribution.

With sharp GGX and a moving receiver, the two-family method at **16 draws**
had lower scene-linear RGB RMS than **64 point draws** on all five tracks,
including when the point estimator uses the improved glossy distribution
and the same fast strip queries. The geometric cost is not paid in rays
alone. Near-parallel families remain the hardest case.

## Moving receiver controls

[Full measurements](joint.txt). Each cell is pooled RGB RMS / RMS of
adjacent **errors**, not raw frame changes. Same seed through each 72-site
track, 128 scrambles distinct from the initial studies. Paired comparisons,
not independent adjacent trials. At each position, subtract a fresh 121,393
ray Fibonacci estimate against the original triangle BVH. The 28,657-ray
check differed by .00031–.00087 RMS; neither it nor these columns are error
bounds. These are synthetic local direct-light samples, not perceived video
quality. No history, output transform or shutter integration.

| geometry | radial point 64 | coherent 16 | joint 16 |
|---|---:|---:|---:|
| cross | .02589 / .03389 | .01182 / .00218 | .01545 / .00527 |
| axis grid | .02287 / .02882 | .01091 / .00194 | .01564 / .00646 |
| irregular pitch and width | .02544 / .03567 | .01349 / .00159 | .01574 / .00522 |
| short ends | .02753 / .03698 | .01400 / .00194 | .01544 / .00571 |
| near-parallel (0.12 rad) | .02919 / .04333 | .02277 / .02603 | .01454 / .00253 |

- **Coordinate choice matters.** On irregular spacing, ranking by the current
  projected footprint swapped axes five times. RMS error change at those
  positions was .00561, peak .04204. A pitch-based rank that doesn't depend
  on the receiver cut these to .00160 and .00675. It can still switch when
  a family enters/leaves, fits the budget or stops spanning. No general
  continuity guarantee. Author order alone (`stable16`) also worked here
  but increased peak work on cross.
- **Finite is not infinite.** When a secondary family's end cuts through
  the light, leaving the family to residual rays preserved correctness but
  gave .03078 adjacent RMS. Clipping its bands by a common end-cap interval
  on every chord gave .00194, paying 27.3 extra band clips per estimate.
- **Keep joint as a quality alternative, not a global switch.** For skew,
  intersect both lists along the bisector of the sign-aligned normals.
  Along this direction neither projection nearly vanishes. Merge the two
  translated sorted lists, skipping overlap. Adjacent RMS fell by an order
  of magnitude, but mean search comparisons grew from 189 to 406, clipped
  bars from zero to 224 and secondary probability conversions from 32 to
  110. It also lost on the orthogonal grid. No tuned angle threshold.
- **Resource comparison.** On cross the coherent arm did 16 density calls,
  178 search comparisons and 28 per-chord bar conversions, versus 51.6
  density calls, 369 comparisons and 123 family point queries at split-point64.
  Per query, try a pitch estimate and **verify** its bracket, falling back
  to binary search. Both use the same geometry. Comparisons don't price
  square roots, PDF calculations, interval storage, allocation or divergence.
  On skew the joint arm actually exceeded the strong point control's
  comparison count. Do not call the ratios speedups.

## Construction and failure cases

[Select](select.h) projects a family at z onto the plane at H. For receiver
p, a band constraint is on the normal component of (1−z/H)p + (z/H)L.
Binary search finds all bars intersecting the square's projected support.
Select up to two whole intersecting sets with at most K bars in total,
without looking at the random sample. The first must span the square
tangentially. All unselected families and the remaining BVH still get an
exact point query, including the washer in the mixed case.

For a uniform square draw, the first normal coordinate has a trapezoidal
density (sum of two independent uniforms). Delete blocked intervals in
its CDF, resample on the remaining mass A. Given the resulting x the
orthogonal coordinate is uniform on the clipped chord. The second normal
is affine on this chord: delete its blocked intervals and resample the
remaining fraction B(x). Weight by A B(x). The two normalization factors
cancel those of the conditional proposal; this integrates over the
surviving region, not a normalized average of only its brightest samples.
For a fully spanned orthogonal grid the surviving mass is constant: the
origin test gave .802786127959, also by multiplying the two open fractions.

[Guide](guide.h) first tried separable glossy draws along the two normals.
Near-parallel skew stretched a narrow highlight: RGB RMS .17285 vs ordinary
point16 .08523. Instead represent a radially decaying lobe in an orthogonal
frame first. Set scale s=2αH, center at the mirror intersection, and draw
the first marginal with CDF (1 + d / sqrt(d²+s²))/2, the marginal of
a radial (1+r²/s²)⁻² kernel. Given offset d, keep the perpendicular center
fixed and set perpendicular width to π/4 × sqrt(s²+d²). This matches
the normalized conditional peak with the same easily inverted marginal
shape. **Then** transform the entire conditional, including the width,
into the oblique basis. Recompute the secondary blocked CDF for this x.
The proposal density includes the absolute determinant and the actual
truncated interval normalization. Weight the true BRDF, not its proxy.

At sharp α=.024 compare balance MIS to estimating diffuse and specular
separately with eight draws each. Splitting won on sparse cross (.01329 vs
.02513 on the static site grid) and lost badly on the opaque washer rim
(.001156 vs .000693). On broad roughness, uniform conditioning at cap 16
took cross from .07485 RMS (24-triangle prefix, 16 draws) to .00492 and
grid from .08946 to .00282. **Caps count bars here, triangles in the prefix;
not equal work.** Cap 8 on cross gave .05413. Mixed washer + bars reached
.01667, worse than point64 .00880. Bare washer declines to point sampling.
The experiment does not establish a fast path for general scenes.

## Replay

Private trial based on `42d963432`. Linux standalone, untimed, nice 18,
one process at a time. Root commands for final source `c7f611f9d`:

```sh
d=docs/doperpowers/ledgers/2026-12-16-direct-light
for job in build check bounded-check select-check guide-check track; do
    bash "$d/run.sh" "$job" || exit
done
```

The two earlier suites still pass (153,600 full and 276,480 prefix
classifications). The final selection check matched 844,800 unwarped
classifications and 829,436 nonzero warped samples against independent
triangle queries; 209,398 of the latter were blocked by residuals. The
guided check matched 786,425 more, checked the density derivative, and
integrated unit incident radiance divided by the **unconditioned** proposal
density with the retained mass. Max observed area difference vs dense
was under .0003 on six checks. Numerical checks, not a proof of fp32.

Use each earlier pin for its exact output format. After build:
[select](selection.txt) `19fd549a4` (binary-search point baseline),
[guide](guide.txt) `e375b992a` (checked pitch lookup, oblique),
[radial](radial.txt) `7cee7caa5`,
[track](track.txt) `255e70d59`, [track + finite clip](coherent.txt)
`e7c882a4a`. First table fields follow [samples](samples.txt).
`strips` gives mean and p99 groups, comparison count, selected bars,
chords sampled, residual family tests, then recoded and clipped bars
where present. `adjacent` gives RMS, p99 and max of adjacent error
differences; on-switch RMS and max use the score arm's switches for
all arms (zero if none). Earlier and later grids are different tests.

**Next falsifier:** look for actual broadcastable strip geometry under
a real finite light, and measure fp32 conditioning and the cost relative
to the fast point comparator. Do not install a family classifier or turn
this into a preset on the evidence of these diagnostic scenes.
