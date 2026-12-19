# Four of eight: keep depth and identity, test the actual shade location

**Do not replace eight raster poses with four.** Even at a certified
floor pixel, changing the location at which the *same* plane is shaded
can flip a half word at an omitted pose without changing a single
selected half. And once matrices are packed, sample-zero depth need
not stay constant. Test only the elimination of lighting evaluations,
keeping the original geometry, order, IDs and depth in both arms.

Source and scalar arithmetic at 60a36a37b; no captured device outputs.
[Floor certificate](floor_wings.md), pinhole, meshes only, 320×180.
Use the real-valued floor light in
`eff608814:docs/doperpowers/ledgers/2026-12-17-shot-ggx/WINGS.md`
with the float .18f base, .9f roughness and vertical FOV as in
`e1235b04a:docs/doperpowers/ledgers/2026-12-17-shot-ggx/HALVES.md`,
then round-to-nearest-even (RN) binary16. Test **sample identity**,
not agreement of final film bytes. All four sites below are inside
the [azimuth-independent limits](floor_wings.csv) for the full shutter.

## A discriminating pair

Take f106 (278,174). The pixel centre and four standard lanes at each
of the eight left times all lie on source triangle 468 (zero-based
grid order, not the diagnostic BVH order). In this range a half step
is 1/8192. In these units:

| Location | Blue, pose 6 | Blue, pose 7 |
|---|---:|---:|
| centre | 1407.62851 | 1407.58616 |
| (.375,.125) | 1407.72428 | 1407.68177 |
| (.875,.375) | 1407.73346 | 1407.69112 |
| (.125,.625) | 1407.52371 | 1407.48136 |
| (.625,.875) | 1407.53312 | 1407.49095 |

The fixed centre and fixed (.125,.625) alternatives both give the
**same entire RGB triple** (1461,1439,1408) at every selected pose
0,2,4,6. The latter ends at (1461,1439,1407), the former stays put.
Thus even all four already rounded anchor colours don't disambiguate
two evaluation conventions. The unrounded anchors need not agree.
If instead each lane is individually shaded, the last blue words are
[1408,1408,1407,1407]. Their mean rounds back to 1408, but unequal
samples require an edge payload. At f17 (0,176), pose 7, the centre
is 1397.46532 and the analogous lanes [1398,1397,1398,1397] round
to **1398**, not 1397. Here even the resolved half changes.

These are alternative evaluation controls, **not** a claim that an
opaque fragment was actually shaded at a lane. In
`shaders/tier1/tier1_geometry.slang:14–30,79–90` the eye ray uses an
ordinary interpolated world position and packed camera. Four coverage
positions do not specify that varying's evaluation position
(`shaders/common/palladion/msaa.slang:33–42`). The opaque target
rounds before resolve. Compare ordered sample words and edge presence,
not just a mean or allocation address
(`shaders/tier1/tier1_list.slang:63–93`,
`shaders/view3d/resolve_store.slang:4–41`).

## What an unknown location costs

Strong direct control: share the certified floor intersection and
row/column factors, precompute eight azimuths and lamp projections,
hoist all material constants and the time-invariant part of the
response, and evaluate the remaining scalar at each required ray.
No triangle searches in this comparison. Keep every native raster
depth and ID when matching the renderer. For an ideal centre test use
eight centres on both sides, not 32 independent lane shades as the
denominator.

The discriminator uses four **unrounded** centre anchors and their
spatial gradients. Predict j=1,3,5 by the adjacent even pair; for j=7
use −.5 times pose 4 plus 1.5 times pose 6. At a retained time use
its own anchor. For each channel X, carry the same weights w through
centre values and gradients to get P and G. For unknown displacement
of at most δ pixels on **each** axis, in half steps use radius

    8192 [ δ (|Gx|+|Gy|) + Σ|w| .68 δ²/f²
           + .139 (π/1920)² |(j−a)(j−b)|/2 ].

The last term is zero at anchors. First apply the tighter temporal remainder
from HALVES at the **same arbitrary point** at all times, then Taylor
expand the two predicted terms about the pixel centre. The directional
second derivative bound .68 applies in any unit sensor direction:
the unnormalized ray has orthogonal unit x,y partials, so the same
normalization argument holds for any directional combination.
Distance squared is at most 2δ²/f². Use f≥247.27. Admit only if
the entire interval lies strictly inside one half cell. This requires
no bound on the temporal motion of a backend's evaluation location.

To reproduce the slopes, use u,v,d,g from [the camera](floor_wings.md).
Let B=√(1+u²+v²), L_r,L_p,l be the lamp components in the radial,
transverse and vertical basis. Then z=g/B,
m=V·L=(d L_r−u L_p+g l)/B, w_light=√((1+m)/2). For coordinate i:

    z_i = g_i/B − z i/B²
    m_i = (d_i L_r − u_i L_p + g_i l)/B − m i/B²
    (w_light)_i = m_i / (4 w_light).

Use d_v=−s, g_v=c, d_u=g_u=0. Differentiate the WINGS scalar
τ=C+F(U−C), U=P D_GGX, q=1−b h², h=(z+l)/(2 w_light). Here b=1−(.9f)⁴ and C=.18f × l/π:

    τ_w = −4.8(1−w_light)⁴(U−C) − 4 F U b h²/(q w_light)
    τ_z = F U [2 b h/(q w_light) − (b z/A(z)+A(l)/l)/(A(z)+z A(l)/l)].

Combine by the chain rule, multiply by (3,2.91,2.76) and divide by f
for per-pixel gradients. The two τ slopes at the 16 anchors agreed
with centred differences at ±.0001 pixel within 1e−11 per pixel.
This checks the slope arithmetic, not native gradients.

