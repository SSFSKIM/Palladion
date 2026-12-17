# What breaks when the plate accelerates?

The [constant-speed primitive](rigid.md) gives an integral in
**distance**, not time. For an accelerating leg with normalized
displacement r=t², the time fraction below r is √r, with unbounded
density at the start. A uniform integral over the right geometric
support can therefore be wrong. Is it enough to approximate this
one-dimensional measure and keep the actual colour response under
each range?

## A fixed number of range queries

Divide the leg at normalized times 0=a₀<a₁<…<aₘ=1. On one cell
[a,b] use coordinates u=(t−a)/(b−a), v=(t²−a²)/(b²−a²). Let
λ=(b−a)/(b+a). Then v=u−λu(1−u).

* **Mass only.** Distribute b−a uniformly over the displacement
  range. Obtain its average decoded energy by one difference of
  the [same primitive](rigid.cpp). The maximum error of the
  cumulative time fraction on this cell is (b−a)²/[4(a+b)],
  attained halfway in time. Equal-time cells concentrate this
  error at the start.
* **Balanced cells.** Set aⱼ=j(j+1)/[m(m+1)]. Substitution gives
  the same maximum 1/[2m(m+1)] in every cell. This is minimax
  among endpoint-matched constant-density partitions: for a
  fixed allowable sag, the furthest possible next endpoint is
  increasing in the current endpoint, and this sequence uses
  every such endpoint. It is a bound on cumulative time error,
  **not** the same bound on an arbitrary colour. For a bounded-
  variation signal in linear light the integration error is at
  most this sag times its total variation, by integration by parts.
* **Tilted cells.** Use density 1+λ(1−2v) in the local coordinate.
  It is nonnegative, has unit mass and mean 1/2−λ/6, matching
  the average of v(u) exactly. This integrates a response affine
  in v but not all colour responses. The extra primitive G(x)
  integrates x times the decoded response at x. For signed source
  coordinates p and q, evaluate A=ΔF/(q−p) and
  H=(ΔG−pΔF)/(q−p)². The local result is A+λ(A−2H).
  This handles negative displacement without changing the sign
  of time. Both moments share the same nonlinear quadrature
  nodes. Check the first moment of a black-to-white ramp against
  its closed-form sRGB integral.

The test uses m=12, hence 13 primitive endpoints per leg. A
higher-order moment needs more storage and is more sensitive to
cancellation. Use extended-precision cumulative moments in this
diagnostic, keep the earlier binary64 polynomial evaluations and
restrict the test to travel ≥8 pixels. Tiny differences of large
absolute first moments are not a supported shortcut.

## Controls

On the alternating half-pixel strip row and the most fragmented
f51 row of each frozen capture, compare short (8.5 px), long
(127.5 px) and a 63.5 px return (1/4 outward, 3/4 back). All
start at 0.375 and each leg separately uses t², so the return
begins slowly at the other endpoint. The fresh dense control
clips the moving geometry per pose with N and 2N midpoints on
each leg, N at least 4,096 and at least 128 per travelled pixel.
The chord-speed control gives the true endpoints and durations
to the constant-speed primitive but no acceleration information.

13 midpoint colour evaluations match the endpoint count but not
the work per endpoint. A stronger 156-midpoint control evaluates
the quadratic filtered response directly. That budgets one
12-point nonlinear rule per prefix lookup; not an equality in
cost, as constants, knee splits, moment arithmetic and searching
differ. All non-dense methods have a fixed query count per pixel
per leg and share a precompiled frozen plate. No sampling schedule
for independently moving objects is tested here.

## Verdict

**Keep both moments as an approximation candidate for long rigid
ease-in sweeps. Do not use the constant-speed integral unmodified.**
On these nine rows and motions the worst tilted peak was 0.286
code, including reversals. This is not an accuracy bound: even
the long math case changes 73 packed pixels. A denser point
control has a lower peak on short math and flat travel, and a
second moment is unnecessary for true constant speed.

