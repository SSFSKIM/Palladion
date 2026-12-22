# N5: keep the area colour when 3D appears

**Recommendation (reasoned).** Emit today's 16-byte Y5 for mixed frames.
Defer four point colours; don't make them the default or add a shipping
switch in N5. Keep the exact four opacity tests. For the first package
through the new loop, start with **Classroom → RGBA8 readback → FFV1**.
That tests real 3D and delivery without waiting for the new 2D renderer.

Scope: code at `72d4d784f` (2026-12-22), plus the named local branches.
No builds, device runs or new measurements in this note. **Read** means
source or plan inspection; **derived** means hand arithmetic.

## What actually meets the scene

**Read.** [Root I4](../../specs/2026-12-05-palladion-design.md#i4-2d-in-3d-colour-resolve-and-transparency)
and [the composite](../../../../shaders/regions/compose.slang#L59)
do not pair a different 2D colour with each backdrop. Y5
(`motion.overlay.v1`) is eight halves: premultiplied encoded area RGB,
area alpha, then four point alphas. At a Y10 edge, normalize the four
transmissions (equal quarters if all zero) and use those weights on the
**backdrop** O, W and S. Equal samples need only the summary. Pool those
contributions across a maximal run of equal raw Y5 words, tone-map the
weighted scene mean once, then put the area paint over the encoded
backdrop and decode to display-linear before shutter averaging. The first
step's nonzero overlay ID wins, otherwise the view ID. No colour estimate
chooses the pick. This is Screen, not a depth-tested card.

**Read.** [Spike A §§13, 16–22](../2026-12-10-archrev-tier0-native-findings.md#19-how-the-rest-of-2d-rides-on-g2-3d-and-the-compositor-reasoned-not-built)
and `spike/tier0-native-g2` at `5bbf22547` (`spikes/tier0n/notes/g2.md`,
`g2/src/model.h`, `model.cpp:872–904,1051–1088`), CPU executor
`spike/tier0-native-cpux` at `b29b4bc16` (`cpux/src/cpux.cpp:973,1418`):
the kept simple coverage word already has four membership bits, and the
complex mask contains those positions. Ordered paint can therefore produce
four colours without another geometry pass. The 64 points estimate 2D
coverage; they are **not** 64 independent post-view composites. The model
writes background-completed RGBA8 and point alpha, not a ready-made Y5.
N5 must expose the pre-background fixed-point result, round Y5 at the
existing half boundary and compare kept/fresh and CPU/GPU forms there.
The wider mixed product in §19 was proposed, not measured.

**Derived.** Point colour matters where *which* ink sits on *which*
3D detail changes: e.g. abutting contrasting translucent paints on a
moving bright silhouette. With equal alpha, swapping the paints can
leave both area colour and all four point alphas unchanged. A per-lane
encoded over followed by nonlinear decode can distinguish that swap.
Just averaging the four colours in encoded space before the same over
does not restore that correlation. Conversely, even over uniform black,
a white opaque half-pixel with two covered lanes gives stock
round(255 × ½) = 128, versus round(255 × sRGB(½)) = 188 if each lane is
composited and decoded first. A narrow stroke with nonzero analytic area
but no covered lane vanishes in a point-only replacement. A uniform
half-opacity white fill stays 128 in both. These are constructed cases,
not observations of a shipped scene.

**Derived.** Dense writes for eight distinct steps, decimal MB, no IDs,
padding, reads, backdrop or scratch. Four RGBA16F points already include
their alphas. Keeping the area half4 as well needs 40 B if repacked;
keeping Y5 intact beside the new record costs 48 B.

| Pixels | Y5 16 B | Replace 32 B | Repack 40 B | Sidecar 48 B |
|---|---:|---:|---:|---:|
| 1920×1080 | 265.42 | 530.84 | 663.55 | 796.26 |
| 3840×2160 | 1,061.68 | 2,123.37 | 2,654.21 | 3,185.05 |

**Reasoned.** One complete reread doubles these traffic figures. They
are not live capacity: a streamed slot can be recycled, and a held
overlay may be produced once. Four extra paint accumulators, wider run
comparison/state and possibly more run breaks and view transforms are
also unpriced. A new product needs a matching reader and preset/key,
not an interchangeable faster form. Reconsider a selectable experiment
only after a real moving mixed edge shows objectionable colour error
against a higher-sample reference. Compare it also on thin text, an
unchanged overlay as 3D appears, and moving highlights across a shutter;
measure both devices. Changing the area/point rule requires the owner's
I4 decision. No evidence here calls for changing G2's grid or masks.

## What blocks the first encoded 3D shot

**Read.** [Classroom](../../../../perf/c11/library/classroom/scene.py)
uses indexed surfaces, lights and a moving camera; no Screen layer,
card or kernel mesh. N1's `scene::OpenedScene::open_file` and
`scene::Worker::describe(frame, steps)` exist. N3
[`build_today`](../../../../cpp/graph/src/today.cpp#L101) already omits
empty overlays and wires view, composite and output roots. The advisor's
N4 parts 1–2 supply real `view3d` and `regions` on main. The
[device example](../../../../cpp/render/view3d/tests/pixels.cpp#L762)
uses fixture registrations, local capacity choices and its own submissions;
it is not loop delivery. The [loop plan](../../plans/2026-12-14-p1-c12-n4-frame-loop.md#progress)
separates the hardware fixture, real jobs and hardware encoders.

**Read: missing links and holders.** Branches below identify work,
not claims of landing. E4 holds the N3 and N4 implementation branches
listed here; C12's coordinator holds integration and hardware evidence.

| Link | What exists and what is still owed |
|---|---|
| Output and ownership | N3 declares the three kinds on main; N4 loop #625, `c12/n4-output-kinds` at `4dc3b8d80`, adds their forms and GPU writers. N2's readback hold exists (#408), but [N3 keeps every root](../../../../cpp/graph/src/instance.cpp#L2960). A kept slot cannot be held. N3 #633 `c12/n3-readback-root` at `679c4a19c` must permit a fresh readback root with its last write in the last segment, including retries. |
| Delivery and pressure | N4 loop #626 `c12/n4-sinks` (read at `9c858a453`) adds hold handling and the raw and FFV1 sinks. Its `sinks_test.cpp:1042` still disables the real output-root case pending N3. Enable and prove it, not a surrogate buffer. The loop lane owns M1 device evidence and M2 admission, uploads, reader handoff and pressure/retry work (`c12/n4-s3-steps` and `-core`); the N2 form-2 → N3 prepare → loop Yield work is separate from the normal readback path. |
| Package and residency | N4 loop M3: no production package `JobSource` or concrete device `ResidentStore` found on main or the sinks/steps heads. Bridge N1's pinned description and resource lookup to graph, canonical shape, keys, plan and range needs. Main's [store contract](../../../../cpp/render/loop/include/palladion/render/loop/residency.h#L75) and `view3d::acquire_mesh` exist. `c12/n4-resident-usage` changes the key, not the store. The single-client `view3d/tests/store.h` is not scheduler admission, upload trust or eviction. |
| Real producer context | N4 loop owns wiring to the advisor's [FrameContext](../../../../cpp/render/regions/include/palladion/render/regions/context.h) and WorkerScope/Lease (#393). [Engine](../../../../cpp/render/loop/include/palladion/render/loop/engine.h#L69) still uses stand-ins, also on sinks. Supply real view FrameData and pass the CompositeFrame base pointer through retries, lease worker scratch around preparation, and collect counts. No neighbouring frame needed for this shot. |
| Product route | N4 loop M3 owns [daemon jobs](../../../../cpp/daemon/jobs/src/jobs.cpp#L787): today encode still constructs the old delegate and RHI sink. M3 selects one device/path per daemon, handles job, cache, output namespace and ordered delivery. M4 owns VideoToolbox/NVENC rings and hardware checks, not needed for FFV1. |

**Reasoned shortest test order.** Stack readback-root, #625 and sinks;
exercise the real output hold. Use the loop lane's context and residency
interfaces, not a second scheduler. In a test process open a built
Classroom package, describe moving positions with one worker per thread,
register and warm view, composite and output implementations, lower a
single RGBA8 root (no cache or IDs), admit the mesh ranges once through
the loop and submit to `createLoopReadbackSink`. Drain and decode FFV1;
compare frame count, extent and ordered bytes with raw graph delivery,
repeat with different in-flight limits and attribute differences against
legacy. This is a proposed integration witness, **not** M3 cutover or a
verified run. The loop lane retains the production store and engine context wiring; the proposed first-shot branch is `c12/n4-first-3d` (package source plus a test-only preloaded store).

**Read: wider scope.** A mixed shot adds E4's `c12/n4-2d-boundary`
(Y5 producer). The supported `foundation_seams` and `expr_surface` also
need E4's expression node (`c12/n4-2d-m3-form-c`), N3 graph wiring
and the advisor's view list-port consumption: [prepare.cpp](../../../../cpp/render/view3d/src/prepare.cpp#L395)
still rejects KernelGeometry. The card witness in #612 is separate.
Neither N5 nor a hardware encoder unblocks these ports.
