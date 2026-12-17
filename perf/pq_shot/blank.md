# A blank after the filter is not a zero tap

**Tighter than a binary halo, yes. Cheaper in general, no.** At an
actual premultiplied RGBA8 store, prove an entire output rounds to
transparent. Keep the original arithmetic everywhere else. At f51
this certifies 318,640 extra blank layer sites with full-resolution
kernels, or 206,147 under the historical CPU adaptive plan. In
both experiments **all four stored bytes matched at every output**.
No corresponding permission to cut off float, half or downstream
shutter records follows.

## Results at 1080p

| Original layer inputs | Binary reach | Extra zeros proved | Further zeros missed | Nonzero stored |
|---|---:|---:|---:|---:|
| Full blur (9) | 1,181,659 | 127,888 | 41,577 | 1,012,194 |
| Full shadow (41) | 5,099,334 | 190,752 | 282,666 | 4,625,916 |
| Adaptive blur (9) | 1,248,331 | 63,562 | 164,452 | 1,020,317 |
| Adaptive shadow (41) | 5,141,066 | 142,585 | 368,816 | 4,629,665 |

These are sums of **layer** sites, not distinct final pixels. The
baseline uses actual nonzero input after the byte store and box
reduction, not a loose enclosing rectangle. This matters: the
full-grid stars have a crop of 1,229,300 sites but only 115,853 are
reachable and 50,877 stored nonzero. Extra proofs save 15,939 sites
there, but the bound itself uses 1,069,656 scalar taps vs 553,378
terms even for filtering that sparse support. **Reject it there.**

| Schedule | Binary filter terms | With proof | Scalar block bound terms | Bounds sampled |
|---|---:|---:|---:|---:|
| Full blur | 715,729,652 | 699,333,432 | 7,169,352 | 2,087,081 |
| Full shadow | 71,931,515 | 70,792,542 | 12,423,986 | 5,039,773 |
| Adaptive blur | 25,975,172 | 25,950,200 | 425,216 | 7,444,601 |
| Adaptive shadow | 28,972,565 | 28,740,175 | 5,063,838 | 9,596,490 |

A real difference in work **only in a narrow sense**: full blur
avoids 16.40M channel terms against 7.17M double bound terms plus
2.09M samples. It still needs the source scan and block mass,
thresholds, masks, demand marking and ordinary output. The other
three groups lose even before those extras. No speed claim. Five
blurs and seven shadows actually decimate. In adaptive atmosphere
15,137 additional high-grid blanks avoid only **184** filter terms:
360 low sites are needed by both excluded and retained outputs.
Refusing one output is not the same as removing the reconstruction
work for it.

Binary filtering work is counted by exact window populations after
backward demand; measured candidate dot loops verify those counts
on their selected support. Both omit zero inputs and either count
four components per blur tap or one per shadow tap. A full alpha
pass alone costs a quarter of the corresponding blur baseline and
the entire shadow baseline; it is not a free discovery pass. The
extra proof doesn't avoid filtering any channel of a potentially
nonzero output based on its colour. See [atmosphere](atmosphere.md).

## Which zeros count?

Use the earlier [support](support.md) R256 source raster on the
**original** W-illus f51 hierarchy, with its actual gradients and
nested clips. For each outer filtered layer test an explicit
premultiplied RGBA8 store before the filter, the **historical S1
CPU** filter at its own precision, then an RGBA8 store before any
read by the parent. Premultiplied channels store independently
with `lround(clamp(v,0,1) * 255.f)`. No colour reconstruction from
alpha; no per-tap quantization. The alpha-only shadow term is
premultiplied by its actual colour and applied under the unshifted
input. Canvas clipping, translated lookup and original content are
all significant.

