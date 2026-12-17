# Does the output stage prevent shutter-step recycling?

**A joined regional byte output prevents recycling. Not every sink joins.**
At `cb00d6d9f`, the first non-surface regional reader of the picture
can put the motion composite in a two-stage run. That alone disqualifies
both otherwise eligible step groups. Adding other readers, making the run
a single band or turning off fusion does not remove this test. A surface
alone or IDs alone does not create the join. A hardware encode *with an
actual RGBA cache write* can create it.

This is source analysis. All paths and lines below refer to the private
graph pin `cb00d6d9f` unless specified; use `git show <pin>:<path>`.
No renderer, benchmark or native run. The logical output kinds are
registered, but I found no production implementations of those terminal
kinds in that tree, `eeb47719f` or the loop snapshot `92f3ffaaf`.
Without a member, lowering refuses (cpp/graph/src/plan.cpp:936–955).
The N4 S16 row-cut implementations below are **planned**, not current
daemon behaviour. The shipped legacy encode sinks do not exercise this
graph. Don't infer a deployed regression or savings from this table.

## Which combinations

Consider a fresh multi-step picture, no carries, private Keep inputs,
no fusion, ordinary typed graph from cpp/graph/src/today.cpp:48–149.
Assume the composite and byte outputs have all-regional resolved groups,
unpartitioned products and the default positive band budget. R = RGBA8
readback, N = NV12 readback, S = a true encoder surface. A cache-write
root adds R if missing. IDs may accompany any row without adding a
main-picture reader. This is **exposure to the multi-stage veto**, not a
sufficient condition for successful recycling when unexposed.

| requested outputs | no cache write | also write cache |
|---|---|---|
| none, including IDs-only pick | no | yes, R |
| S | no | yes, R |
| R, R+S | yes, R | yes, same R |
| N, N+S | yes, N | yes, N before cache-only R |
| R+N, R+N+S | yes, one eligible byte child | yes, same set |

* Output and cache roots on R share an identical node and picture
  edge (graph.cpp:588–613,637–660; tests/types_test.cpp:515–524).
  T8 also prevents simply feeding another output node from R
  (graph.cpp:522–529). A cache hit that doesn't execute
  this composite is outside the table. Price the *actual* store decision:
  N4's `auto` without a cost row does not store and encode additionally
  requires `cache_write`, default off (N4 loop plan at `eeb47719f`,
  S15/S16 and lines 269–276; cpp/daemon/jobs/schema/jobs.fbs:272).
* Canonical postorder visits the picture then roots sorted by kind,
  shape-reach hash when needed, then node (plan.cpp:424–450,514–518).
  Output precedes CacheWrite, which precedes Ids (graph.h:95).
  Thus N as an output beats R added only for caching; S is skipped.
  When both byte kinds are explicit outputs, inspect the canonical
  order rather than assuming enum or request order. Only **one** joins;
  this isn't a run of composite plus every sink.
* S is excluded by `Form::surface`, not its name (exec.h:93,
  plan.cpp:699–711). Its own dispatch may still be cut. Any future
  non-surface proxy or separate pre-surface reader needs a fresh analysis.
  N is logically a per-pixel output on the same raster even though its
  chroma is subsampled. An implementation with its own cut axis rather
  than regional membership does **not** qualify. With mixed groups, skip
  such children and take the first qualifying one.

## Why the veto is real

1. The current motion implementation is regional, writes an RGBA32F
   main picture at the last step and optionally IDs at the first
   (cpp/render/regions/src/composite.cpp:43–85,278–314). Its incoming
   ports are lists, so neither 3D nor overlay extends a run into it.
   Each terminal reads the picture through one ordinary, same-raster,
   non-list port. Registering RGBA as Readback is not a run barrier.
2. N3 builds runs only for nonzero `band_bytes`, default 4 MiB Apple,
   16 MiB Vulkan (cpp/graph/src/registry.cpp:360–367,
   plan.cpp:1211). Eligibility requires **every** member of the resolved
   group on this class to be regional. The run builder takes the first
   qualifying unclaimed reader. The single-read restriction at
   plan.cpp:750 is on `run.order`, not `run.nodes` (:743–778).
   Fan-out blocks eliding the picture by fusion (:1052–1058) but
   does not stop regional traversal. The terminal has no other input
   through which the chain could re-enter.
3. The frame unit starts at the picture and non-ID roots
   (instance.cpp:1381–1423). Picture and outputs have frame-local
   reuse; ordinary Keep does not separate them. A run is taken for
   at least two consecutive regional works with one piece per written
   component; previous output local, not read from elsewhere, carried
   or elided (:1439–1515). A non-orderable block can be dropped
   (:2156–2164); the simple fan-out has no outside return edge.
   If the planned child is split or missing here, the instance does
   not search other branches for a new continuation.
