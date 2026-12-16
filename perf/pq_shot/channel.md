# Exposure with bounded state, not a dictionary

**Use the half table only as an opaque fast path on a dense workload,
and only if the arithmetic can be reproduced on the executing device.**
The tested row merger needs no global tuple or state cache. But a cold
table actually computes more colours than the sparse math exposure needs,
and a translucent edit to the dense art defeats it completely.

The [joint-tuple trial](exposure.md) spent as much as 27 MB on a cache of
run colours in a single exposure. The background-only resolve has much
less state than that. Preserve all eight half words to decide **where a
run closes**, then factor the work of computing its contribution:

* At alpha zero, use the mean of m copies of the backdrop, precomputed
  by the same ordered float32 additions then division. Precompute its
  encoded colour too. Only eight lengths here.
* At alpha one, the run contribution before weighting is the exact sRGB
  decode of the three individual half channels, not a function of the
  count or backdrop. A precomputed table with 15,361 entries covers
  nonnegative binary16 from 0 through 1, including subnormals. If the
  run has length eight it is the whole pixel; a second table stores the
  exact encode-and-pack result of each decoded channel. The linear
  output still uses the ordinary arithmetic.
* Otherwise the run colour depends on raw premultiplied RGBA and m.
  A 512-slot direct-mapped cache stores the full key and rejects hash
  collisions. It does not need point alphas once the run is known.
  On miss use the actual arithmetic, including the rounded encoded
  backdrop of **that run length**. Contributions still add in order.

The table depends on the arithmetic and output transform. It is generated
in the same CPU process by the same functions as the oracle; every half
entry checks widen then narrow identity. This is not a portable table of
shader results. On a native executor one would have to generate and
validate on the same device and preserve the arithmetic, including
subnormal behavior. A spatially varying view is not admitted.

The streaming arm receives only each step's ordered list of (end,
eight half words) for the current row. Mark a bit per step at each
span start; a second-level bitmap tracks nonempty columns. Visit the
union in order and advance **only** the steps whose spans start there,
performing a fresh run reduction on that interval. No global state IDs
or persistent eight-tuples. The input generator still holds the full
eight-step atlas so the diagnostic can check the result independently,
not evidence that the upstream producer is itself streaming.

Compare on the same poses as [exposure.cpp](exposure.cpp), original
and an authored-model stress that dims all eight state channels by
11/16 and re-rounds to half. The latter takes away **every** opaque
fast path. The unbounded-cache control has the original interval
boundaries even for the edited query but compares the edited values
to form runs. Check both paths' float32 RGB and packed bytes against
a third reduction with no cache. The edited input is constructed,
not a claim about typical opacity animation.

## Evidence

Private CPU numerical probe `7339f5e7e` [channel.cpp](channel.cpp), same
[runner](README.md), argument `channel`. GCC 11.4 warned about an unused
decode helper, not the table generator. Every float32 RGB component and
packed code matched both controls, 8,409,600 pixels over both versions.
The same 15,361 table entries are **recomputed at the start of each query**
in this diagnostic. A warm resident implementation would need a separate
validity proof for arithmetic and transformation.

| Cost in one eight-step exposure | W-math 1080 | Parallax 320 | Parallax 1080 |
|---|---:|---:|---:|
| Peak source spans in a single row across steps | 752 | 1,980 | 3,704 |
| Ordinary opaque run visits | 9,608 | 165,966 | 2,358,211 |
| Ordinary opaque RGB cache fills, unbounded control | 97 | 92,512 | 292,537 |
| Ordinary three-channel table reads | 28,824 | 497,898 | 7,074,633 |
| Ordinary full-run packed shortcuts | 1,887 | 4,414 | 47,463 |
| Fade: opaque table reads | 0 | 0 | 0 |
| Fade: mixed misses, 512 slots / unbounded control | 3,333 / 2,554 | 139,575 / 92,509 | 1,305,401 / 292,598 |