Two separate baselines: full resolution and the CPU prototype's
adaptive plan. The latter chooses a power-of-two box downsample F,
residual Gaussian and bilinear reconstruction with the **same**
kernel generation and reconstruction phase in reference and
candidate. F=1 layers are shared between the two counts. Keep
low-grid origin aligned with canvas origin; enclose both footprints
using the content bounds padded by at least (r+3)F plus maximum
offset and one, and the full-resolution radius likewise, cropped to
the frame. Interior crop boundaries cannot remove dependencies:
allow one block for binning and two for interpolation and rounding
beyond the low-grid radius r. Check integral offsets and complete
downsampling blocks. This fixes the comparison, not a claim about
a historical allocator's crop origin.

The [probe](blank.cpp) calls the pinned CPU filter on every target
as an independent arithmetic oracle; that result is not an input to
the proof. Check each stored word, and also float values at every
site not skipped. This is **not** the spike's whole rasterizer,
a shader with half temporaries, a final root render, native Y5 or
a test that separate point samples, labels or IDs are blank.
A consumer of other fields needs its own proof. A successful
decision is only about the declared RGBA8 store.

## Reach, upper bound, demand

1. Quantize the real per-layer input. On the adaptive path compute
   the low samples by the same box accumulation in float. Check
   0 ≤ premultiplied RGB ≤ alpha. Use exact nonzero low support,
   not a bounding rectangle. The kernel weights are the **stored
   normalized float** coefficients, positive, symmetric and
   nonincreasing away from the origin (checked). Sliding horizontal
   and vertical counts identify the reachable sites. Bilinear
   support uses only positive weights. Both schedules already
   avoid a shadow lookup under fully opaque content and count
   unshifted nonzero content as nonblank.
2. Sum the low alpha values in aligned 4×4 blocks. For blocks d
   indices apart on an axis, the closest possible sites are
   max(0, 4|d|−3) apart. Use the coefficient at that distance or
   zero beyond r. Apply this **unnormalized** block kernel
   horizontally and vertically to the masses. Every true input
   contribution to a site in a destination block is bounded by
   the corresponding product of these two maxima. This sums upper
   bounds for **all** terms, even when every single one would
   round to zero.
3. Inflate the bound by 1.0001 in double and cast to float. With
   r ≤ 114 the dot products have at most 229 terms each. Counting
   one multiplication and at most 229 additions per contribution
   on each axis, (1+2⁻²⁴)⁴⁶⁰ < 1.000028. The scalar block sums in
   double (16 inputs, at most 59 terms per axis), multiplication
   and float conversion fit well inside the extra margin. This is
   for the checked kernel and byte-input ranges, no cancellation,
   normal nonzero products, nearest arithmetic and no contraction.
   The bound starts **after** any box reduction; there is no claim
   that the reduction itself was real-valued. Nonnegative float
   operations with the same coefficients preserve ordering. Apply
   the actual interpolation to these upper values and the shadow
   opacity for a shadow onto transparent. Invoke the actual byte
   decision. At a blank input, if the upper alpha rounds to zero,
   every premultiplied component must round to zero too. No tie
   is waived.
4. Work backwards from **every unresolved output**, keeping all
   its contributing low vertical sites and all their contributing
   horizontal sites. A low site shared with a certified blank
   output stays live. Run the same increasing-order float dots
   skipping only terms with exactly zero input and interpolate in
   the same order. Nonzero original paint stays on the direct
   shadow path. Never use a predicted zero to truncate a dot for
   a neighbour, discard an individual small weight, or threshold a
   partially accumulated colour.

## Order and accumulation falsifiers

* One opaque white pixel blurred at σ=26, radius 78: 24,649
  mathematically reachable pixels, **all** proved byte-zero. In
  this small case the dense block proof itself costs more than
  the nonzero taps. A 3×3 cluster of nine such pixels has **349**
  nonzero stored outputs. Thresholding each source contribution,
  or quantizing the kernel independently, would erase them all.
  The adaptive version has 279 nonzero outputs, 63 shared low
  neighbours. The dense 256² input rejects no work. A separate
  (−19,+23) shadow tests translated support and the original.
