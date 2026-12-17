# Before the samples have lost a shutter event

**The useful upstream result is an interval of activity, not another
“may vary” bit.** In this restricted model even a small affine partition
can recover a fast out-and-back excursion missed by the regular grid.
A schedule that then merges poses by position alone can fail badly.

Private CPU experiment. No package opened, rebuilt or altered. The
separate actual closed-package witness is addaf9321, file
`cpp/scene/tests/shutter_probe.cpp`. This study models its Time,
Max and Abs arithmetic, **not** its serialized graph or raster. The
[transition study](../transitions/README.md) shows why only examining
the collapsed description cannot suffice.

## What was tested

- Full-frame shutter at 30 fps, 23,520,000 Flicks. Square spans −1 to +1
  in each axis, nine pixels/unit. Horizontal offset is the sum of three
  tents max(0,1−|7680·Time−centre|/3), with centres 328, 588 and 832.
  Evaluate coverage along an interior row; column 77 is centred at 1.5.
  In this row, analytic spatial coverage is an x-overlap length. Values
  below are **alpha**, not display codes.
- [Graph](graph.h): an independently constructed topological array
  corresponding to a small subset of the frozen
  [expression vocabulary](../../../../../ir/schema/expr.fbs). Time is
  absolute seconds. In the composed controls Param 0 denotes seconds
  since an ExprClip starting at this frame, consistent with
  [the evaluator](../../../../../eval/src/scene.cpp#L1439).
  Inputs are fixed per evaluation. No dynamic reads, loops, nonrigid
  deformation, perspective division, general tracks, or hidden producer
  integration claimed.
- Natural intervals propagate bounds in a forward pass. Even a graph
  containing time can be constant on the shutter after saturation. A
  non-singleton result is only a warning. Separately, propagate affine
  pieces over normalized shutter time. Merge the operands' partitions;
  add a crossing on each common span when Abs/Min/Max switches there.
  Add, subtract and multiply by a locally constant operand stay affine.
  Coalesce identical adjacent coefficients. This computes the real-valued
  model in doubles, **not** bit equivalence to the evaluator. Do not use
  coincident coefficients as a cache or hold certificate.
- The diagnostic refuses a product of two varying pieces, sine, coefficients
  over 1e9 and growth beyond 64 spans per node or 1,024 retained spans.
  No partial support escapes on refusal. These guardrails are not a
  floating-point stability proof. Unknown inputs need an independent
  method, not a silent assertion of a hold. `scratchB` counts completed
  span payloads, not allocation capacity, the unfinished refused node,
  node tables or the interval pass.

## Discovery and reconstruction are different costs

[Measurements](results.txt), e357109a7. In the 26-node square graph
the interval alone separates the quiet opening [0,0] from [0,1] in
each pulse frame. The affine pass makes 24–27 pair visits and retains
1,120–1,216 bytes of completed pieces on active frames. The output
is four intervals: hold, rise, fall, hold. For frame 0 it is one.
This work is in addition to obtaining the input graph and transforms.

- [Exact integral and direct checks](suite.h): clip each affine branch
  at pixel contacts and integrate the linear overlap between them. At
  column 77 this gives 3/256 on each excursion; U8 left gives 0, 0,
  1/8. Even with exact spatial coverage, across columns 56–87 the U8
  peaks are .02214, .02214 and .12370. One pose per hold and four
  midpoints per ramp (ten direct evaluations, rounded to actual ticks)
  brings each peak to .00131 or less. This is weighted quadrature, not
  the current equal-step representation.
- Move overlapping tents by changing a runtime input: a different phase
  turns a miss into an overestimate. With a shared trajectory subtracted
  from itself the natural interval stays [−2,2], but the partition shows
  cancellation. A six-stage iterated absolute fold produces 64 spans;
  all eight samples agree, yet peak alpha error reaches .94444. Four
  midpoints per moving span then cost 256 evaluations, still losing .05556.
  A seventh fold refuses. Independent pointwise graph evaluation at the
  recovered endpoints and 65,536 midpoints differed by <1e−8 position
  units; midpoint-integrated row alpha differed by <1e−5 in admitted
  cases. That is finite evidence, not verification of arbitrary graphs.

## A small pose budget under explicit geometric restrictions

[Shared spatial knots](budget.h). For this translating square every
column's exact coverage is piecewise linear in displacement, with knots
at integer pixel alignments and the extent endpoints. Integrate the
linear interpolation weights on those knots over every recovered span.
Two adjacent knot masses can be replaced with their sum at their
weighted mean location, exactly for all these columns simultaneously.
Use the first branch containing that position to recover a sample time.

- Frame 2 spans nine pixels. Ten knots yield five poses. Across 33
  columns the peak ideal discrepancy is <9e−14 and rounding sample
  times to the nearest Flick gives .00001093. Replacing analytic
  coverage by membership at the actual Tier 0 S1 x coordinates loses
  .00260. Keeping the two exact hold intervals outside the fit (seven
  evaluations total) brings that to .0000204. `grid64` is this idealized
  point-count test, not a Tier 0 shader or full strip rasterization.
- Explicit geometry control: in units of 1/768 of the shutter, the
  knot masses are 751 at zero (750 stationary), 2 at each of the eight
  interior knots, and 1 at the end. In order, use translations
  (2/6777, 5/18, 1/2, 13/18, 25/27) with weights (753, 4, 4, 4, 3)/768.
  The first inverse is at normalized time (76−3+3x)/256 in frame 2.
  For seven evaluations replace the first translation by 2/27 with
  weight 3/768 and retain both holds at zero (73/256 and 177/256).
  Exact agreement on mean coverage does not imply agreement on any
  nonlinear transform of that coverage.
- The same poses do not integrate a second square offset by half a
  pixel. Unioning the knot sets restores the continuous result, now
  with 19 knots and 10 poses, or 12 with separate holds. The pairing
  is constructive, not a proof that fewer poses are impossible.
- The lamp diagnostic is a separate time gate after normalized time
  76/256. Taking the first inverse can assign **all** merged hold mass
  to the wrong side, losing .703125 in weighted coverage. Even separate
  holds cannot recover the missing return-ramp correlation. This is
  not a proposal for an off-grid authoring event. The full joint state,
  not just the translation, determines what can be shared.

Reproduce from the checkout root on an admitted Linux CPU lane:
`bash cpp/render/view3d/tests/placement/motion_support/run.sh build`,
then the same command with `check`, `suite` and `budget` separately.
No production targets, timing measurements or precision guarantees.
