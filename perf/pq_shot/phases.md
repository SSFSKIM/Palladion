# When the fractional shutter endpoints repeat

[The rigid primitive](rigid.md) does not step along the travel
distance, but an arbitrary endpoint still needs a search and a
partial nonlinear integral. Test a different retained product when
the same small set of endpoint fractions occurs repeatedly at
different integer locations or with different speed and duration.

## Representation

Use the identical piecewise quadratics and integration convention.
For endpoint displacement a and integer destination x, the source
coordinate u=x−a has fraction ceil(a)−a. The test bank is built
only for fractions 1/8 and 5/8, with hold values at 1/8. Validate
the motion once before using the bank. A new fraction **misses**;
a hold also needs a decoded instantaneous colour, not a primitive
value. These dyadic inputs and times are exactly represented. This
is a deliberately narrow cache, not an assumption that authored
times always land on a convenient lattice.

Store the primitive at integer indices plus each allowed fraction
throughout the finite horizontal support. The constant background
gives analytic infinite tails; there is no distance-sized apron.
For a query that lands in a constant-colour piece, the primitive is
linear there. Share its descriptor with all matching indices across
both phases, preserving multiplication order. For nonconstant
pieces store the evaluated three-channel double value and, where
needed, its separate hold colour. A 16-column block is represented
by one 32-bit token if all addresses point at the same descriptor;
otherwise it has a directory entry and a short table of per-index
tokens. The lookup has bounded depth and needs no new quadrature
on a hit. The builder asserts fewer than 32,768 integer slots per
row on these inputs; a general allocator would need admission
control or a fallback on extremely extended offscreen geometry.

[phases.cpp](phases.cpp) compares against three controls:

* A monotone cursor per endpoint advances through the original
  polynomial intervals as x increases. No repeated binary search;
  this is the natural full-frame alternative. Check all served
  final floating channel values bit for bit and sample the earlier
  binary-search implementation as an additional control.
* Shift the entire short motion by 41 pixels. With an otherwise
  identical plate, moving every leg by the same integer means the
  finished exposure itself translates. Check the packed overlap;
  do not credit the bank with improving on copying known output.
* Move both endpoints of the short motion by just 1/1024 pixel.
  Use the exact cursor on that miss and measure the error if it
  had been silently relabelled a hit. A bank-only deployment that
  dropped the row polynomials would have to rebuild them on this
  miss, not just advance cursors.

The other paths are the short, long and asymmetric reversal with
hold from the first experiment. The phase-bank test does not
claim a new colour integral or an independent dense time check.
The cost of obtaining the primitive still applies. The harness
reads each row once, builds both alternatives and publishes five
complete pictures. Retained totals across a whole frame are separate
from peak row storage.

## Result

**Use completed output for whole-pixel shifts of the same motion.
Use the monotone cursor on a one-off view. The bank earns a comparison
when leg lengths or weights change repeatedly but their endpoint
fractions do not.** That reuse assumption is visible and testable;
the workload here is not a forecast of its frequency.

Private `91fcfe820`, runner `phases`, Linux GCC 11.4; unused
shared helper warnings only. Four served views per input matched the
cursor bit for bit on all 16,588,800 final floating RGB triples,
before packing. The three paths shared with [rigid](rigid.md)
also reproduce its packed checksums. No claim of native throughput
or engine equivalence.

| f51 | Math | Flat |
|---|---:|---:|
| Unrestricted interval payload B | 2,797,904 | 143,913,120 |
| Dense two-phase + one-hold payload B | 16,312,896 | 176,356,440 |
| Bank logical payload B | 1,368,652 | 29,871,268 |
| Allocated bank vector payload B, sum over rows | 1,901,576 | 44,069,760 |
| Bank row headers B, if retained | 311,040 | 311,040 |
| Peak single-row bank vectors B | 16,384 | 71,680 |
| Shared descriptors | 4,509 | 90,609 |
| Integer index slots before phases | 226,568 | 2,449,395 |
| Lookup blocks / expanded | 29,042 / 6,306 | 307,370 / 126,871 |
| Cold phase cursor advances | 49,419 | 2,569,067 |
| Additional nonlinear quadrature points | 570,816 | 14,902,152 |

The dense control is the storage of three RGB-double arrays on the
same finite integer support, not another timed implementation.
The headers are in addition to the logical or allocated payload,
not both. The unlimited table excludes a directory. The compiler
holds both forms at construction and temporary indexing vectors.
If both the bank and arbitrary-phase fallback need to remain hot,
their retained sizes add; the smaller bank only replaces the
polynomials when the allowed fractions suffice or misses rebuild.
Adding phases increases literal and directory costs. The plate
cost and prefix integration in [rigid.md](rigid.md) precede this
additional work.

