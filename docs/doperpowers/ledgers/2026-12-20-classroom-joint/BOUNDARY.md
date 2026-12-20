# Carry transmission boundaries into visible-face shading

Private CPU experiment with NovaZeeke's Japanese Classroom via
Benedikt Bitterli (CC BY 3.0). Retain the full staged geometry,
adaptation and licence notice and AgX assets with their notice.
No changes to native rendering, stock transfer, settings or I4.

The [full-field study](FIELD.md) found that conditioning on a single
effective line, with an independent whole-area fallback, still
missed some rounded base-image jumps. Using the oracle's complete
transmitted moments to move a centroid removed those misses. This
[driver](boundary.cpp) tests whether an **actual consumer** can do
it with a packet of directed edges and the visible polygons from its
own geometric search. The reference never chooses a shade, a face,
a repair, a centroid or a fallback.

## Which steps change?

Replay the same two selected history sets, the same Classroom poses
and the original packed overlay records. The [reader](film.h)
validates the complete stratified sample before selection. The
receiver's standard hint is still a pixel-local half-plane for
Line and a constant clear plane for everything else. Only the
producer handles Screen cells, apart from the independent audit.

A **hard step** has Complex or Uncertain geometry with a positive
field and a nonopaque packed state. The producer sends one fresh
packet for every such step. This includes packed-clear steps and
uncertainty about *reduction* when the full field is known. Missing
fields and zero fields with visible packed backdrop invalidate
the affected endpoint and any jump using it. Never substitute
a whole distribution in the reference to make these cases pass.
A packed opaque pose still matters to run closure.

| Choice | Visibility and repairs |
|---|---|
| reduced | Prior 96-row bands, whole-face moments except on Line |
| guarded | Ranked discovery and decoded edges. At a hard step use signed integration unless a single owner is proved; then keep its whole centroid |
| all | Same discovery and packet. Integrate every hard step, including a single owner's square |
| low / high | Independent projected partition and full transmission cells, parent / subdivided quadrature |

[Ranked visibility](polygons.h) walks all requested nonopaque sites
once per pose and retains positive owner pieces at hard steps, sky
included. Compare the proof flag and ordered whole/side moments
bitwise with the banded search, not just the resulting pictures.
A proof concerns ownership only. It does not establish that light
is constant on the face. The guarded strategy still pays for
packets and polygons on proved sites; only integration and shading
choices change. An inconclusive proof is not a mixed-owner label.

The [signed integral](INTEGRAL.md) intersects origin fans with
visible pieces, combining first moments per source triangle
before shading. No nearest-hit query at a potentially occluded
centroid. A hard request must yield positive finite transmitted mass
including sky. Both directed and decoded controls exercise winding;
a shared coordinate origin does not authorize treating every fan
as positive. Compare **normalized** summed absolute errors by face
for mass and both first moments against the [full reference](FIELDREF.md).
The driver also reports relative error in the unscaled total Z for
this raw-T wire. Only relative owner fractions affect the picture.

## What to count

Each candidate pays the same opening picks and original Screen
record transfer, including maximal consecutive runs. One independent
colour-shade bill per path. The banded baseline is not added to
either packet alternative. For either of those, count one
`boundaryWire`, one adapter discovery including its ranked span
processing and polygon work, its own `boundaryPaid`, `light`,
`fanIntegral` and `inkRuns`. Integrator retries are already in its
counts. Projection, polygon replay checks, oracle quadratures and
backwards batch reducer are controls. Geometry and shading bills
include work on subsequently excluded endpoints; run counts refer
only to comparable pictures.

The wire is **additional** to packed state, Line hints, routing
and addresses. Compare `wire_B` only to the corresponding raw hard
field geometry, not a current production wire. `peakDecodedBytes`
is per pose including the vector directory, hard bitmap and decoded
edge capacities. This sender still constructs a full arrangement
first. Neither a smaller packet nor fewer intersections proves lower
render time.

[Scores](boundaryscore.h) retain the previous signed jump and
rounding rules. `hardJump` contains any transported step at either
endpoint. `mixedHardJump` requires that **same pose** have multiple
reference owners above the diagnostic 1e−9 whole-area threshold.
`guardedJump` requires a signed solve by the guarded path, not a
proof win. `uncertainJump` precedes `complexJump` for direct
comparison to the previous groups. Witness flags are hard, guarded
repair, reference mixed, legacy certificate and uncertainty per
endpoint. Each method prints rounded base / coral image jumps.
Do not attribute an eraser response to a shot where it is absent.

## Reproduction

Overlay the driver and headers from `2ba32e21f` on `13ec7a1f8`
and add `perf/c11/pq_incremental/n1/wire.h` from `ea51e31f1`.
Use [field staging](FIELD.md) with this wire, existing
`perf/pq_shot/transmission.h`, and the joint directory. Build
`boundary.cpp` instead of `field.cpp` with the same C++20 flags
on the guarded CPU host with binary128 arithmetic. One film file
argument and the converted classroom stream on stdin per pair.
Keep all output through `PASS boundary`, including numerical
retries, exclusions and nonphysical residue diagnostics.
