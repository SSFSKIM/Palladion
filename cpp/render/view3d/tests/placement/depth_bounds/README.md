# How much of an opaque visibility proof survives the transform?

**Common inputs are not enough for an earlier draw to keep a small
lead.** Which subexpressions are shared matters. This bounds only the
transform at one fictitious constantly covered sample, *not* hardware
rasterization, interpolation, clipping, shading or coverage. Keep direct
evaluation on uncertainty. Private CPU study; [source](main.cpp) at
5980de844, [evidence](results.txt).

## Restricted test

Take a four-product packed z row as in
[mulCols](../../../../../../shaders/tier1/tier1_geometry.slang#L7),
w = 1. Over t = 0…255 the first three products have inputs
(t/256, ±scale) with coefficients (1/8, 1+2⁻²³, 1+2⁻²³).
Last term .6875 for the first draw; the second adds a signed linear
gap in units of 2⁻²⁴. Reversed depth; equality selects draw two. U8
takes t = 0,32,…,224. The scale printed as 65537.2 is 65537.25.
The rebased second draw instead adds 512 to x and subtracts 64 from
the bias: the real z trajectory is identical, the operands are not.

Enumerate 24 orders × 8 multiply/add contraction masks plus three
balanced addition trees (not necessarily distinct results). These are
adversarial arithmetic controls, not assertions about what a compiler
emits. No fused contraction except explicit fma. Three hypotheses:

- **0 Independent**: allow independent order choices per draw.
  Compare the exact linear difference with the sum of the two outward
  8-epsilon absolute-product pads modeled on
  [regions](../../../../regions/src/regions.cpp#L10). Per-input absolute
  scale is convex; endpoint maxima suffice. On the frozen dyadic
  fixtures the endpoint dot and scales are exactly representable
  in double. No subnormal or overflow inputs.
- **1 Same**: additionally, if both use the same expression tree
  and operands except the bias, rounding is monotone in the bias for
  every path. A nonnegative gap suffices because later wins equality.
- **2 Last**: same, but require the common prefix to be accumulated
  identically and the translation added last. This restricts the
  controls to 48 paths. After proving both results lie in [0.5,1),
  an earlier lead **strictly greater than** one ulp survives final
  rounding; upstream error cancels. Not inferred from source order.
  Rebased inputs are excluded from both shared proofs.

Each rule checks a whole temporal block. Subdivide an uncertain varying
gap until one sample or at most 16 grid positions of duration remain.
Unresolved samples require original evaluation. The probe prices this
by sample count and independently evaluates **all** samples: extrema
for the Cartesian product, all paired paths otherwise. `ambiguous`
counts positions with both winners among permitted paths. Opening mask
1 denotes the first draw, 2 the second, 3 either. `laterRange` counts
wins across the sequence for a fixed expression. No incorrect certificates
at either grid density. This says nothing about native evaluation order.

## Where to stop

- Low scale: a 64-ulp lead clears the ~34-ulp independent pad; a
  two-ulp lead does not, though all 195 paths agreed in this case.
  At the high scale cancellation inflates that pad to 4.19 **million**
  ulps. Identical inputs tie reliably only under shared evaluation.
- High scale: an earlier lead of two ulps gives either opening owner
  under Same and the later draw can win all 256 positions or none.
  Last proves the earlier winner throughout. One ulp fails even there,
  as does assuming that mathematically identical rebased inputs share
  the computation. In each case both all-first and all-second occurred.
- High-scale crossing from −128 through +127 ulps: Independent, Same,
  Last require 256, 128, 16 direct evaluations after 31, 17, 9 block
  tests. U8 requires 8, 4, 0 after 15, 9, 3. The Last proof leaves
  one genuinely ambiguous point on the fine grid; its surrounding
  sixteen are charged. A zero replay count on U8 does not certify
  anything between its poses.
- Cold setup is four endpoint dots **plus** absolute-product sums,
  range checks and shared-input provenance. Each unresolved position
  costs two original dots and a compare. Against eight poses, a full
  binary search with independent errors costs more work with no
  savings here. Skip it when even the maximum separation cannot clear
  the pad; avoid certifying a tiny schedule without amortization.
  For the fine crossing Last saves 480 of 512 dots before setup, but
  only with a proven common last addition. These are work counts,
  not timings. The [exact-depth histogram](../depth_events/README.md)
  cannot be carried through general transforms on these results.

Reproduce on the admitted CPU lane with
`bash cpp/render/view3d/tests/placement/depth_bounds/run.sh build`
then the same command with `check` and `suite` separately.
