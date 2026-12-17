# Can a single filter channel recover the original premultiplied bytes?

**Only with exception work. For this atmosphere, keep the horizontal
colour lanes if testing an implementation.** On eight stored poses the
scalar path with a column bound and exact replay matches every output
byte. But even 3.10% of mixed colour-channel sites needing replay pull
95.35% of the two remaining horizontal passes. A deliberately dense
partial-coverage case eliminates the tap savings altogether.

## Results

* The original atmosphere has only 17,387 nonconstant source sites
  across 4,285,440 pose-sites. The worst column's bound on ideal
  filtering error was 0.032725 code. Of 5,619,824 red or green
  channel-sites with mixed support, 173,969 required replay (at
  most 22,012 per pose). Of these, 5,033 changed the predicted
  byte. This count concerns **channels** and a double ratio.
  [ratio8](atmosphere.md) counted **pixels** with float ratios.
* In-bounds scalar taps after constant skipping: 217,904,278
  horizontal + 423,064,708 vertical per lane. Fresh three-lane
  control 1,922,906,958. One scalar plus 415,525,126 horizontal
  and 26,645,281 vertical repair taps costs **1,083,139,393**,
  plus a full source scan, 1,770,336 column-bound terms, interval
  comparisons and 26,645,281 horizontal cache probes. Counts are
  not elapsed time. As in the arithmetic test, verify final colour
  bytes on every pixel against independently computed dense RGBA,
  and compare the dense filter with the pinned float functions at f51.
* A simpler schedule **by accounting, not a measured second
  implementation**: all three horizontal lanes, one vertical lane,
  same interval decisions, then uncertain colour vertical terms
  only. This would cost 1,103,422,823 taps (20,283,430 extra), no
  need for random horizontal reconstruction or a source reread,
  at the cost of more simultaneous intermediate colour storage.
  Any native trial needs to price memory traffic, vector width,
  classification and final stores, not just taps.
* Losing control: the same ink, with synthetic covered count
  1 + ((73i + 19y) mod 255) out of 256 at row-major index i.
  Every input is partial. The bound peaks at 3.71 codes;
  **all** 1,071,360 queried colour sites replay although only
  44,145 need correction. Both arms pay 477,547,056 filter
  terms, then the candidate pays its extra overhead. This is a
  filter-input stress, not another captured path. If every
  interval is ambiguous, the correct decision is the ordinary
  pass, not masked dispatch.
* The identical byte outputs imply identical subsequent pure
  unpacking and record tests on this isolated path. They do **not**
  recover intermediate binary32 RGB or license moving a store.
  No production or default-key change.

## Test

Same [atmosphere](atmosphere.md), poses, crop and **both8**
arithmetic (CPU, not half temporaries). After independent premultiplied
byte storage a single tint cannot reconstruct all source samples with
a given stored alpha. Instead ask which *output bytes* are independent
of that error. For each of red and green let λ be the ratio of the
stored float channel to stored float alpha for the fully covered
pixel. Let A,C be the stored float input fields. Use the **absolute**
residual, not one that assumes cancellations:

    mass[x] = Σ_y |C[x,y] − λ A[x,y]|
    E[x]    = max(k) × Σ_t k[t] mass[x+t]

For the separable nonnegative kernel k, E bounds the residual of the
ideal filtered fields at **every** y in this column: replace each
vertical weight by the maximum and include even source rows beyond
the kernel's reach. No summing over poses. Scan inputs once, skipping
transparent and full-colour sites with zero residual, then one short
one-dimensional convolution of the column totals per channel. This
is conservative for a compact edge; it should be poor for texture
dense with partial cells.

Use v=λ × computed alpha and test whether the two endpoints of

    v ± (0.000041 v + 1.000041 E[x] + 1e−10)

round to the same final byte (float conversion, clamping, float
times 255, nearest with ties up). If so take that byte. Otherwise
materialize just the original needed red or green vertical value,
reusing horizontal results between requests for the same channel.
Every replay uses the original **float** accumulation order. Compare
to the ordinary whole four-channel output; do not use its values in
the decision.

The 0.000041 term bounds the relative separation of two nonnegative
float filters on proportionate inputs as in the [half test](atmosphere.md).
More explicitly, for ideal outputs a,c, |c−λa|≤E. Each computed
result lies between (1±u)³²⁰ times its ideal value, u=2⁻²⁴.
Bound the difference between computed c and λ times computed a by
applying the upper factor to E and the ratio of the two factors
minus one to v. Use stored float weights, not ideal analytic weights.
The absolute term accommodates calculating λ, the mass and the
envelope in double on **this** shape: at most 720 summed terms per
column in [0,1] and 157 nonnegative horizontal terms with normalized
weights and max(k)<0.016. Even a 10⁻¹⁵ absolute perturbation per
input contributes under 2×10⁻¹⁴ to E, and summing with a relative
error of 10⁻¹² would add less than 2×10⁻¹¹. No extension to
different precision, signed kernels, larger images or unbounded
gain is claimed.

## Control and price

Blue equals alpha. Thus compare against **three**, not four, distinct
channels. Give both arms the same two sliding classification passes.
Mark each horizontal support as transparent, entirely full colour
or mixed. Repeat vertically on those tags. Values beyond the crop
are transparent. The transparent and full supports use zero or
a precomputed full-colour dot (including the rounded horizontal
value), never a fresh tap loop. Pay for all in-bounds taps on
mixed supports. Count that common schedule once for alpha, and
twice more for the two colour lanes of a fresh control. This is
a work model using the actually executed alpha loop; the independent
numerical oracle is dense. It does not assume an implementation
would use a separate instruction per component or tap.

Both arms need the tags or equivalent run boundaries. The probe uses
two byte planes. Repair needs one random-access float horizontal
cache (2,142,720 B), initialized once per colour; it reuses the
alpha horizontal space. Also two 744×2 double arrays for column mass
and bounds (23,808 B total), access to the original colour or a way
of regenerating it, checks, output, and the common alpha plane.
The oracle's source and comparison images are additional diagnostic
storage. A direct vertical streaming control could use less history;
there is no memory win assumed.

## Reproduction

[residual.cpp](residual.cpp), `c25442372`, same archive and numerical
helpers as [atmosphere](atmosphere.md) with target `residual`. Untimed
guest CPU. Same historical add_curve warning; unused shared gpu8 and
recolor helpers in this TU. Successful counters below.

```text
atmosphere sites 5619824 residual 17387 fallback 173969 maxPerPose 22012 changed 5033 envelopeTaps 1770336 peakCode 0.0327249 hBase 217904278 vBase 423064708 hRepair 415525126 vRepair 26645281 hQueries 26645281
partial sites 1071360 residual 535680 fallback 1071360 maxPerPose 1071360 changed 44145 envelopeTaps 221292 peakCode 3.71115 hBase 79665120 vBase 79517232 hRepair 159330240 vRepair 159034464 hQueries 159034464
```
