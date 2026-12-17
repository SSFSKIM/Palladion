# Does a localized shutter change reach the delivered file?

**Yes, even at one pixel for one frame.** Private synthetic comparison. The input pair comes from the advisor's
`355f466a8:cpp/render/frame/tests/frame_test.cpp` CPU ShutterSeam
witness (AgX, L=0 then 12, EV 0), following
`395378acd:docs/doperpowers/ledgers/2026-12-17-c12-overlay-boundary.md`.
A red half-code difference in the overlay changes whether radiances
are pooled before tone mapping. The measured **resolved** opaque
sRGB codes are (113,105,105) joined and (84,78,78) split. They are
not a green-only edit: all three final channels change. There is no
inference here about the frequency of this event in an actual shot.

## Setup

* Place the two measured colours at identical synthetic locations,
  over identical backgrounds. Also compare neutral 105→78 on all
  channels, and green alone with red and blue both fixed at 105.
  These last two controls are not measured output. Alpha is 255.
* 128×72, 30 Hz, eight positions per pattern. Translate through
  x=60…67 (both chroma phases and all four word positions), y=28
  then 29. One point, moving one- and two-column strips of length
  16 at a vertical boundary to gray 40, and a 2×2 patch. Keep a
  steady identical sequence and a one-pixel one-frame pulse at
  (63,31) with identical neighbours in time. The pulse does not
  move. A final cancellation stress repeats in each file pair.
* [Probe](../../../cpp/media/tests/delivery/probe.sh) `--seam`
  takes [the production rows](../../../cpp/media/src/convert.cpp#L15)
  from blob `8d77a753d` and [csBuffer](../../../shaders/media/convert.slang#L52)
  from `01a7b0343`, not a generic RGB→YUV filter. The [driver](../../../cpp/media/tests/delivery/seam.cpp)
  substitutes CPU arrays, vector types, scalar dot, UNORM loads
  and dispatch indices for shader bindings. No FMA contraction or
  fast math. It checks every converted byte against an independent
  double-precision matrix and chroma mean. No claim of bit identity
  for arbitrary native hardware at a rounding boundary.
* Follow [readback's layouts](../../../cpp/media/src/readback.cpp#L170)
  in one serial process using pinned libav instead of a child:
  FFV1 level 3, Matroska, BGRA (from RGBA) or planar YUV420P
  (from NV12). Tag BT.709 primaries, sRGB transfer, and for 4:2:0
  BT.709 matrix, TV range and centred chroma. Close each file,
  reopen, check tags, PTS and count, decode with checksum and error
  checks, undo only the channel or plane packing and compare every
  byte with the encoder input. Differences below are between the
  two **decoded** sequences in a pair, not errors attributed to
  FFV1. No codec sweep, rendering, player test or timing.

## Reading the differences

The NV12 path operates on encoded RGB, not linear light. For
L = .2126 R + .7152 G + .0722 B, Y′ is nearest(16 + 219 L / 255).
Cb and Cr use a single mean over four pixels **before** rounding.
Consequently chroma averaging cannot remove a luma change at any
phase. For the measured pair L = 106.7008 vs 79.2756: Y′ rounds to
108 vs 84. The 27 green codes alone do not imply this result.

To distinguish native Y′CbCr differences from a possible presentation,
invert the limited-range matrix with rounded/clamped output in two
ways: reuse the 2×2 chroma directly, or interpolate bilinearly at
((x−0.5)/2,(y−0.5)/2) on the chroma grid. Neither is a claim about
any particular player. A native chroma sample is shared, not four
separate erroneous luma samples. Nearest can affect the other three
pixels; bilinear can reach outside that block.

## Closed files

**The discontinuity survives at one pixel, even for one frame.**
Pin `0d8bf4e27`, [observations](2026-12-17-shutter-delivery.txt).
All 12 files × 56 positions (672 decoded frames) matched their
respective native input bytes. The nearest double reference value
to a rounding boundary was 0.013725490 code away. The steady pairs
and all non-pulse positions in the pulse sequence matched exactly.
No temporal spreading. The full RGBA path kept the exact 29/27/27
drops at changed sites and no difference elsewhere.

Isolated point on the uniform field; same result in all eight phases:

| resolved input | Y′ drop | abs ΔCb / ΔCr | reconstructed G drop, nearest / bilinear | unchanged pixels affected, nearest / bilinear | peak outside RGB, nearest / bilinear |
|---|---:|---:|---:|---:|---:|
| AgX measured | 24 | 0 / 1 | 27 / 27 | 3 / 3 | 1 / 1 |
| green only | 16 | 2 / 3 | 21 / 20 | 3 / 11 | 5 / 3 |
| neutral | 23 | 0 / 0 | 27 / 27 | 0 / 0 | 0 / 0 |

For AgX, Cr sits close to a rounding boundary: the uniform joined
red excess of 8 gives 128 + 112 × 8/255 ≈ 131.514, rounding to 132.
One split pixel lowers the mean excess to 7.5, rounding to 131.
The small chroma change is **not** what carries the main signal.

Alignment ranges for the measured pair. Every changed pixel still
lost exactly 24 Y′ codes; no other luma sample changed. All changed
chroma samples moved by exactly one Cr code, no Cb change.

| shape | changed chroma pairs | green drop on target, nearest / bilinear | affected neighbours, nearest / bilinear | largest neighbour channel change |
|---|---:|---:|---:|---:|
| 1×16 edge | 7–9 | 27–28 / 28 | 14–20 / 18–34 | 2 |
| 2×16 edge | 8–16 | 27–28 / 27–28 | 0–34 / 2–40 | 2 |
| 2×2 patch | 1–4 | 27 / 27 | 0–12 / 0–12 | 1 |

On the moving 1×16 strip, nearest reconstructed RGB immediately
left of it changed by (0,0,0) for even x and (+1,−1,0) for odd x
(joined minus split). The green-only control at the same location
alternated between (0,0,0) and (−9,+4,−10). Using just the reported
green number would overstate leakage and understate local contrast.

**Counterexample to inferring survival from green alone.** On neutral
105, change adjacent pixels to (196,78,105) and (14,132,105). Both
Y′ codes round back to the original. Starting at even x the opposite
changes cancel within one chroma block, so decoded NV12 is identical
although RGBA differs. At odd x they hit different blocks: two Cr
samples change by 13 and the reconstructed difference reaches outside
the pair (peak 24 nearest, 13 bilinear). This artificial control is
not the shutter witness. Neither suppression nor spill is evidence
that the shutter rule can safely be approximated.

In the log, n counts edited pixels; Y and UV report counts and peak
absolute native differences. Each inverse reports the signed green
difference aligned to the original change (minimum:maximum), peak
red/blue difference on target, then the count of other affected
pixels, their largest channel difference and largest green difference.
L0/L1 sample the unedited neighbour five rows down for the two inverses.
