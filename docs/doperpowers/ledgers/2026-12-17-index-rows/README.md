# A resident index template for changing expression surfaces

**Keep the dynamic vertex stream. Only replace the index source, and
only where the grid is provably regular at every step.** A whole-grid
template costs little at the current examples' sizes and keeps raw
primitive numbers. Row instancing is smaller, not automatically better.
Keep the current index pull as the whole-draw fallback, including where
a proof is absent, the residency request does not fit, or the native
index limit does not admit the template.

Private [CPU probe](rows.cpp) a8b918abb, not yet run.
From the root of an authorized Linux checkout:
`bash docs/doperpowers/ledgers/2026-12-17-index-rows/run.sh`.
No GPU timing, engine, package build, native parity or production edit.

## What needs proof

The D16 product is unchanged. [The index writer](../../../../shaders/expr/expr_interp.slang)
emits in row order, for each cell with origin a, b=a+1, c=a+u, d=c+1:
(a,b,d) and (a,d,c), swapping the last two corners of each if exactly
one domain is reversed. The orientation uses the **float job endpoints**,
not mesh mirroring or the sign of a Python double difference. If any
corner has flag bit 4, that triangle becomes (a,a,a). Other flags, normal
repairs and post-fixup seam copies do not alter I. Nor may a template
weld equal positions: its vertices are the actual post-seam A indices.

* An admitted **whole** template is exactly that finite-case index list,
  in a pinned 32-bit Index range with one instance. Keep the same draw
  record and bind A at the correct D16 step offset, including a single
  stored leaf step. Material, camera and entity do not enter this index
  pattern. A resident key needs format/version, u, v and winding, not
  frame or kernel identity. Grids of the same width and winding can also
  draw a prefix of a sufficiently tall template if that policy is made
  explicit. Empty grids have no records to draw.
* A **row** template has two rows of vertices and 6(u−1) indices,
  v−1 instances. A index = instance × u + vertex ID. Its key can omit
  v. An instance boundary prevents inter-row vertex reuse. Global
  triangle ordinal = instance × 2(u−1) + local primitive. The probe
  checks this formula and counts ordinals which would differ if local
  numbering restarted. A hardware primitive ID is not thereby proven
  global. D16 requires the IDs; unless reconstructed logical IDs are
  accepted, use the whole form. No change to draw ID or winding.
* Both require the **current** product as a whole vertex-stage read.
  Keep A/F/I/S, all original hashes, step multiplicity, evaluator choice
  and native retries. Only the input to fixed-function index fetch is
  resident. N2's pinned form at 55e3980c0 needs the pinned-index pass
  declaration and Index usage, and each index below the device limit,
  never 0xffffffff. Validate counts, byte ranges, instance offset and
  stream address arithmetic in wide integers before narrowing. Never
  bind the frame-local Records as a pin. A later dynamic Slot form
  would instead read I directly with a real dependency on its writer.

## Source-specific admission, not a sampled heuristic

This is a hand proof over the expression trees below. A future selector
must inspect the actual ordered expressions, operands, domains, leaf
values and evaluator semantics. Neither a filename nor a clean opening
F plane is a certificate. Require finite elementary functions on these
compact input ranges with the bounds below; if not established for the
selected numerical mode, decline before drawing. The standalone model
checks its own inputs under Linux libm, not the native fast intrinsics.
Do not infer finite **derivatives** from finite positions.

* [expr_surface](../../../../examples/expr_surface/scene.py): 63×95
  cells, 64×96 samples. Normalized u,v; 0 ≤ time ≤ 9 seconds. Radius
  ≤ 2.4, angle ≤ 2π. Allow |x|,|y| < 3, so q=x²+y² lies in [0,19]
  with ample rounding margin. sqrt(q+.25) has strictly positive input.
  The exponential sees [−5,0], the height cosine a bounded argument of
  magnitude < 40 and the amplitude is ≤ .75. No position singularity,
  including at radius zero. This covers every shutter time, not just
  the tested ones.
* [foundation_seams](../../../../examples/foundation_seams/scene.py):
  a 40×40 bowl, both coordinates within ±1.1, squared sum divided by
  2.5. Constant geometry, irrespective of fade and shot timing. Count
  the one distinct surface, not a guess at visible frame count.
* [vertex_form](../../../../examples/vertex_form/scene.py): **no
  KernelGeometry**. Its animated expression-points path is a 2D
  VMobject; no surface draw, no fallback-rate denominator.
* The reversed, open angular control uses a subset of the ripple domain.
  The hole control instead takes sqrt(q−.25 time); refuse the whole
  draw at all times without a proof. Also decline unknown expressions
  even if observed to be finite. The runner checks all three source
  blobs before compiling; the code models the formulas explicitly.

## Falsification and cost model

Compare the index of each corner to the current CPU I, not just the set
of triangles or the first step's validity. Identity of indices and step
base proves identity of the source tuple without changing any arithmetic.
Check the post-seam positions and normals, cell order and reconstructed
primitive ordinals. As in the [surface study](../2026-12-17-surface-factors/README.md),
the reporter uses a float dual model with shared fallback/seam logic.
Here the schedule is **full frame** (frame + s/8)/60, not the older
half shutter. At 60 Hz the frame's 11,760,000 Flicks divide by eight;
one-step openings are a subset. No replay of the packaged tapes.

Try all 512 patterns of bad positions on a 3×3 grid, both windings.
The directed-edge alternative uses each triangle as a cycle of +x, +y
and −diagonal edges. A bad origin emits its good neighbour or a common
point if both are bad. A dropped triangle has two identical vertices
but the three indices need not be the required (a,a,a). Reject it
**before** relying on hardware clipping of a degenerate.

An unconditional, exact template can use the *ordinal* in I as vertex
ID and merge the two anchors per cell. The response of each corner
as a function of all possible flag masks shows why it cannot generally
merge more: anchors are constant, every non-anchor can be its own
nominal vertex or its cell's anchor, and even the two d corners in one
cell depend on different third vertices. Distinct origins differ on
the all-invalid mask. This lower bound concerns a fixed indexed stream
with a single mapped source per ID and instance, not a dynamic Slot.
The ordinal form reads I in the shader **and** the resident index list.

Report independent 16/32/128-triangle batches, LRU32 and perfect
within-instance reuse, restarting at every instance. Each template
still fetches a logical 4 B index per corner. Each modeled invocation
reads a 24 B tuple; pull also reads 4 B of I. A dynamic indexed draw
would consume precisely I as its index list. Costs exclude GPU caches,
setup, pipeline variants and execution time.