* All 318,640 extra full-grid zeros were **nonzero in float**, and
  307,776 have nonzero binary16 alpha. E.g. the brightest eliminated
  full blur alpha is 0.00160058 (0.408147 of one code). Repeating
  this one premultiplied value 256 times over transparent, **without**
  that store, yields float RGBA about (0.3364,0.2358,0.1418,0.3364).
  That is a constructed sequence, not 256 observed layers.
* In exact source-over on transparent, terms with αᵢ below a byte
  threshold can total 1−∏(1−αᵢ) in alpha, with the same upper bound
  on each premultiplied channel for valid colours. Against a fixed
  valid backdrop each omitted application can also change a channel
  by up to αᵢ; later source-over attenuates but need not erase it.
  Even one small term can cross a rounding boundary. Those real
  bounds do not buy a bitwise float shortcut. **At the specified
  store**, equality is simpler: a zero RGBA word decodes to exactly
  transparent black, so downstream deterministic consumers see
  identical inputs after any number of layers.

## Two cheaper limits (deduced, not additional runs)

**Whole-layer mass.** For full blur, if the input producer already
knows the sum M of the stored alpha bytes, the maximum 2D tap
times M bounds every output in byte units, with the same rounding
guard as above. For σ=26 the measured unit-alpha impulse peaks at
0.0603415 code. The central float coefficient product is therefore
below 0.060342 code for a unit-alpha sample, allowing for the printed
precision and float product. For M ≤ 8×255, even
8 × 0.060342 × 1.0001 < 0.483 < 0.5. **The whole stored plane is
zero**, independently of arrangement. At nine full samples this
universal guarantee already fails, as the cluster above shows.
One integer addition per input during byte packing, one comparison
per layer, no block convolution. This can beat both nonzero reach
and the general proof for tiny islands; it gives no analogous saving
on a large opaque plate. A shadow needs the independent direct paint
path even when the shadow term vanishes.

**Binary support alone.** The strongest universal square exclusion
at full resolution can be found without assuming float normalization
is exact. Put a square hole of radius t at the destination and fill
every other site within the true radius r with unit alpha. Each
horizontal result is either the actual all-ones dot or the same dot
with the central 2t+1 inputs zero. Feed those two values to the
vertical dot in original order. By monotonicity this maximizes the
result for any image with that empty square, and a large enough
opaque sheet with that hole realizes it. Test the final byte, with
shadow tint if appropriate, not the outermost coefficient. The
smallest t yielding zero is the sharp radius for that particular
emptiness predicate. This costs O(r) per trial, with monotone
search possible once per kernel; no per-image mass scan. It is
only an output gate: leave surviving kernels at radius r. For
bilinear reconstruction, test a simultaneous hole around all
contributing low sites and the actual phase, not one tap alone.
No radius table or work saving from this second predicate was
measured; guest starts were paused before that optional test.

## Costs and verification

Counters in [blank.txt](blank.txt). `windowSites` includes four
linear passes over low sites (two for reach, one backward in each
of control and trial); `reverse` covers the union of reconstruction
taps walked to set demand. `checkedTerms` includes candidate scalar
support tests in the inner loops before empty taps are skipped.
`positions` counts output sites not skipped; the diagnostic still
iterates every site to check it. `peakScratch` is a capacity estimate
in bytes for packed-by-byte detection arrays and int counts, including
the comparison masks and two double tile arrays; not total RSS.
It reaches 29,505,100 B on stars. No native timing, engine build
or package change.

[probe.sh](probe.sh), target blank, private `34993491d`, same trusted
archive as [support](support.md) plus
`spikes/s1/proto/src/{resolve_cpu.cpp,filter_plan.h,strips.h}` at
`5197ba019`. Extract the numerical Target, plan, kernel and exact
CPU filter functions and the half conversion, single-thread. Same
historical add_curve compiler warning. Do not interpret a sparse
RGBA mask as a license to leave any other required buffer stale.
