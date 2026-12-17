# Rigid horizontal motion: integrate decoded energy from visible edges

The aligned-square experiment in
`399cb6730:cpp/scene/tests/shutter_colour.cpp` sums neighbour-pair
response integrals. That works for an aligned rectangular plate. Is
there a distance-independent exposure query for overlapping flat
colours, slanted edges, fractional starts and reversals?

## Which integral?

Use a fixed [planar field](affine.md) of final encoded Q24 RGB over
one opaque constant backdrop. One whole plate translates rigidly in
x. For a row let C(x) be the vertically integrated encoded colour at
a point x. Define B(s) as the integral of C over [s,s+1]. This is the
unit spatial box average, not an instantaneous point query. Evaluate
each channel of

    F(z) = integral up to z of decode_sRGB(B(s)) ds
    moving leg at pixel i = [F(i−start) − F(i−end)] / (end−start)

Multiply by the leg's share of shutter time, sum in display-linear
values and encode **once** at the end. Reverse motion preserves
the same mean if the path is exactly retraced at constant speed.
A stationary leg contributes decode(B(i−start)), not a divide by
zero. An out-and-back motion cannot be replaced with the chord
between shutter endpoints. In particular moving the whole plate
does **not** mean interpolating the previous filtered image, decoding
the integral of B or averaging encoded exposures.

This is continuous model time. No Flick sampling, exposure grouping,
depth, multiple independent object schedules, engine colour-key
identity or production parity is implied. Use the same sRGB thresholds
and powers as the aligned witness, not the actual scene package.
The controls here do not require rebuilding any package.

## From the field to the primitive

* Clip each visible directed jump to the row. Its contribution to C
  is its signed RGB change times the clipped height, ramped from
  zero to one over the range of x traversed. Vertical edges are
  steps. Include offscreen pieces: the moving viewport may see them.
* Sort ramp endpoints. Maintain the completed contributions and
  evaluate only the ramps currently spanning a knot. Keep both
  one-sided values at a discontinuity. Re-evaluation avoids carrying
  an ill-conditioned derivative after an almost vertical edge ends,
  but many mutually spanning ramps can make this construction
  quadratic. Charge those active visits, not merely a sort.
* B is continuous. Its derivative is C(s+1)−C(s). Merge the original
  knot sequence with its unit translate. On each adjacent interval
  the two one-sided derivatives give a **quadratic** B by integration
  from the preceding value. Start from the background and check
  return to it. A boundary X=Y has B(s)=1/2+s−s²/2 on [0,1]:
  the midpoint is 7/8, not the linear interpolation 3/4.
* Build a cumulative **decoded** energy at each interval start.
  A partial interval uses the same bounded numerical integration:
  split at the turning point and the sRGB knee roots, integrate
  the linear toe polynomial directly and use 12-point Gauss–Legendre
  on each remaining piece. Constants have a direct branch. The
  geometry argument is analytic; the nonlinear integral and its
  floating accumulator are **not** a proof of exact real energy.
* A leg uses two binary searches and two bounded endpoint evaluations
  per pixel, with constant-background tails. No loop traverses the
  distance or the intervening knots. Construction depends on the
  plate, row and geometry; it does not depend on motion length.
  For K intervals, query cost per pixel is O(legs × (log K + 1)).
  This says nothing about whether that constant beats eight poses.
  A short nonzero motion can amplify cancellation of prefixes, and
  many reversals cost many legs. A variable-speed path needs a
  different measure, not just the endpoints.

## Controls and falsifiers

Use a grid-aligned 18-pixel square with 9-pixel excursion, 25%
hold and equal out/back durations. A second row combines an
oblique edge with alternating half-pixel strips. In its striped
region successive opening pixels are all half white, but between
them the box can be fully white or black. A third uses 512
overlapping multicolour trapezoids in 256 pixels. Use W-math and
W-illus-flat at f51 for full-frame outputs and cost.

Short and long legs start at 0.375 px and end at 8.875 and
127.875 px. The turn goes to 17.875 in 1/4 of the time, returns
to −2.125 in 5/8 and holds there for 1/8. Separately compare the
strip row's full reversal. The interpolation control gets exact
unquantized B at integer positions **including the needed apron**
and integrates its piecewise-linear interpolation via the closed
sRGB primitive. It is stronger than bilinear sampling of packed
opening pixels, not a reimplementation of the aligned special case
on arbitrary geometry.

