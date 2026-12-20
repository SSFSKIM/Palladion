# How much of a moving classroom picture can an eraser edit reach?

Independent development origin, private 1920×1080 CPU study. Original
**[Japanese Classroom by NovaZeeke](http://www.blendswap.com/blends/view/75940)**,
[Mitsuba adaptation by Benedikt Bitterli](https://benedikt-bitterli.me/resources/),
[CC BY 3.0](https://creativecommons.org/licenses/by/3.0/). The modified
geometry (baked, rotated, rounded; normals, UVs and textures omitted,
flat substitutions), full credit, upstream licence and modification
notice stay together at
`01fd2283dc6a3cd4e1f4551232de73a8c041cbac:perf/c11/library/classroom/`.
Use that **local Git object**, not a fresh download. The private
[adapter](fixture.py) checks the decompressed JSON digest and writes
a temporary text stream in the same mesh and triangle order. No C11
changes. Keep the colour licence and notice with the AgX assets.

Compare a change of FoamEraser base colour only, all 79 opaque
double-sided meshes and two lights. No history, transparency,
textures, cast shadows, bounced light or post-process spreading.
Every one-step frame key changes between builds in the archived
`visibility.json`; no inference of visible work from that fact.

[room.h](room.h) uses the scene's smoothstep dolly, Rz(−5°)
Rx(90°−11°u), double world positions and float camera FOV and near
clip. One time unit is one frame at 30 Hz. As in
`cpp/eval/src/scene.cpp:2323` at the asset pin, take the full-frame
exposure, opening or eight equally weighted times f+j/8 (not the
earlier W-3d clock). Evaluate the analytic path in double. This is
not a replay of expression evaluation, snapshot narrowing, native
coverage, edge rules or half precision. The static [BVH](index.h)
changes no triangle order on ties: double-sided intersections, first
source face for an exact depth tie, axial depth in [.1f,1000].

## Continuous edit support before sampling

[Support](support.h) produces **two upper bounds** at f0 and the
early dolly f30–90. `footprint` is the swept eraser alone.
`possible` removes pixels for which nearer opaque coverage holds
on the whole square × shutter. Passing this second test does **not**
mean visible. Neither bound uses a sampled depth, object ID image,
reference, previous visibility or material value.

1. Parameterize the exposure by the monotone dolly progress u,
   not by time. For v=1−u, eye velocity is
   (5.1v⁴,9.65,.4+3v²(1−4u)); acceleration is
   (−20.4v³,0,−18+54u−36u²). Their norms are below 12 and 28.
   Each rotating camera axis has first and second derivative norms
   at most ω=11π/180 and ω². With each vertex within 200 m of
   the eye, a camera-space coordinate has second derivative bounded
   by 28+24ω+200ω² <50. Its departure from the endpoint chord
   is at most ε=50(Δu)²/8 plus 1e−9.
2. Projection at positive depth maps segments to segments. The
   chord approximation for a moving triangle is inside the convex
   hull of its six projected endpoints, an edge inside four.
   If z is the smallest endpoint depth, F the focal length and R
   the largest absolute projected endpoint offset from the principal
   point in either coordinate, the additional error per axis is
   ≤(F+R)ε/(z−ε). Add .004 px for snapping and arithmetic. Find
   each hull's actual row span using all chord intersections with
   the inflated strip, not just endpoints at that row. Union spans
   with integer differences. This includes the last eighth after
   the final sampled pose.
3. Query the BVH against the opening frustum of the enclosing rect
   only to **find blockers**. Dropping any blocker costs precision,
   never safety. Admit a blocker triangle only if every vertex
   throughout the shutter stays beyond near and strictly ahead of
   the most forward possible eraser depth. Zero-area opening
   triangles need not be used. Opaque coverage is two-sided.
4. Per mesh, orient each retained triangle positive at opening,
   freeze these directions and cancel exactly opposite edges by
   world endpoint coordinates. Rasterize **only uncancelled edges**
   as swept danger strips. Compute the remaining boundary's opening
   winding at centres by integer scanline events. Snapping to 1/256
   pixel moves each coordinate by ≤1/512, inside the danger padding.
   Snapped integer products fit signed 64-bit under the checked
   screen bound. A centre of nonzero winding outside the danger
   mask certifies the entire square: its winding cannot change
   anywhere on that connected square × shutter without a boundary
   passing through. Nonzero degree implies some triangle covers
   the point, even if the chain folds or an internal edge changes
   ownership. Closed triangles include shared boundaries by closure.
   Never subtract a danger pixel on the basis of this mesh; another
   independently certified mesh may still occlude it.

Charge the target hulls, BVH query, face selection, edge maps,
swept rows, winding and per-mesh scans over the edit rectangle.
Scratch payload excludes container nodes, stack and allocator
overhead. The static index build and world payload are shared.
This is neither a timing nor a guaranteed rendering speedup.

## Falsifiers and lighting

[Overview](audit.h) projects the original target triangles afresh
without the candidate mask, then casts whole-scene BVH rays at all
covered samples. Centre at opening, four standard lanes at U8, four
different offsets at interleaved times. Each field reports eraser-alone
sample count / winning sample count / distinct winning pixels.
`lower` unions witness pixels (geometric visibility, **not** changed
display codes); `upper` is possible. A positive ray missed by the
mask fails. Empty samples alone never certify absence. Reproduce
hidden, barely exposed and broadly exposed centre controls at
0/60/90 and print differences from archived float snapshot counts,
not a claim of bit equality. Repeated held frames 1–29 share f0.

[Motion](MOTION.md) checks both endpoints on the union of the two
**footprints**, not just survivors. Its independent projected
nearest-plane partition at eight and 192 times tests the bounds
and separates spatial error, shutter error and displayed edit
differences. [Light](light.h) checks the direct dielectric response
using target mass and integrated diffuse gain against fresh
reshading before and after film. No reuse of the final bytes alone.
The light bill uses strict positive area, motion support >1e−9.
Direct edit localization does not extend to changed opacity, geometry,
shadow or indirect transport, or a spatially coupled output transform.

## Reproduction

Coordinator only, serial guarded CPU lane. From the shared Git object
store, stage the following in **fresh private scratch**. ROOT is the
staged tree; PIN is this private joint commit. No code or data from
a working C11 checkout is used.

```sh
set -eu
p=docs/doperpowers/ledgers/2026-12-20-classroom
asset=perf/c11/library/classroom
colour=cpp/render/frame/colour
git archive "$PIN" "$p" "$colour" | tar -x -C "$ROOT"
git archive 01fd2283dc6a3cd4e1f4551232de73a8c041cbac "$asset" | tar -x -C "$ROOT"
```

From that staged root, TMPDIR fresh on the assigned host:

```sh
set -eu
p=docs/doperpowers/ledgers/2026-12-20-classroom
python3 -I "$p/fixture.py" perf/c11/library/classroom > "$TMPDIR/room.txt"
c++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off \
  "$p/study.cpp" -o "$TMPDIR/study"
"$TMPDIR/study" overview < "$TMPDIR/room.txt"
```

For a shorter guard use `overview 0 61`, then `overview 61 91`
(end exclusive). Take the earliest positive lower witness f across
the scout, not the largest observed edit. Check **f−1 → f** first;
if already seen on the hold, use the archived f59→60 checkpoint
instead. Identify any earlier nonempty upper bounds when interpreting
onset. This choice brackets sampled emergence, not necessarily first
continuous contact. If the preceding exposure already has positive
dense area, say so.

```sh
"$TMPDIR/study" pair "$F" 0 256 < "$TMPDIR/room.txt"
```

F is the **left** frame. Continue with disjoint START COUNT slices
in sorted x,y order to the printed population. COUNT is clipped at
the end and capped at 4096. Each slice redoes the same 400 pose
scans, so prefer fewer invocations within guard. Only pool complete
PASS slices; support bills and setup repeat, not additive. Report
unrun ranges. No native rate or whole-shot quality claim.

## Outcome: the first sampled reveal

[Linux CPU record](emergence.counts) at `c3b875fc5`. The original
per-axis guard rejected the floor (110.811314 m). Instead verify
world norm below 190 m; eye norm <10 m preserves the 200 m distance
premise. Same geometry; no triangle removed. The centre controls
at 0/60/90 matched the archived counts. The first centre hit was
frame 60; both temporal grids first hit at 59. Do not infer first
continuous contact: frame 36 and 43–57 still have nonempty possible
sets despite no ray witness.

Two complete pairs, 58→59 (938 squares) and 59→60 (905 squares).
They overlap; do not pool their common frame. Compare the original
eraser to its coral replacement after film and rounding.

| Frame | Swept | Possible after occlusion | U8 / M192 geometry | U8 / M192 changed pixels | Peak missed edit (levels) |
|---|---:|---:|---:|---:|---:|
| 58 | 889 | 0 | 0 / 0 | 0 / 0 | 0 |
| 59 | 869 | 33 | 17 / 28 | 17 / 23 | 4.552 |
| 60 | 872 | 290 | 215 / 276 | 215 / 255 | 6.447 |

At 59, eight of eleven missed geometric hits first appeared in the
reference after the last U8 instant. At 60 it was 45 of 61.
On the 28 and 276 target pairs, RMS error of the change in the
displayed edit was 2.493 and 3.490 levels, peak 6.043 and 12.284.
Keeping four spatial rays but using 192 midpoints lowered those
peaks to 1.789 and 3.045. The interleaved 96-point halves of the
reference differed by up to .397 and .790 levels in edit effect;
these are sensitivities. Test the phase of eight instants before
paying for many more rays.

At the same clock, the [two-sum relighting rule](RELIGHT.md)
matched fresh shading on all tested rounded pixels. The second
pair required 232 U8 updates (3,712 B of response coefficients,
excluding indices and original linear exposure). The misses above
are independent of material reuse. No device result is implied.