| Frame and pixel | Whole-pixel test passes (δ=.5) | At least one corner differs from centre | At least one standard lane differs |
|---|---|---|---|
| 17 (0,176) | 3 | 0,1,2,5,6,7 | 0,6,7 |
| 106 (278,174) | none | 0,1,2,4,5,6,7 | 7 |
| 22 (64,174) | 0,1,2,3 | 5,6,7 | 6,7 |
| 115 (301,173) | none | 0–7 | 0–6 |

The latter columns directly evaluate the four corners or four lanes
per pose, not the derivative test. **24/32** have a corner witness.
Only 3/16 odd targets and 5/32 overall pass the guard. If centres are
hypothetical and the other convention needs fresh evaluations, that
is 16 centre solves + 27 direct pose fallbacks vs 32 direct, before
gradient work. Do not charge those fallbacks as one observation each
if the actual path needs multiple fragment solves. This four-site
discriminator is not a population estimate.

Conversely, at δ=.01 all 32 clear in ideal arithmetic. The tightest
residual margin after dividing by 8192 and by (1+Σ|w|) is about
1.02e−7 scene units (f115 blue, pose 0: 1405.506405 with .001676
half step left after the spatial pad); for the odd targets alone
about 1.06e−6. Thus a *sufficient*, not necessary, condition on these
sites is ±.01 px and <9e−8 absolute error each for the target and
each predictor (include the error of the slope times displacement,
coefficient packing and roundoff in this budget). This is not a
hardware promise. Using native unrounded anchors at unknown positions
as if they were centres does **not** meet the premise.

## Depth countercheck, independent of lighting

For the ideal plane, axial distance λ=3.2/g. Use the actual near
n=float(.1), far H=100, t=1/tan(float(40π/180)/2), f=90t.
Reversed depth is n(H/λ−1)/(H−n); the ID is the floor draw
(index 0, opaque attachment 1; entity 1 when requested). Depth is
constant per sample row over the ideal orbit. Do not use the centre
for sample zero. Two additional arithmetic controls expose the problem:

1. Take the view relative to the opening eye and floor model translated
   by the negative opening eye. Narrow each matrix to float, multiply
   projection × view × model in double and narrow the result to float
   as in `perf/tools/w3d/src/w3d.cpp:69–88,357–425` and
   `cpp/render/view3d/src/prepare.cpp:86–109,158–169,315–338`.
   With rows X,Y,Z,W and sample-zero NDC a=(x+.375)/160−1,
   b=1−(y+.125)/90 solve (X−aW)·p=(Y−bW)·p=0 on p=(xw,yw,0,1).
   Round Z·p/(W·p) to binary32. Cross-check by interpolating the
   projected triangle's three Z/W values with screen barycentrics:
   all 16 samples agreed within 7e−18 before rounding.
2. Keep the packed matrix. On each vertex of each source triangle
   instead round each multiply and each add to binary32 in x,y,bias
   order, no contraction. Then use real projected barycentrics and
   round the depth once. Neither control simulates hardware snap.

D32 words for sample zero in increasing pose order; the eight suffixes
replace the last byte of the direct word.

| Pixel | Ideal direct, all poses | Packed matrix | Plus rounded vertex math |
|---|---|---|---|
| f17 (0,176) | 3c901153 | 54 54 53 54 54 53 53 54 | 54 54 54 54 54 53 53 54 |
| f106 (278,174) | 3c8e10a4 | a4 a4 a4 a4 a4 a4 a4 a4 | a5 a5 a5 a5 a4 a4 a5 a4 |

**No depth replay credit.** The source uses 4× Depth32Float and
GreaterEqual, reads all opaque depths for transparent rejection and
writes sample zero to output. In both arms keep the depth and draw
path, sample-zero entity when requested, output and any spill.
Recomputing ray-plane hits is cheap but not evidence of stored depth
identity. See `cpp/render/view3d/src/view.cpp:127–155,481–486`,
`shaders/tier1/tier1_abuf.slang:20–40` and
`shaders/view3d/resolve_store.slang:35–40`.

## Minimum remaining evidence

For a frozen comparison, the missing observation is the **original
four opaque RGBA16F sample values per pose**, their draw IDs and
four depths at these sites on the actual backend and shader variant.
Compare against the four-anchor candidate with the same raster inputs,
sample by sample and pose by pose. A mismatched word suffices to refuse.
The four sites × eight poses × four samples × (8+4+4) bytes total
2,048 logical bytes per arm before any transfer or diagnostic overhead.
This is not an extra frame surface: the attachment values exist before
resolve. If depth and IDs are kept by construction, the colour witness
alone is 1,024 bytes. Check the empty-list premise too (actual head and
count); no native coverage claim follows just from the analytic mask.
These finite observations would discriminate these cases only; no new
production stream is implied. A reusable
certificate instead needs either bounded effective varying locations
and combined pre-half error with known conversion cells, or a bound
directly on the distance from the predictor to the native pre-half
result. The latter subsumes both. `SV_Position.z` and the standard
coverage positions are not that evidence; even RN is not a cross-host
contract (`shaders/tier1/half16.slang:1–17`). If native raster coverage
is not independently known, the ideal wing proof is not a substitute.
Leave the fresh path intact on any refusal. No scheduling or speed
claim: four anchors are useful only if available before the avoided
work without adding equivalent computation or pose storage. If each
separate odd pass recomputes its two even endpoints locally, that is
4 + 4×2 = 12 light evaluations vs 8 fresh before testing or fallback.
A joint evaluation can retain adjacent unrounded values locally, but
must still deliver the eight results to the existing consumers. Compare
also with HALVES' stronger 0/7 endpoint control when no ordinary
four-pose values are already live. Neither the attachment nor a
finished sample spill stores the unrounded residual.
