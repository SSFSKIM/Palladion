# Streaming the spatial derivative of the sample field

**Take the sparse word sweep, not the per-pixel segment list, as the next
independent baseline for a strict all-mask shot compiler. Do not replace
Hybrid64 based on these counts.** It verifies the masks and packed output
of a distinct numerical experiment and eliminates per-sample sorts. But a
bucketed direct control already eliminates those sorts. The opportunity is
reducing intersection work without increasing the number of updates. The
remaining costs include bit-plane reduction, scattered events, the active
stack and the complete output. At contact-sheet sizes even the storage
case for a retained programme can fail.

Private [winding.cpp](winding.cpp) at `2676f4c77`, Linux GCC 11.4, serial
and untimed. As in the [first study](README.md) with argument `winding`.
No engine build, GPU, video delivery or timing. Same PDL conversion,
pattern, fixed-point paint domain and nonlinear palette revision. Here the
directed edge predicate is **strict**, as in [lattice.md](lattice.md), not
the inclusive equality of the first shot probe. This still uses only masks,
the model's flattener and unlimited ordered composition. It does not inherit
a production render key. The early illustrative controls do not mix with
this arithmetic.

## Construct the shot without sample sorting

For a particular draw and row, each nonhorizontal edge contributes a
signed step function in x **for each sample lane in its half-open y
range**. Rather than emitting one crossing per sample or building a list of
segments at every touched pixel, walk the candidate columns of the edge.
Form the word of lanes strictly past the edge by [the compiled pattern
table](lattice.md). The XOR with its preceding word is exactly the set
that **starts** at this column: x increases, so no bit turns back off.
Include the final transition to the edge's full y range. Charge offscreen
steps at the left or the terminal column w. For very shallow or very short
edges, when twice the number of candidate columns is at least the number
of active lanes, use direct enumeration instead. Charge that failed
projection too.

Direct control: compute every active lane's first column using the
integer floor plus one, clamp and bucket by column within the edge, joining
even nonadjacent lanes. This emits precisely the same (column, signed
sample mask) updates in aggregate. A separate scalar diagnostic keeps
64 signed deltas at each touched x, sorts their unique x coordinates
and integrates from zero. Neither candidate nor direct word control sorts.
Check every emitted draw-row transition and the return to zero, including
bit-exact mask identity, not only the population or visible result.

Accumulate the signed derivative in arbitrary edge order. Each touched
column first stores a single update. On the second update allocate n bit
planes for all 64 signed lanes and add both by carry masks. Use
n = bit_width(row segment count), or one bit for parity. Because the
magnitude of a winding never exceeds the count, reduction modulo 2^n
cannot turn a nonzero winding into zero. Then walk only the dirty bits
of a column-presence bitmap. Integrate singleton columns by ordinary
carry and multiple columns by a bit-sliced full adder into the running
winding, emitting a draw event only on a change of the covered mask.
The experiment rejects n > 16, never truncates it.

Rows across draws are also bucketed by x, not sorted. Maintain the
active paint list in a map, ordered by draw index. Classify only the
interval between changes. Compare the two palette evaluations of every
encountered expression against fresh individual-sample sums **before**
packing (same mask stream, independently checked above). Store shared
expressions and row placements as in the first study. Request the
positions in reverse compilation order; compare every packed byte of both
palettes to independent direct outputs. Those dense references and the
scalar diagnostics are not needed for replay.

## Verified work

All masks, sums and 100,454,400 packed bytes matched across eight queried
positions and two palettes. Math: source positions 119, 0, 60, 30; flat
parallax: 51, 17 at each extent. The edit visibly changed 97,885 math
pixels and every queried illustration pixel. New geometry or changes to
the activity/opacity certificate require fresh construction, not just
substituting different colours.