The independent temporal control reprojects and clips every
height-weighted jump at **each** midpoint pose, forms spatial box
averages by a fresh row derivative and prefix, then decodes and
accumulates. It shares the frozen geometry, clipped ramp inputs and
transfer functions but not the knot construction, quadratic model
or quadrature. Use N and 2N midpoint samples per nonstatic leg
with N at least 2,048 and at least 64 per pixel of longest travel.
Also evaluate eight equally spaced times from the opening. Dense
comparisons cover every pixel of each synthetic row and the row
with most clipped pieces in each capture, **not** every output row.

## Evidence

**Yes, conditional on rigid piecewise-constant speed and the
unfiltered colour boundaries.** None of the 12 audited row/motion
pairs had a packed discrepancy from the denser evaluation. That
is an observation, not an identity or a bound for other inputs.
The value of this construction is distance-independent query work,
not a cheap build. Do not retain every polynomial by default.

[rigid.cpp](rigid.cpp), private `6d19f47bd`, runner `rigid`, Linux
GCC 11.4. One unused helper warning from the shared affine comparison.
An initial run at `351c84201` stopped on flat art: two distinct
double coordinates gave the same knot after subtraction by one,
causing an attempted zero-width interval. Keep the first left
limit and last right limit there. The rerun exercised the duplicate
with adjacent representable coordinates and coalesced one such
case on flat. Return-to-background drift at most 7.34×10⁻¹⁴.

Peaks in display codes. The first two columns compare N vs 2N and
the prefix vs 2N. Other controls compare with the prefix. The
square row uses synthetic #eee, not the engine paint. U8 here
means eight opening-based uniform times in continuous model time.

| Row / motion | Double N | Prefix | Neighbour ramp | U8 | Endpoints only |
|---|---:|---:|---:|---:|---:|
| Aligned square / pulse | .000109 | .000033 | <1e−9 | 50.92 | 202.24 |
| Strips / one pixel | .000007 | .000003 | 68.29 | 14.06 | 0 |
| Strips / return | .000082 | .000015 | 34.48 | 22.71 | 207.06 |
| Dense / short | .000015 | .000005 | 2.70 | 15.81 | 0 |
| Dense / long | .000017 | .000006 | .40 | 21.58 | 0 |
| Dense / turn | .000010 | .000003 | 1.29 | 8.02 | 48.06 |
| Math y953 / short | .000132 | .000044 | 11.24 | 55.69 | 0 |
| Math y953 / long | .000725 | .000161 | 3.64 | 95.26 | 0 |
| Math y953 / turn | .000301 | .000101 | 7.57 | 91.85 | 223.35 |
| Flat y112 / short | .000026 | .000009 | 2.59 | 20.17 | 0 |
| Flat y112 / long | .000016 | .000006 | .44 | 43.29 | 0 |
| Flat y112 / turn | .000029 | .000010 | 1.98 | 29.99 | 137.46 |

The zero endpoint errors on a straight leg are by construction:
that control is a single constant-speed leg connecting the first
and last positions, not two sampled pictures. It is wrong for a
turn or an unequal hold. The worst neighbour failure occurs even
without a sloped edge. Alternating white strips give identical
opening 1/2 coverage for adjacent pixels but the half-integer
coverage alternates between zero and one. The oblique triangle
separately verifies 7/8 rather than 3/4 at the midpoint.

### Construction

The [affine compiler](affine.md) still precedes this calculation.
For flat it processed 25,580,992 segment visits, 56,805,843 packet
sort comparisons, 10,792,384 blends, 17,116,610 interval sort and
14,218,605 vertex sort comparisons, producing a 17,093,428-byte
field. Math has a 193,860-byte field. These are not free inputs.