Private [dwell.cpp](dwell.cpp) at `a84db09bb`, runner `dwell`,
Linux GCC 11.4. Compilation warned about unused helpers in the
shared harness. All checks passed. The ramp first moment differed
from its analytic value by 6.21×10⁻¹⁴. Doubling dense evaluations
changed no packed pixels and at most 0.000579 continuous code in
the tested rows. These values are maxima of absolute RGB channel
differences to the denser control.

| Row / path | Constant speed | Equal time ranges | Balanced mass | Balanced + tilt | 13 points | 156 points |
|---|---:|---:|---:|---:|---:|---:|
| Stripes short | 60.00 | .505 | .538 | .073 | 11.12 | .101 |
| Stripes long | 52.95 | 8.050 | 1.583 | .260 | 29.41 | 1.793 |
| Stripes return | 20.06 | 1.175 | .702 | .091 | 27.88 | .811 |
| Math short | 63.27 | 1.400 | 1.700 | .076 | 14.15 | .068 |
| Math long | 67.23 | 11.632 | 2.300 | .285 | 74.05 | 3.560 |
| Math return | 53.90 | 5.592 | 1.758 | .193 | 65.35 | .484 |
| Flat short | 40.29 | .648 | .777 | .028 | 2.11 | .010 |
| Flat long | 37.08 | 2.033 | 1.056 | .074 | 17.56 | .427 |
| Flat return | 32.30 | 1.652 | .565 | .039 | 10.13 | .105 |

Balancing the worst cumulative sag is not equivalent to minimizing
an image norm. On long math the balanced cells reduce peak from
11.63 to 2.30 yet **increase** pixels over one code from 136 to
355. Matching the local first moment reduces the latter to zero
here. On short stripes the tilted answer has a lower peak than
156 points but changes 124 packed pixels versus one for the point
control. Repeated half-code ties make numerical peaks and count of
wrong bytes tell very different stories.

The long flat row uses 306,169 endpoint search comparisons, 98,208
nonlinear quadrature points and 66,865 constant-channel evaluations.
13 midpoints use 306,163 search comparisons and 74,880 scalar decodes;
156 use 3,673,944 comparisons and 898,560 scalar decodes. These are
work counts, not time. The experiment retains the original double
prefix in addition to two extended-precision prefixes for diagnostics,
208 bytes per interval here instead of 112. Just y112 of flat art
takes 895,440 bytes before scratch or directory. A full-view table
would require pricing its actual layout and hit rate. Peak process
RSS includes geometric compilation and reference evaluation.

Absolute moments can lose precision on short cells even with extended
prefixes: the maximum excursion of a tilted cell estimate beyond
[0,1] was 7.31×10⁻⁷ in linear units on flat short. The final sRGB
conversion clamps. Do not extrapolate to arbitrarily short legs,
different transfer functions, other speed laws, or a time-varying
plate. The earlier constant-speed result and this approximation
are different numerical experiments.

## Output

`double` measures N vs 2N. Other tuples compare to 2N: changed
packed pixels / pixels over one code / peak @ x. N is per moving
leg. `bounds` is the measured range excursion, not an error bound.

