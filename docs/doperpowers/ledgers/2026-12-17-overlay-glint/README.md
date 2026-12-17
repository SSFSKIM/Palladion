# Can a tiny red change affect green under smooth motion alone?

Private CPU diagnostic [seam.cpp](seam.cpp) at `7b41a4fc2`, modes
`build seam`, `seam`. [Output](seam.txt). Isolate the lighting
condition in the advisor's class-split witness
(`53fa0e555:cpp/render/frame/tests/frame_test.cpp`). No new compositor
or view transform, no rasterization of the overlay.

## Matched input

One opaque plane fills an orthographic view. Four identical lanes;
no layer, alpha, silhouette, shadow, lamp power or exposure change.
The plane rotates about an axis in its plane, one turn per 2/3 s:
the W3d torus rotation **rate**, not its geometry or axis. During
the 1/120 s exposure at 60 fps this is 4.5°. Set V = L to the W3d
directional light direction. With normalized shutter time t in [0,1],
the normal differs from that direction by (t−p)π/40 radians along a
fixed great circle. All sampled cosines exceed .996. Evaluate the
[double GGX, sky and AgX control](../2026-12-17-shot-ggx/film.h)
with W3d lamp energy, zero emission, dielectric, grey base. Compare
.35 (the smoothest roughness on the stock W3d meshes) to a sharp
.06 diagnostic. Sample crossing p = 0, 1/64, …, 1; a timing sensitivity
test, **not** a prevalence estimate on authored shots.

Set the overlay record's alpha and four point alphas to 9/16, green
and blue zero. In the joined case red holds at binary16 0x2800.
In the split case set its premultiplied encoded red to

    2⁻⁵ + 2⁻¹⁶ + (1/2 − t) 2⁻¹⁶

before rounding to nearest binary16. This continuous ramp crosses
the tie once, changing 0x2801 to 0x2800 at the midpoint. The two
stored values differ by 0.00778198 on the 0–255 scale. These are
constructed overlay inputs, not a claim about which animated
properties produce precisely those records. The advisor's witness
separately demonstrates a route to this pair in the opposite order.

For scene RGB half-exposure means A and B, define

    g(S) = decode_sRGB((7/16) encode_sRGB(AgX(S).green)).

With identical opaque backdrop samples at all four lanes, the run rule in
[composite_common.slang](../../../../shaders/frame/composite_common.slang)
specializes to g((A+B)/2) if joined versus (g(A)+g(B))/2 if split,
then encode to sRGB and scale by 255. The overlay red never enters g.
This green difference measures the nonlinear pooling discontinuity,
not a judgement that one of these outputs is the intended appearance.

## Separate shutter integration from run membership

U8 uses the eight left endpoints t = j/8. After shading in double,
round scene light via float to binary16 with the repository's
`half_bits` and accumulate in double. Also repeat U8 without that
rounding. The continuous reference uses composite Simpson integration
on each half, independently at 1,024 and 8,192 intervals, without
quantizing incident scene light. The red threshold is **common to
all three comparisons**. Neither the step nor the continuous model
is claimed bit-identical to a native shader.

Two phase controls distinguish the sampling error from the effect
of the run split. Since V = L, the incident angle enters this GGX
response only through its cosine. Therefore:

* At p = 1/2 the light curve is symmetric about the shutter midpoint and A = B. A split
  cannot change green. But the left endpoints omit t = 1 and keep
  t = 0. Their first-half mean minus second-half mean simplifies to
  (radiance(0) − radiance(1/2))/4, which can be large.
* At p = 7/16 the discrete sample times instead pair j with 7−j.
  U8 has equal half means, while the continuous halves need not match.

These zeroes are checked independently. The probe also checks a
steady backdrop, and the advisor's ideal step from black to RGB 12.

## Results

**Smooth rotation alone suffices.** For p = 1/8, roughness .06,
base .02, continuous integration gives green **109.625 joined vs
82.418 split**. After rounding this is 110 vs 82. U8 gives 110 vs
84. Moving the peak halfway between two shutter samples (p = 3/16)
still gives a 26-code rounded separation with continuous integration,
24 with U8. The light is strong enough to saturate the joined
response. Brightening the base to .18 lowers the continuous difference
at p = 1/8 to 20.75, still larger than the nominal “about 17 at worst”
in [I4](../../specs/2026-12-05-palladion-design.md#L121). The
separate black / RGB 12 step control gives 28.24 in this AgX model.

Maximum absolute green difference over the 65 phases, count of
phases with ≥8 difference **after** rounding, then maximum change
in signed difference from left sampling alone (unpacked) or from
packing U8 scene light alone. Except for the counts, values are
continuous 0–255 codes.

| roughness / base | continuous max | ≥8 | U8 max | ≥8 | left | packing |
|---|---:|---:|---:|---:|---:|---:|
| .35 / .02 | .224 | 0 | .270 | 0 | .046 | .00040 |
| .06 / .02 | 28.550 | 52 | 28.484 | 54 | 10.640 | .00184 |
| .06 / .18 | 21.411 | 52 | 21.379 | 54 | 9.868 | .00163 |

On .06 / .02 at p = 1/2, U8 introduces a **five-code rounded difference
where the continuous difference is zero**. At p = 7/16 U8 misses a
two-code rounded difference. Peak change in either continuous output
on reference refinement was below 3.4e−9 codes. This checks numerical
stability, not a guaranteed error bound. The dense diagnostic costs
2 × (8192 + 1) lighting evaluations per phase, plus the coarse check.
Either U8 result uses eight lighting evaluations; joined invokes one
view transform, split two. No timing or inference about native cost.

**Keep both the phase symmetry control and an off-centre sharp glint**
when assessing class continuity. Better time integration can fix the
spurious centred split but cannot remove the large off-centre one.
The .35 control also shows why this need not occur on ordinary broad
highlights. This is a counterexample to treating a typical shift as
a bound, not a change to I4 or an estimate of production incidence.
