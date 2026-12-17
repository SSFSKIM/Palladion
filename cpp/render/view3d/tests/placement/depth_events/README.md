# Stationary outlines can change owner millions of times

**Do not cull a later opaque draw just because it is always behind
the real depth envelope.** It can own even the opening pick. There is
a way of counting its visible ticks without enumerating all the changes.
This is a per-ray geometry control, not a claim about shading reuse.

[Private CPU probe](main.cpp) at 1983d4eec. The frozen
[opaque pipeline](../../../src/view.cpp#L616) uses Depth32Float,
reversed Z and GreaterEqual. Here all the draws cover the same ray for
the entire shutter, and their sequence is fixed: later wins at equality.
We assume exact affine depth in [0.5,1) rounded **once** to nearest-even
binary32 at each integer tick. The rays, ramps and draw order are given.
No claim that the actual vertex transforms, interpolation, clipping,
depth writes or stored inputs of a package implement this arithmetic.
No native work or contract changes.

## What the replay says

[Raw results](results.txt). Compare every owner's count with direct
CPU float casts followed by GreaterEqual replay of the original stack.
Compute the opening pick separately on just the first tick, not from a
dominant owner or a shutter representative. All full shutter cases use
23,520,000 ticks at 30 fps. U8 and mid8 give counts out of eight at left
endpoints and midpoints, respectively.

- Two depth ramps exchange the front position around 76/256 frame,
  briefly exposing a third, constant depth. It owns 551,255 ticks.
  U8 and mid8 both miss it. The solver took 123 actor visits across
  21 temporal intervals. There was no screen-space motion.
- Parallel ramps advancing 1/16 ulp per tick, later always 1/4 ulp
  behind: **later wins the opening pick and 75% of exposure**. Both
  eight-pose schedules give it 100%. Despite 2,940,000 changes, the
  solver took one interval, six actor visits and 12 floor-sum iterations.
- Even a gap of exactly one ulp is unsafe. The two halfway cases on
  either side of an even integer round to it. Starting instead around
  an odd integer and advancing together, the later draw wins 735,000
  ticks (1/32 exposure). U8 gives zero, mid8 all eight. Using a
  non-strict one-ulp rejection would be wrong.
- Three almost parallel lines with different slopes: 44,032 changes,
  326 visits and 294 floor iterations. Two owners each get 32,768 ticks,
  neither seen by U8 or mid8. Another 4,096 generated stacks with mixed
  directions of relative motion and exact half ties match every owner
  count over 1,061,002 ticks. Not an exhaustive floating-point proof.

## Why the aggregate works

[Solver](solver.h). On an interval, choose the real winner at its
middle tick and compare its gap to every actor at both ends. Affinity
makes these gap bounds valid throughout. An earlier draw no nearer
than the pivot can be discarded (monotonic rounding and draw order);
a later draw must be **strictly more than one ulp** behind throughout
to use this rejection. A discarded actor cannot win even if the pivot
itself loses. If the pivot isn't a real maximum throughout, split and
retry the surviving set.

Walk survivors backwards in draw order, maintaining the maximum of
each suffix. If a single real maximizer cannot cover a suffix throughout
the interval, subdivide before emitting contributions. For global maximum
G and suffix maximum F, a winner from that suffix is equivalent to
round(F) = round(G), by monotonicity and the tie rule. Thus **differences
of consecutive suffix tie counts give each owner's mass**. Only changes
to the suffix maximum need to be processed. This is not an all-pairs
crossing list or an approximation by the real envelope.

Clip to integral ticks with G−F ≤ 1 ulp. The difference of rounded
depths there is 0 or 1, except 2 at the two half ties around an odd
integer. Subtract its sum from the tick count and add back those 2-gap
cases once. For either ramp, in units of 1/Q ulp (Q = 2²⁰), sum
floor((z+Q/2)/Q), subtracting one at z mod 2Q = Q/2 for ties-to-even.
Residue counts are differences of floors. These arithmetic-progression
sums use integer Euclidean reduction, reversing decreasing ramps first.
Depth units are 2⁻⁴⁴, allowing the independent binary32 reference to
start from exact doubles. One fixed binade, at most a quarter ulp per
tick, and the bounded shutter keep integer products in range.

## When it loses

Two 1,024-draw stress tests cover **32,768 ticks**, not full shutters.
A front layer over moving hidden layers takes 2,049 visits, with no
floor sums. A fan of competing lines has 1,013 visible owners; its
opening pick is draw 16 rather than real winner 0. It exhausted the
16,384-visit budget after 16,382 visits and 19,141 floor iterations.
No partial result escaped. A fresh reverse-time replay paid another
33,554,432 depth tests and matched forward replay exactly. This is a
deliberately costly correctness fallback, not a recommendation to replay
a full shutter tick by tick.

Visits charge candidate slots in the pivot, endpoint and suffix scans
(the suffix scan is charged up front even if it stops early). In addition
there is input validation, list storage per recursion level, interval
splitting, tie reduction, output accumulation and an independent opening
query. These counts are not timings. Fixed coverage and certified depth
functions are strong prerequisites. The histogram loses chronology:
it cannot by itself support changing light, an independently moving
overlay, transparent order, or time-dependent material response.

Reproduce on the admitted CPU lane from the checkout root:
`bash cpp/render/view3d/tests/placement/depth_events/run.sh build`,
then the same with `check` and `suite` separately.