| Additional cost | Math | Flat |
|---|---:|---:|
| Row-clipped pieces | 9,941 | 532,307 |
| Endpoint sorts: comparisons | 112,735 | 17,047,709 |
| Active ramp visits / peak | 7,784 / 3 | 1,580,252 / 19 |
| Vertical knots | 12,741 | 643,777 |
| B intervals / nontrivial quadratic | 24,781 / 15,247 | 1,284,630 / 1,090,960 |
| Nonlinear quadrature points | 667,212 | 44,157,948 |
| Polynomial + prefix payload B | 2,797,904 | 143,913,120 |
| Peak one-row vector capacity B | 28,672 | 917,504 |

The payload charges 112 bytes per B interval and 32 per nonempty
row tail; exclude the row directory and common background. Retaining
a whole flat table would be expensive. The harness instead compiles
one row, answers all requested exposures there, then discards it.
It still retains the gathered ramp arrays (30,583,040 allocated
payload bytes on flat), transient events, live sets, knots, three
destination frames and validation arrays. No claim of sub-MB total
memory. A new paint, backdrop, geometry, scale or y placement can
invalidate the field or the row tables; an x leg alone need not.

### Query and output

| 1080p query | Interval search comparisons | Nonlinear quadrature points | Constant-piece channel evaluations |
|---|---:|---:|---:|
| Math 8.5 px | 2,694,863 | 570,816 | 1,306,128 |
| Math 127.5 px | 2,694,863 | 570,816 | 1,306,128 |
| Flat 8.5 px | 41,248,549 | 12,884,196 | 11,378,831 |
| Flat 127.5 px | 41,236,158 | 13,067,304 | 11,358,700 |
| Flat turn + hold | 103,121,712 | 25,807,200 | 22,754,753 |

The 15× longer leg uses the same number of endpoint requests.
The counts can still vary with endpoint location, background tails
and roots of the polynomial. The turn includes another 2,073,600
hold queries. Counts exclude decoding constants, holds and
background from the quadrature count, and all cases still encode
three channels and write 8,294,400 bytes per view. The dense long
audit sampled 16,320 poses on just one row. There is no wall-time
or native performance inference here.

## Output

Error tuples are changed packed pixels / pixels over one code /
peak absolute channel delta @ x. `poses` counts N and 2N evaluations
including holds. `powerPoints` counts high-branch quadrature
points, not all transfer functions. `rowsB` is allocated ramp
payload, `prefixB` is logical retained payload across all rows.
Checksums are diagnostics, not comparisons.