| Flat path | Cursor advances | Cursor quadrature points | Bank requests | Second-level table reads |
|---|---:|---:|---:|---:|
| 8.5 px | 2,522,622 | 12,884,196 | 4,147,200 | 1,740,857 |
| 127.5 px | 2,506,378 | 13,067,304 | 4,147,200 | 1,759,339 |
| Turn and hold | 6,305,987 | 25,807,200 | 10,368,000 | 4,352,826 |

On hits there are no knot searches or new quadrature calls, but
the bank still evaluates linear pieces, adds weighted differences,
encodes, and writes 8,294,400 bytes per frame. Only 355,278 of
the 4,147,200 short-motion requests on flat are literal lookups.
A single short query takes **fewer** nonlinear points with a
cursor than the additional bank build. For two different legs
the quadrature balance reverses, not necessarily total runtime.

The 41-pixel motion translation reuses 2,029,320 finished pixels
per plate, leaving only 44,280 exposed. Direct output reindexing
needs neither the interval table nor an exposure lookup on the
overlap. In contrast, pretending the 1/1024 shift were unchanged
would alter 851 packed math and 8,890 packed flat pixels, despite
maximum differences of just 0.088 and 0.060 continuous code. Use
a miss rather than silently weakening an exact product contract.

## Output

`served=0` reports the negative control's reads in addition to the
actual fallback work; its output checksum is that of the exact cursor.
`wrongPhase` is changed pixels / over one / peak @ x. The printed
`prefix` and bank totals are logical sums across all rows. RSS includes
the full evidence harness, not just the streaming cache.

```text
plate=math
input=4835 joined=176 nonhorizontal=4659 horizontal=128 endpoints=9006 order=105799 vertexSort=134347 lookups=332 rational=160 liveRational=160 carriers=4695 retainedB=193860 capacityB=270248
math prefix=2797904 rows=1080 rowHeaders=311040 k=226568 flat=435383 nonlinear=16836 descriptors=4509 blocks=29042 mixed=6306 denseB=16312896 cacheB=1368652 capacityB=1901576 peakRowB=16384 steps=49419 buildPoints=570816 checked=8294400 scroll=2029320 misses=2073600
math path=short served=1 cursor=49562 points=570816 constant=1306128 reads=4147200 background=3694981 hold=0 common=435383 values=16836 gather=88523 bytes=8294400 hash=18407224809841214616
math path=long served=1 cursor=49562 points=570816 constant=1306128 reads=4147200 background=3694981 hold=0 common=435383 values=16836 gather=88523 bytes=8294400 hash=10993153053763815411
math path=turn served=1 cursor=123905 points=1143672 constant=2611974 reads=10368000 background=9237595 hold=2073600 common=1088306 values=42099 gather=221333 bytes=8294400 hash=18427947538508839067
math path=sameSpeed served=1 cursor=49562 points=570816 constant=1306128 reads=4147200 background=3694981 hold=0 common=435383 values=16836 gather=88523 bytes=8294400 hash=11666904249551275160
math path=newPhase served=0 cursor=49562 points=571524 constant=1306143 reads=4147200 background=3694981 hold=0 common=435383 values=16836 gather=88523 bytes=8294400 hash=9082329794118738640 wrongPhase=851/0/0.0879404@598
plate=flat
input=657868 joined=275068 nonhorizontal=382800 horizontal=2843 endpoints=651076 order=17116610 vertexSort=14218605 lookups=243779 rational=95608 liveRational=41488 carriers=346462 retainedB=17093428 capacityB=29968896
flat prefix=143913120 rows=1080 rowHeaders=311040 k=2449395 flat=4485621 nonlinear=411078 descriptors=90609 blocks=307370 mixed=126871 denseB=176356440 cacheB=29871268 capacityB=44069760 peakRowB=71680 steps=2569067 buildPoints=14902152 checked=8294400 scroll=2029320 misses=2073600
flat path=short served=1 cursor=2522622 points=12884196 constant=11378831 reads=4147200 background=0 hold=0 common=3791922 values=355278 gather=1740857 bytes=8294400 hash=11904698803569851573
flat path=long served=1 cursor=2506378 points=13067304 constant=11358700 reads=4147200 background=1622 hold=0 common=3785211 values=360367 gather=1759339 bytes=8294400 hash=9519132063503219281
flat path=turn served=1 cursor=6305987 points=25807200 constant=22754753 reads=10368000 background=0 hold=2073600 common=9479350 values=888650 gather=4352826 bytes=8294400 hash=16650750947842097023
flat path=sameSpeed served=1 cursor=2516070 points=13050444 constant=11365119 reads=4147200 background=0 hold=0 common=3787351 values=359849 gather=1757091 bytes=8294400 hash=17296099520410317668
flat path=newPhase served=0 cursor=2522622 points=12883584 constant=11378798 reads=4147200 background=0 hold=0 common=3791922 values=355278 gather=1740857 bytes=8294400 hash=11924433704880602629 wrongPhase=8890/0/0.0592199@1134
peakKiB=214640
```