4. `recycle_groups` tests the **reader work** for membership in a
   run of more than one work (:1892–1894), not for multiple bands.
   Even a one-band two-stage run declines. In a real multi-band run,
   the emitted order visits all composite step templates for band 0
   before reaching step 0's band 1 (:2095–2155). The previous step's
   storage cannot be discarded after just the first band. A single
   stage, in contrast, can be transposed to step-major order (:1926,
   :2152). The decline is intentional and has an existing generic
   three-stage control (cpp/graph/tests/recycle_test.cpp:1343–1370).
   The effect is separate from any producer `whole_pieces` decline
   at :1884, and `stream_steps` order preference at :2350 is too late.
5. A taken fused reader has a separate veto (:1887), but N4's planned
   pointwise composite-to-output form is limited to **one step**
   (loop plan:269–270, plan.cpp:972–976,1065–1070). That case has no
   eight distinct step products to reclaim. Don't attribute the U8
   issue to fusion. A repeated input hash, a shared store answer, a
   carried product, incompatible descriptors or a shadow read can
   independently remove eligibility. Groups are per reader and list
   port; one repeated overlay need not disqualify the view.

## Priority check and decision

**First test 3840×2160, eight distinct shutter inputs per port, a
regional RGBA byte sink, no IDs.** Use the same Keep and declared
recycling settings on both sides. Compare default against
`band_bytes=0` while keeping `dispatch_ns`, capacities and the
producer cuts fixed. Then add R as a cache root to an S-only control;
it isolates the risk for an otherwise zero-copy master. Check an
explicit R + cache pair still has one R work. Read the actual
`Plan::runs`, final `Unit::runs`, `recycling.groups/views/declined`,
physical component slots, per-kind reservation and frame charge, on
fresh and failed/retried attempts. Verify outputs unchanged. Avoid
`timed`: this pin refuses a plan with marked recyclable products
(instance.cpp:453). Hold policy and admission matter even when no
encode time changes.

Why new evidence is needed:

* The private f17 trace (cpp/render/frame/tests/shutter_trace.h:64–116,
  143–157) has IDs but **no output or cache write**. Its recyclable
  overlay is a fixture; the view explicitly opts in rather than using
  the Stored default. For eight distinct 16 B/px overlays its asserted
  raw scratch difference is 7 × 3840 × 2160 × 16 = 928,972,800 B
  before allocation classes. It also checks five vs forty scene slots.
  That's the **scale at risk**, not a measurement with the new terminal.
* cpp/render/view3d/tests/pixels.cpp:167–213,911 uses a nonregional
  capture with its own `CutAxis{"rows", ...}`; naming that axis rows
  is not `exec.regional`. In contrast, the regions test
  cpp/render/regions/tests/composite_gpu_test.cpp:59,125–167,238–246 expects
  composite plus regional capture when banded, but uses fixture
  producers and a 16 B/px capture, not terminal RGBA8. The CPU
  composite dispatch fixture disables scratch reuse
  (composite_test.cpp:333). Neither establishes the combined outcome.

**Do not disable the dispatch bound.** With `band_bytes=0`, time-cut
regional works still form single-stage runs (instance.cpp:776–823).
At this pin, the last Apple composite pass with changing overlays
charges 6,500,000 ps fixed + 3,150 ps/texel. At 3840 wide the default
8 ms bound holds 660 rows but not 661, hence four bands for 2160 rows
even with the join disabled. This is the cost rule, not device time.
The tuning changes the plan; ClassPreset tuning is non-semantic
(cpp/ir/schema/preset.fbs:93).

If the isolated control restores recycling and admission, compare a
targeted break before terminal output rather than banning banding
everywhere. Another existing control is nonregional output with an
explicit bounded cut axis. If neither group would recycle anyway or
the chosen output already cuts independently, there is no such saving;
preserve locality. Re-evaluate if late retries re-emitting the steps
outweigh the memory win. This is a proposed comparison, not a change
to the plan, keys, API or lowering.

### Check the NV12 cut itself

The byte-rule cap is floor(band_bytes / sum of written row sizes),
further limited by each stage's time cut (instance.cpp:1447–1460,
1517–1549). Assuming 4K, no IDs, tight whole products, the picture
plus R is 76,800 B/row: 54 rows Apple or 218 Vulkan before time
cuts. With N instead it's 67,200 B/row: **62 or 249 rows**. The
latter first band ends at exclusive y=249. The pair (248,249)
straddles it. Even a size giving even bands by the byte rule can be
cut to an odd count by the time rule. Adding IDs changes row bytes
again.

The output kind currently has no declared reach (today.cpp:80–87,
graph.cpp:492). Regional reads are bounded by the rectangle plus
reach (exec.h:613–625; instance.cpp:2110–2143). A joined output
cannot simply consume the next row not yet produced. Prove complete
2×2 ownership and input availability or use explicit row-pair cuts
over a complete picture. This is a requirement for a future regional
NV12 implementation, **not** evidence that current native output
misses a row.
