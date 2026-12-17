# What does a single backdrop triple preserve under a world card?

**CARD1** — [standalone probe](card.cpp), `a724c6ec3`, modes
`build card`, `card`. [Measurements](card.txt). One translucent
PlanarInWorld card, one opaque hit per ray. No screen overlay, hence
one shutter class everywhere. No visibility reconstruction, extra
samples or new compositing policy. The purpose is to distinguish
three questions: what is preserved by definition, what another
declared target would require, and what is lost by assuming the
blocked light was representative or black.

## Match the layer arithmetic before interpreting it

Follow [cardColour](../../../../shaders/tier1/tier1_card.slang#L351),
[under and endStack](../../../../shaders/tier1/tier1_list.slang#L28),
[the four-lane read](../../../../shaders/frame/composite_3d.slang#L18)
and [closeRun](../../../../shaders/frame/composite_common.slang#L125).
Let E denote the equal-weight average over the fixed 4×8 rays.
The visibility and paint coverage give card alpha a at a ray, zero
if the card is behind the opaque hit. Write w = 1−a, L for the
pre-exposed opaque light, D for unpremultiplied display-linear ink,
T for AgX to display-linear, and C for the pre-exposed light of lit
paper with this same paint. Compose **before** sRGB encoding; compare
the resulting sRGB codes after applying the transfer once at output.

- **Display card as specified.** The triple is O = E[aD], W = E[w],
  S = E[wL]. Output P = O + W T(S/W). This is exact for a print
  over the *conditional mean light* of the visible scene. Dividing by
  W is not estimating the unoccluded scene. No hidden light is needed.
- **Display comparison target.** A reference image made by exposing
  individual views of the lit subject, laying the authored ink over
  each in display-linear space, then averaging those images:
  R = E[aD + w T(L)]. Not the specified shutter rule. Pooling error
  against this target is W times the gap between T of the weighted
  mean and the weighted mean of T. Even without a card the target
  can disagree strongly with the specified image. Subtract that
  no-card error in code space to isolate error in the **card edit**.
- **Scene card target.** A simple radiance mixture, no interreflection
  or shadow, of opaque subject and diffuse lit paper (roughness 1,
  metalness 0, no emission, as in
  [tier1.cpp](../../../../cpp/render/tier1/src/tier1.cpp#L1287)).
  Q = T(E[aC + wL]). The ordinary scene stack has O = 0, W = 1
  and S = E[aC + wL], so the triple suffices exactly. Check against
  independently accumulated paper and subject terms. For comparison
  with P, also replace D by T(C), eliminating the paint colour
  difference on isolated paper. This does **not** make averaging
  after T equivalent to averaging light.

### What weaker assumptions lose

Using O + W T(E[L]) in place of P ignores the correlation of w and
L. O + W E[T(L)] makes the analogous mistake against R. Both have
access to the complete unoccluded light distribution but ignore which
rays it belonged to. Using O + W T(S) in place of P fills the removed
part of the conditional mean with zeros while **still** applying
the display transmittance W. In contrast T(S) alone is the correct
radiometric answer for a black absorber with no emitted or reflected
light; compare it to Q to measure the cost of neglecting the paper
itself. None of these comparisons use reconstructed or additional rays.

## A pair with identical triples at every pose

The same four opaque strips cover the four lanes for all eight
steps. The first two are in front of the card, the last two behind.
Paint alpha .75 and full footprint, giving w = (1,1,¼,¼).
D = (1/32,1/16,1/8). Use achromatic opaque light values
(0,8,4,4) in one scene and (4,4,0,8) in the other. No new occlusion
or change in the multiset of incident values. The visible and the
removed **linear** light totals also match. Both give O = ⅜ D,
W = ⅝ and S = (2.5,2.5,2.5) at every step, even with the layer
half rounding. But the first sample target minus the second is

    (3/16) [T(0) + T(8) − 2 T(4)].

A whole distribution of L plus the complete masks and the step
triples does not recover the pairing. The raw per-lane records,
where retained, differ: this is a limit of the collapsed statistic,
not a claim that the renderer never held more information.

## Moving edge across two highlights

Keep the four strips and their fixed depth order. Orthographic,
four horizontal strips at the standard four distinct sample heights.
One vertical glyph edge translates ¼ pixel between shutter samples.
At k = 0…7 the exact horizontal fraction is clamp(q−k/4,0,1),
multiplied by .75 only on the two rear strips. This uses the
pixel-footprint alpha of a card, not a binary point-in-glyph test.
Compare offsets q = 0, ¼, …, 3 relative to the **same** moving
light field. q = 0 gives the reference edit with no card. These
are alternative alignments, not consecutive frames.

Use the [GGX and film control](../2026-12-17-shot-ggx/film.h)
with W3d sun, view aligned to the sun, normal-incidence paper, pre-exposure
1/16 for lit surfaces. Opaque strip bases .02 grey and roughness
.08. Tilt from the half-vector is .12 rad on the two nearer strips,
and .010(k−1.25) and .010(k−4.5) rad on the rear ones. They peak
at different times. The visibility input is identical for each
comparison at an offset. There is no claim of convergence to a
continuous glint: the discrete lighting is the data being reduced.

## Observations

**One triple is sufficient for the specified conditional exposure
and for a radiometric paper mixture, but not for R.** For the matched
pair the specified display result is (194.46,196.33,199.99) on both,
the lit mixture (227.78,227.79,227.80) on both. R instead gives
(159.42,161.83,166.51) and (186.50,188.47,192.33). Any estimator given
only those common inputs misses at least **13.53 codes** on one scene
in some channel. For this static witness retaining time alone cannot
resolve a spatial ambiguity.

On the moving edge, RMS over RGB and peak absolute channel difference
in continuous 0–255 codes over the twelve nonzero offsets. q = 2.75
and 3 are identical full holds at the discrete times; both are in
the reported alignment grid. Edit peak subtracts the signed difference
at q = 0 **before** taking the maximum. It is not the difference of
two maxima. The lane and step controls apply the same P formula on
each subdivision and average the resulting display-linear values.

| compared with sample target R | views per pixel | RMS | peak | edit peak |
|---|---:|---:|---:|---:|
| P, entire exposure | 1 | 69.56 | 82.77 | 28.15 |
| one pool per spatial lane | 4 | 34.87 | 47.22 | 28.38 |
| one pool per shutter pose | 8 | 49.36 | 55.71 | 14.96 |
| uncorrelated display mean | 32 | 19.83 | 30.28 | 30.28 |
| R itself | 32 | 0 | 0 | 0 |

The **82.77** is not an 82-code card artefact. Even with no card,
pooled red is 194.02 versus 111.36 for R. A bright, narrow glint
can drive the exposure strongly without occupying many samples.
At full hold the blue values shift from 190.96 to 135.49 for P and
110.09 to 82.77 for R; the two predictions of the **change** differ
by 28.15. With uniform L = C, P and R agree to <3e−17 display-linear
at every offset, and the calibrated display and physical targets agree.

**Blocked light is a separate issue.** Against P, ignoring the
association of card and radiance peaks at 32.79 codes (q = 2.25);
zero-filling the conditional mean peaks at 17.10. Both use one
transform. Neither error is required by storing a single triple:
S already retains exactly the weighted light. Conversely, even the
32-transform uncorrelated display mean loses against R because it
discards which rays transmitted that light.

Against the lit paper target Q, omitting reflected paper light only
costs .739 code at worst here: C = (.00274,.00461,.00824) at this
exposure. This happens to be a dark paper control. Using P with the
same numeric paint instead costs 6.12; after calibrating D = T(C)
the peak is **8.83**. Matching the paper in isolation removes one
difference but need not reduce the net error. The scene card itself
agrees with Q by construction and the independent accumulation check
(<1e−10 display-linear). The choice of target matters more than
refining the same reduction.

### Limits and work

Both specified modes need one final transform, not a tone curve per
hit. A single float O,W,S accumulator is seven scalars (28 bytes,
32 if aligned); four simultaneous lane accumulators would be 112
bytes before padding. A direct R evaluation could stream one RGB sum
but needs access to individual lane light and weights **before**
collapse. All 32 w are positive here. No discovery cost for visibility
is claimed: it is supplied to every arm. Work counts are conceptual
evaluations before reuse, not timings or a storage proposal.

The main diagnostic is double. A separate precision check rounds the
opaque and premultiplied card inputs and the layer result to binary16
with the repository conversion, retaining double arithmetic otherwise.
Peak shifts from P and Q were below .0083 and .0118 code respectively.
Not native precision, glyph rasterization, sample convergence or shot
incidence. Keep the world-card question separate from screen overlay
run equality and the all-covered fallback: neither occurs here.