| Work including fallback | Math 1080 ×4 | Parallax 320×180 ×2 | Parallax 1080 ×2 |
|---|---:|---:|---:|
| Direct crossings | 1,784,950 | 12,381,756 | 74,540,680 |
| Edge-row projections | 49,601 | 757,783 | 2,433,757 |
| Table requests | 61,076 | 662,806 | 2,883,665 |
| Residual determinants | 132,599 | 930,264 | 5,878,851 |
| Direct fallback samples | 6,667 | 248,309 | 381,341 |
| Mask updates, either arm | 103,837 | 1,323,272 | 4,948,853 |
| Terminal programme bytes | 243,768 | 879,755 | 5,324,894 |
| Packed bytes, one palette | 33,177,600 | 460,800 | 16,588,800 |

**Construction is not free.** In the last column 2,433,757 projections
involve up to two floor divisions, in addition to the lookup's per-edge
setup. Both arms have 11,718,328 signed carry steps, 3,078,669 full-adder
steps, 7,478,738 OR reductions, 1,111,477 bitmap probes, 2,701,414 emitted
events, 12,242,131 interval × active draw visits (before prefix culling)
and 4,410,865 stack interning attempts. One full-adder step has several
bitwise operations. Don't add or equate those to integer divisions or infer
a speed ratio. The actual shot address index saves a repeat of this work on
the palette edit, but still needs dictionary evaluation and every store.
The 320-wide pair is a losing case: 879,755 > 460,800 even before 28,847
four-byte palette result words. Compared with holding both packed palettes
(921,600 bytes), the program plus just one result-word table is also larger.

**Memory.** In the last column one derivative row needs 1,921 × 16 B
entries, 31 × 8 B bitmap, and at peak 100 × 16 × 8 B for the second-level
accumulators as sized in this implementation. The direct fallback also
needs 1,921 lane words and at most 64 touched-column integers. The compiled
mask table uses 32 KiB. These are **not** total construction space. The
probe keeps a whole position's draw events before the final sweep:
1,354,271 × 16 = 21,668,336 B logical maximum here. Cutting the buffer to
the heaviest single row (3,891 events) requires a different producer order
and charging rebinning. The retained bytes exclude the input, maps used
by interning, temporary evaluation colours (plus 506,644 B for one
1080 illustration word table), work queues and verification. Peak RSS
of both arms plus diagnostics was 127,344 KiB.

```
math width=1920 poses=4 edges=23375 edgeRows=51368 drawRows=10324 maxBand=30 bits=5
directCross=1784950 projected=49601 off=0 scalarFallback=3539 directResidual=6667 field=61076 side=61076 retest=132599
updates=103837 touched=64197 singleton=36235 scans=13136 add=231679 fullAdd=107530 or=202340 multiPeak=25 maxRow=28
events=60601 maxEvents=16702 maxPerRow=169 headers=133920 intervals=57528 visits=49566 intern=47955 words=444 retainedB=243768 writesB=66355200 changed=97885
parallax width=320 poses=2 edges=628769 edgeRows=813480 drawRows=100120 maxBand=711 bits=10
directCross=12381756 projected=757783 off=63726 scalarFallback=154578 directResidual=248309 field=662806 side=662806 retest=930264
updates=1323272 touched=440270 singleton=191476 scans=118359 add=3565550 fullAdd=830958 or=1327975 multiPeak=51 maxRow=118
events=423456 maxEvents=212174 maxPerRow=3549 headers=2160 intervals=64348 visits=875701 intern=476650 words=28847 retainedB=879755 writesB=921600 changed=115200
parallax width=1920 poses=2 edges=1329613 edgeRows=2472893 drawRows=503122 maxBand=320 bits=9
directCross=74540680 projected=2433757 off=200766 scalarFallback=185683 directResidual=381341 field=2883665 side=2883665 retest=5878851
updates=4948853 touched=2737625 singleton=1767346 scans=1111477 add=11718328 fullAdd=3078669 or=7478738 multiPeak=100 maxRow=156
events=2701414 maxEvents=1354271 maxPerRow=3891 headers=66960 intervals=846943 visits=12242131 intern=4410865 words=126661 retainedB=5324894 writesB=33177600 changed=4147200
peakKiB=127344
```