```text
ramp momentErr=6.20764e-14
study=stripe
input=254 joined=0 nonhorizontal=254 horizontal=254 endpoints=508 order=1956 vertexSort=5118 lookups=0 rational=0 liveRational=0 carriers=256 retainedB=16300 capacityB=20320
stripe y=0 pieces=254 path=short n=4096 size=256 legs=1 intervalB=52832 bounds=0 double=0/0/0.000118486@6 speed=256/256/60.0005@1 equal=125/0/0.505484@0 balanced=125/0/0.53772@255 tilted=124/0/0.0734481@255 mid13=253/130/11.1186@254 mid156=1/0/0.101315@255 balancedSearch=26287 powerPoints=109260 constants=0 toe=5316 midSearch=26241 midManySearch=314826
stripe y=0 pieces=254 path=long n=16320 size=256 legs=1 intervalB=52832 bounds=0 double=0/0/0.000353748@67 speed=253/251/52.9459@1 equal=254/253/8.05031@1 balanced=50/5/1.58276@6 tilted=13/0/0.259845@4 mid13=250/240/29.414@4 mid156=222/172/1.79315@255 balancedSearch=23443 powerPoints=100944 constants=0 toe=4743 midSearch=22158 midManySearch=265828
stripe y=0 pieces=254 path=reverse n=8128 size=256 legs=2 intervalB=52832 bounds=0 double=0/0/0.000578116@14 speed=255/253/20.0614@1 equal=123/3/1.17464@3 balanced=15/0/0.701781@9 tilted=97/0/0.0910943@2 mid13=254/252/27.8774@58 mid156=18/0/0.811429@25 balancedSearch=46482 powerPoints=201132 constants=0 toe=9369 midSearch=46534 midManySearch=558528
study=math
input=4835 joined=176 nonhorizontal=4659 horizontal=128 endpoints=9006 order=105799 vertexSort=134347 lookups=332 rational=160 liveRational=160 carriers=4695 retainedB=193860 capacityB=270248
math y=953 pieces=231 path=short n=4096 size=1920 legs=1 intervalB=48048 bounds=9.68989e-09 double=0/0/0.000129225@606 speed=194/188/63.2703@397 equal=37/5/1.39971@1137 balanced=63/16/1.69995@1161 tilted=1/0/0.0764679@421 mid13=85/40/14.1462@421 mid156=0/0/0.0681076@1716 balancedSearch=153336 powerPoints=32976 constants=55470 toe=480 midSearch=153329 midManySearch=1839860
math y=953 pieces=231 path=long n=16320 size=1920 legs=1 intervalB=48048 bounds=3.41094e-11 double=0/0/0.000362064@1094 speed=1252/1237/67.2302@401 equal=483/136/11.632@1137 balanced=753/355/2.29978@789 tilted=73/0/0.285262@1352 mid13=1236/1192/74.0454@1254 mid156=302/72/3.55992@540 balancedSearch=153308 powerPoints=33012 constants=55503 toe=492 midSearch=153327 midManySearch=1839922
math y=953 pieces=231 path=reverse n=8128 size=1920 legs=2 intervalB=48048 bounds=2.01543e-10 double=0/0/0.000127385@1137 speed=691/676/53.8997@1215 equal=239/56/5.59229@476 balanced=253/43/1.75773@819 tilted=23/0/0.192833@1756 mid13=649/608/65.3469@824 mid156=19/0/0.483778@1137 balancedSearch=306630 powerPoints=66276 constants=110994 toe=990 midSearch=306654 midManySearch=3679696
study=flat
input=657868 joined=275068 nonhorizontal=382800 horizontal=2843 endpoints=651076 order=17116610 vertexSort=14218605 lookups=243779 rational=95608 liveRational=41488 carriers=346462 retainedB=17093428 capacityB=29968896
flat y=112 pieces=4305 path=short n=4096 size=1920 legs=1 intervalB=895440 bounds=7.30273e-07 double=0/0/1.04961e-05@1788 speed=499/477/40.2887@824 equal=88/0/0.647939@823 balanced=155/0/0.777215@946 tilted=0/0/0.0275322@947 mid13=146/14/2.11402@947 mid156=0/0/0.00994954@1788 balancedSearch=306168 powerPoints=93576 constants=67224 toe=0 midSearch=306175 midManySearch=3673875
flat y=112 pieces=4305 path=long n=16320 size=1920 legs=1 intervalB=895440 bounds=2.70426e-09 double=0/0/6.31842e-06@1067 speed=1499/1489/37.0794@578 equal=424/25/2.0334@823 balanced=564/3/1.0564@1049 tilted=37/0/0.0743909@1324 mid13=1458/1340/17.5582@1398 mid156=171/0/0.427391@1062 balancedSearch=306169 powerPoints=98208 constants=66865 toe=0 midSearch=306163 midManySearch=3673944
flat y=112 pieces=4305 path=reverse n=8128 size=1920 legs=2 intervalB=895440 bounds=1.32595e-08 double=0/0/1.16646e-05@541 speed=1203/1152/32.2999@997 equal=246/3/1.65222@1002 balanced=273/0/0.564715@210 tilted=21/0/0.0386113@226 mid13=1118/887/10.1308@90 mid156=38/0/0.104611@438 balancedSearch=612334 powerPoints=199404 constants=133500 toe=0 midSearch=612353 midManySearch=7347968
peakKiB=212708
```
