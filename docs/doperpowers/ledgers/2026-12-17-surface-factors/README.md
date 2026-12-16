# Do the invariant part of a moving surface once per grid point

**Try two shutter steps per evaluation job before publishing another
resident product.** This is an arithmetic opportunity, not a proposed
change to tomorrow's calibration. Even allowing the control to share
everything depending only on the axis or the time, the ripple still
repeats a joint grid basis for every step. Keeping 12 floats across
steps removes that repetition without changing the order of any dual
expression. But one thread per point for eight steps reduces this
grid to only 96 groups of 64: reduced parallelism, live ranges and
chunk price may matter more than the saved operations.

[Measured work and checks](observed.txt) at 35ccd185a, private CPU only.
Five batches each of eight poses. Counts are function evaluations in the
model, not shader instruction counts; root counts exclude normalization.
No timing or product speed ratio.

| ripple, 64×96 | jobs | expression roots | exponentials | sin/cos pairs |
|---|---:|---:|---:|---:|
| independent points | 245,760 | 245,760 | 245,760 | 491,520 |
| axis and time tables | 245,760 | 245,760 | 245,760 | 246,240 |
| two-step groups | 122,880 | 122,880 | 122,880 | 246,240 |
| eight-step groups | 30,720 | 30,720 | 30,720 | 246,240 |
| retained basis + eight | 30,720 | 6,144 | 6,144 | 245,856 |

Every arm evaluated 245,760 varying tails and wrote the same 12,627,360
logical bytes across four regions. Fallback normals at 3,840 pole
samples. All 40 poses closed the angular seam. An algebraic shortcut
replacing x²+y² by r² instead changed **59,602 position triples and
154,632 normal triples** after fix-up, without a single bad position.
Even for a surface of revolution, the radius cannot replace the actual
computation under the same key.

The retained arm publishes 294,912 B on the cold batch and reads
1,179,648 B over the next four. The cold producer also consumes its
result directly. In comparison, one ripple's axis and time tables here
have 64×12 + 96×24 + 8×36 = 3,360 B of payload. The axis arm fetches
one 36-byte radius/angle pair per point-job (8,847,360 B vs 1,105,920 B
with eight-step grouping); each arm with a time table requests its
time scalars per varying tail. No cache, broadcast or compiler elimination
assumption. No scratch is saved in the ABI output, and no backend memory
expense is measured.

**Failures a selector must handle.** A 73×59 reversed radial grid and
partial angular range had zero V closures, with 2,360 fallback normals.
Replace the root's input by q−.25t on an 85×53 grid: 51,463 nonfinite
positions, 100,984 dropped triangles and **1,144** changes of triangle
validity versus the opening step within those batches. Exp calls still
fall 180,200 → 22,525 for groups of eight; all 180,200 time-dependent
roots remain. When angle varies as a+t r the grouped arm declines,
so **zero** basis savings and no publication. Regional equality held
in all cases other than the intentional radial shortcut.

## Exactness in this experiment

[One CPU translation unit](factor.cpp) and the [postpass model](finish.h).
Reproduce from a Linux CPU checkout, when assigned:
`bash docs/doperpowers/ledgers/2026-12-17-surface-factors/run.sh`.
The formula and 64×96 sample counts are from examples/expr_surface/scene.py:
r=2.4u, a=2πv, x=r cos a, y=r sin a, q=x²+y²,
z=.75 min(t/2,1) exp(−q/4) cos(3 sqrt(q+.25)−2.4t).
Evaluate in float32 with (value,du,dv) duals, including zero-tangent
guards. Use five sampled frames 0,63,120,140,480 at
(frame+.5 step/8)/60 seconds. This is not a replay of actual compiler
output or leaves extracted from a package. CPU libm with contraction
disabled, not the Metal fast functions, SPIR-V or shader register use.
The uniform-only subexpressions have been simplified to their scalar
forms in **all** arms.

The point control evaluates the whole expression independently. The
stronger fresh axis arm calculates radial and trigonometric factors
once per distinct axis coordinate and hoists time-only scalars once per
step. They feed each sample through the same ordered arithmetic. With
time grouping, keep just a cut of four duals x, y, exp(−q/4) and
3 sqrt(q+.25) across consecutive steps at one (u,v). A new time must
still compute its z, tangents, normal, flags and geometry; no reuse of an
earlier surface's samples. In the hole variant q replaces the last dual:
a time-dependent square root cannot be lifted. In the twist variant
change angle to a+t r, so the joint UV basis depends on time; decline
the grouping before trying to publish. These cuts are specialized by
hand, not a general compiler. A valid generalization uses dependency
sets including leaves, loop states and both derivative channels. It
never infers invariance from two equal observed outputs.

Compare A (positions and normals, all float bits), F (flags), I (all
six indices per cell), S (seam decision words) over every step. As in
the production form there is no separate B derivative output. The model
shares the finishing routine: flagged poles recompute normals from
neighbouring positions; out-of-domain positions drop incident triangles
to degenerate triples; parity reverses winding; the seam test copies
positions, not normals, after fallback. A CPU check of these logical
regions is not D19 conformance. It says nothing about native scheduling,
cache admission, actual GPU time, shading or output codes.

## Integration constraints

The region sizes and writes remain. However the one-thread/one-(sample,
step) dispatch and timed unit price of C12 D17/D21 cannot simply be reused:
one job now produces multiple steps, which can lower occupancy or exceed
a dispatch bound. Keep a fresh scalar-step fallback and price each actual
batch width. Any resident intermediate would need its own versioned
identity including evaluator semantics, ordered expression, constants,
grid coordinate bits and the actual leaves it depends on. This checker
uses one immutable case per cache, no eviction or device publishing.
An ordered consumer still needs all steps' indices even if the base
position is stationary. A graph Records index source is not a resident
mesh pin. Nothing here changes the active calibration or any render key.