```text
study=square size=128x1
edges=4 bandRefs=4 visits=64 packets=14 sort=45 order=0 refine=10 undo=2 leaves=4 applied=4 blends=2 visible=4 merged=2 spans=2 carriers=2 peakLog=2 peakPacketInput=3 bytes=92 capacity=80
rationalSort=0 pairs=0 pieces=0
input=2 joined=0 nonhorizontal=2 horizontal=2 endpoints=4 order=2 vertexSort=7 lookups=0 rational=0 liveRational=0 carriers=4 retainedB=172 capacityB=160
square row=0 fragments=2 motion=pulse poses=4097/8193 sampleSteps=8 opening=140 doubleN=0/0/0.000108711@81 prefix=0/0/3.25204e-05@81 linear=0/0/2.53948e-11@81 U8=18/18/50.9235@81 chord=18/18/202.238@73
square rowsB=80 fragments=2 events=2 sort=2 rampReads=0 peakRamps=0 knots=2 intervals=3 quadratic=0 prefixB=368 peakIntervals=3 peakCapacity=448 powerPoints=72 constants=3 toe=6 coalesced=0 drift=0
square query=pulse bsearch=190 nonTail=76 holds=128 powerPoints=0 constants=192 toe=0 outputB=512 checksum=17727579265783625186
study=sliver size=128x1
edges=228 bandRefs=228 visits=570 packets=171 sort=1240 order=0 refine=57 undo=0 leaves=114 applied=114 blends=57 visible=114 merged=0 spans=114 carriers=114 peakLog=114 peakPacketInput=171 bytes=4572 capacity=5120
rationalSort=0 pairs=0 pieces=0
input=114 joined=0 nonhorizontal=114 horizontal=114 endpoints=228 order=712 vertexSort=2136 lookups=0 rational=0 liveRational=0 carriers=116 retainedB=7340 capacityB=9120
sliver row=0 fragments=114 motion=one poses=2048/4096 sampleSteps=8 opening=132 doubleN=0/0/6.68161e-06@12 prefix=0/0/2.23196e-06@98 linear=115/115/68.2936@25 U8=60/60/14.0554@7 chord=0/0/0@-1
sliver row=0 fragments=114 motion=reverse poses=4096/8192 sampleSteps=8 opening=135 doubleN=0/0/8.19751e-05@124 prefix=0/0/1.42809e-05@12 linear=121/121/34.4837@122 U8=122/122/22.7073@124 chord=124/124/207.059@8
sliver rowsB=5120 fragments=114 events=115 sort=718 rampReads=1 peakRamps=1 knots=115 intervals=117 quadratic=2 prefixB=13136 peakIntervals=117 peakCapacity=14336 powerPoints=4140 constants=6 toe=342 coalesced=0 drift=0
sliver query=one bsearch=1695 nonTail=245 holds=0 powerPoints=8064 constants=36 toe=336 outputB=512 checksum=11306506939213696010
sliver query=reverse bsearch=3390 nonTail=490 holds=0 powerPoints=16488 constants=90 toe=684 outputB=512 checksum=5015071482734200315
study=dense size=256x1
edges=2048 bandRefs=2048 visits=5120 packets=514 sort=28414 order=511 refine=1 undo=0 leaves=513 applied=1024 blends=512 visible=1024 merged=0 spans=1024 carriers=1024 peakLog=1024 peakPacketInput=1536 bytes=40972 capacity=40960
rationalSort=0 pairs=0 pieces=0
input=1024 joined=0 nonhorizontal=1024 horizontal=1024 endpoints=2048 order=10899 vertexSort=24688 lookups=0 rational=0 liveRational=0 carriers=1026 retainedB=65580 capacityB=81920
dense row=0 fragments=1024 motion=short poses=2048/4096 sampleSteps=8 opening=268 doubleN=0/0/1.42438e-05@0 prefix=0/0/4.70143e-06@0 linear=174/9/2.70479@1 U8=256/173/15.807@0 chord=0/0/0@-1
dense row=0 fragments=1024 motion=long poses=8160/16320 sampleSteps=8 opening=387 doubleN=0/0/1.62673e-05@0 prefix=0/0/5.19329e-06@0 linear=52/0/0.397961@129 U8=256/249/21.5847@2 chord=0/0/0@-1
dense row=0 fragments=1024 motion=turn poses=4097/8193 sampleSteps=8 opening=280 doubleN=0/0/9.25623e-06@253 prefix=0/0/2.95768e-06@253 linear=175/4/1.28839@253 U8=256/256/8.02488@0 chord=256/256/48.0642@0
dense rowsB=40960 fragments=1024 events=2048 sort=23772 rampReads=2046 peakRamps=2 knots=2048 intervals=2055 quadratic=1201 prefixB=230192 peakIntervals=2055 peakCapacity=458752 powerPoints=61776 constants=1530 toe=0 coalesced=0 drift=2.27682e-18
dense query=short bsearch=5548 nonTail=504 holds=0 powerPoints=21156 constants=0 toe=0 outputB=1024 checksum=14805429593513743699
dense query=long bsearch=4238 nonTail=385 holds=0 powerPoints=15912 constants=0 toe=0 outputB=1024 checksum=4682714464219212966
dense query=turn bsearch=13692 nonTail=989 holds=256 powerPoints=42504 constants=0 toe=0 outputB=1024 checksum=855645666131879629
study=math size=1920x1080
edges=6003 bandRefs=6895 visits=238513 packets=74365 sort=266674 order=10350 refine=36102 undo=47502 leaves=37941 applied=48225 blends=22465 visible=36142 merged=31307 spans=4511 carriers=4627 peakLog=56 peakPacketInput=565 bytes=182308 capacity=327680
rationalSort=770 pairs=166 pieces=324
input=4835 joined=176 nonhorizontal=4659 horizontal=128 endpoints=9006 order=105799 vertexSort=134347 lookups=332 rational=160 liveRational=160 carriers=4695 retainedB=193860 capacityB=270248
math row=953 fragments=90 motion=short poses=2048/4096 sampleSteps=8 opening=1932 doubleN=0/0/0.000131052@1162 prefix=0/0/4.37684e-05@1162 linear=192/179/11.2358@1161 U8=163/150/55.6903@421 chord=0/0/0@-1
math row=953 fragments=90 motion=long poses=8160/16320 sampleSteps=8 opening=2051 doubleN=0/0/0.000724066@1094 prefix=0/0/0.00016078@725 linear=1207/570/3.63552@1280 U8=1267/1058/95.2605@1266 chord=0/0/0@-1
math row=953 fragments=90 motion=turn poses=4097/8193 sampleSteps=8 opening=1944 doubleN=0/0/0.000300392@1725 prefix=0/0/0.000100134@1725 linear=302/243/7.56559@1170 U8=299/290/91.8466@782 chord=313/309/223.348@1154
math rowsB=553680 fragments=9941 events=17268 sort=112735 rampReads=7784 peakRamps=3 knots=12741 intervals=24781 quadratic=15247 prefixB=2797904 peakIntervals=231 peakCapacity=28672 powerPoints=667212 constants=13762 toe=21616 coalesced=0 drift=2.71051e-17
math query=short bsearch=2694863 nonTail=452219 holds=0 powerPoints=570816 constants=1306128 toe=15515 outputB=8294400 checksum=18407224809841214616
math query=long bsearch=2694863 nonTail=452219 holds=0 powerPoints=570816 constants=1306128 toe=15515 outputB=8294400 checksum=10993153053763815411
math query=turn bsearch=6736487 nonTail=904343 holds=2073600 powerPoints=1143672 constants=2611974 toe=30935 outputB=8294400 checksum=18427947538508839067
study=flat size=1920x1080
edges=683083 bandRefs=758264 visits=25580992 packets=6513949 sort=56805843 order=2420929 refine=2687402 undo=6191681 leaves=3387426 applied=5590197 blends=10792384 visible=3424279 merged=2766411 spans=424704 carriers=344823 peakLog=1570 peakPacketInput=14817 bytes=15710076 capacity=20971520
rationalSort=758276 pairs=360612 pieces=233164
input=657868 joined=275068 nonhorizontal=382800 horizontal=2843 endpoints=651076 order=17116610 vertexSort=14218605 lookups=243779 rational=95608 liveRational=41488 carriers=346462 retainedB=17093428 capacityB=29968896
flat row=112 fragments=1972 motion=short poses=2048/4096 sampleSteps=8 opening=1932 doubleN=0/0/2.52681e-05@1788 prefix=0/0/8.43251e-06@1788 linear=351/88/2.5854@947 U8=486/450/20.1746@947 chord=0/0/0@-1
flat row=112 fragments=1972 motion=long poses=8160/16320 sampleSteps=8 opening=2051 doubleN=0/0/1.52199e-05@1264 prefix=0/0/5.03734e-06@1264 linear=428/0/0.436145@162 U8=1496/1460/43.2856@555 chord=0/0/0@-1
flat row=112 fragments=1972 motion=turn poses=4097/8193 sampleSteps=8 opening=1944 doubleN=0/0/2.84522e-05@957 prefix=0/0/9.47104e-06@957 linear=324/32/1.98089@55 U8=722/648/29.9937@956 chord=754/734/137.455@940
flat rowsB=30583040 fragments=532307 events=1039624 sort=17047709 rampReads=1580252 peakRamps=19 knots=643777 intervals=1284630 quadratic=1090960 prefixB=143913120 peakIntervals=4305 peakCapacity=917504 powerPoints=44157948 constants=284681 toe=633 coalesced=1 drift=7.33865e-14
flat query=short bsearch=41248549 nonTail=4147200 holds=0 powerPoints=12884196 constants=11378831 toe=526 outputB=8294400 checksum=11904698803569851573
flat query=long bsearch=41236158 nonTail=4145578 holds=0 powerPoints=13067304 constants=11358700 toe=526 outputB=8294400 checksum=9519132063503219281
flat query=turn bsearch=103121712 nonTail=8294400 holds=2073600 powerPoints=25807200 constants=22754753 toe=1058 outputB=8294400 checksum=16650750947842097023
peakKiB=213992
```