For original parallax the table removes the run-time decode powers, but
reading 7.07M scalar entries is still roughly 28.3MB logical reads. Still
pack 567,116 intervals with the ordinary output function; the packed
shortcut is not a general output LUT. For math a cold table performs
15,361 scalar decodes **and** 15,361 encodes just to save 97 distinct
RGB decodes and the packed shortcuts. In the faded version all nonempty
states are translucent, and the direct-mapped cache can lose useful entries
across rows. The control caches by original state and run length, including
point labels; a key omitting those labels after forming each run can only
improve its reuse. The control keeps the original spatial span boundaries,
so after the fade the bounded arm sometimes has fewer intervals. Don't
interpret this as a pure hash-table comparison.

Logical bounded state: 15,361 × 8 = 122,888 table bytes (packed codes
are actually u32 here), 512 × 24 = 12,288 cache bytes, and 192 bytes of
backdrop prefixes. Add the active row's raw input, up to 3,704 × 20 =
74,080 bytes with ordinary alignment at 1080, the per-step event bitmap
(1,921 bytes), column occupancy (248), and cursors. The upstream atlas,
pose construction, input packing, verification buffers and allocator slack
are separate. The bounded reader traverses each span twice (mark then
consume). Compare the state-ID control's 27,401,239 B cache with care:
it can use shorter input spans on the wire and can also implement an
on-demand cache rather than reserve all eight lengths. No attempt to
bound the whole frame by one row until a producer can supply that row.
Full final stores remain, regardless of the cache.

```
segments=48418 crossings=3533724
math w=1920 fade=0 source=112012 peakRow=752 intervals=20416 opaqueOpening=12398 pixels=2073600
runs=42828 cacheFills=2562 cacheB=135994 blankFills=8 opaqueFills=97 blank=14908 opaque=9608 mixed=18312 hits=15411 misses=2901 lookups=28824 packedTable=1887 packedOrdinary=18529 entryB=24
math w=1920 fade=1 source=112012 peakRow=752 intervals=20416 opaqueOpening=0 pixels=2073600
runs=42828 cacheFills=2562 cacheB=135994 blankFills=8 opaqueFills=0 blank=14908 opaque=0 mixed=27920 hits=24587 misses=3333 lookups=0 packedTable=0 packedOrdinary=20416 entryB=24
segments=2659225 crossings=49163512
parallax w=320 fade=0 source=202051 peakRow=1980 intervals=30283 opaqueOpening=57600 pixels=57600
runs=165966 cacheFills=92512 cacheB=8492738 blankFills=0 opaqueFills=92512 blank=0 opaque=165966 mixed=0 hits=0 misses=0 lookups=497898 packedTable=4414 packedOrdinary=25869 entryB=24
parallax w=320 fade=1 source=202019 peakRow=1980 intervals=30281 opaqueOpening=0 pixels=57600
runs=165905 cacheFills=92509 cacheB=8492738 blankFills=0 opaqueFills=0 blank=0 opaque=0 mixed=165903 hits=26328 misses=139575 lookups=0 packedTable=0 packedOrdinary=30281 entryB=24
segments=5439626 crossings=295976926
parallax w=1920 fade=0 source=1971855 peakRow=3704 intervals=614579 opaqueOpening=2073600 pixels=2073600
runs=2358211 cacheFills=292537 cacheB=27401239 blankFills=0 opaqueFills=292537 blank=0 opaque=2358211 mixed=0 hits=0 misses=0 lookups=7074633 packedTable=47463 packedOrdinary=567116 entryB=24
parallax w=1920 fade=1 source=1971196 peakRow=3704 intervals=614532 opaqueOpening=0 pixels=2073600
runs=2357605 cacheFills=292598 cacheB=27401239 blankFills=0 opaqueFills=0 blank=0 opaque=0 mixed=2357499 hits=1052098 misses=1305401 lookups=0 packedTable=0 packedOrdinary=614532 entryB=24
peakKiB=195632
```
