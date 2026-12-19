# Static transparency under moving opaque depth

**Reuse the raster fragment before the moving depth test. Kill replay
of the opening survivors and don't regenerate the entire swept region.**
For the fixed-camera Movers subset the strongest existing control is
already a real pre-depth capture, not eight full rasters. The narrower
opportunity is to test opaque admission once outside the **opaque**
sweep, keeping the raw capture inside. It cannot plausibly pay for a
second opaque raster just to save links. No such reuse credit for the
ordinary W-3d orbit.

Source audit against 60a36a37b and arithmetic on archived receipts.
No new execution, timing, throughput or native correctness claim.

## The work already avoided

At `b891c133a:cpp/render/view3d/tests/pixels.cpp:114–131,1660–1710`
Movers holds the opening camera and **all card planes**, removes the
screen overlay and leaves four mesh motions live. The opaque sphere
moves; so do the translucent torus, saddle and band. The height field,
translucent sphere, dish and two coplanar panes plus glyphs are fixed.
At 60a36a37b see `perf/tools/w3d/src/w3d.cpp:241–295,357–433`.
The five mesh draws alone save 7 × 654,656 = 4,582,592 triangle
submissions. The archived total including glyphs is 4,583,180.
Native indexing can cut vertex invocations on either side, but still
submits those triangles and generates their fragments on each pose.
[Deferred gaps](2026-12-17-moving-frontier/README.md) already assumed
static lists and studied when to **resolve**; those counts include
opaque samples and are not fragment allocations.

From `008888e9c:docs/doperpowers/ledgers/2026-12-15-c12-device-reuse.md`
(0eca4ec40, 53dedbb0b, 17a5f148c), fitted 320×180 f17 U8, one success.
F=fresh allocations, S=raw static capture once, M=sum of moving links.

| Executor | F | S | M | F−S−M | 8S−(F−M) |
|---|---:|---:|---:|---:|---:|
| L4 | 1,393,723 | 104,183 | 600,386 | 689,154 | 40,127 |
| Metal | 1,393,716 | 104,182 | 600,387 | 689,147 | 40,127 |
| Software Vulkan | 1,393,721 | 104,183 | 600,383 | 689,155 | 40,126 |

The last column is **extra logical link occurrences fed to the paired
resolver**, not additional allocations, assuming identical mover
admission. On L4 22,052,928 B of link writes disappear, but 8S+M
still enter list routing. The eight head/count seeds copy 3,686,400 B
(payload; read and write) instead of clearing. Static coverage needs
current opaque tests. Metal tail tickets rose 67,755 → 69,998. Compare
against fresh with the same short-tail optimization, not the weaker
serial network (15cdc5015, 008888e9c). No sort credit for fewer writes.

**Capacity limit on any static-only prune.** Storing each stationary
fragment at most once with its original key, plane, colour and mask
requires ≥ceil((F−M)/8) records, even if a perfect oracle rejects
everything permanently hidden. L4: ≥99,168, so ≤5,015 removable,
≤160,480 B raw. Even ideal removal cannot offset the +322,048 B
fitted reservation by link payload alone. The live peak still includes
75,269 dynamic links alongside the fixed pool vs 174,387 fresh.
Alignment, part rounding, admission, history and retries are separate.

## Regeneration has very little room

Independent model `6249d2ae5:cpp/render/view3d/tests/shutter/gloss/`,
`reuse.h:27–42,74–86,106–116`, `variants.h:29–63` and `reuse.txt`,
pin=1 wall=0. Mesh only, face/pixel masks from ray intersections,
nonzero lane weights, not hardware links. One diagnostic per stress
setting; don't add them. Consider generating a prefiltered record once
outside a conservative change region and **fresh every pose inside**.

| f17 | Raw static | Never live | Absent at opening, later live | Mask changes | Live occurrences |
|---|---:|---:|---:|---:|---:|
| 320×180, all pixels | 103,288 | 4,485 | 468 | 1,038 | 786,275 |
| 1920×1080, one pixel per 6×6 | 58,290 | 2,453 | 252 | 622 | 444,330 |

Subtract never-live and mask-changing records from raw. That leaves A
constant nonempty masks. Their 8A contributions leave B occurrences
on changed records. The ideal spatial regeneration bill is **A+B+7J**
for J constant-live records caught inside the region. This even gives
free discovery and no output for all rejected invocations.

* Full preview: A=97,765, B=4,155. Minimum 101,920. Just **196**
  constant-live records inside flip the total above raw capture.
* Sampled 1080p: A=55,215, B=2,610. Minimum 57,825. **67** such
  records flip it on the sample. No extrapolation to the full image.

These are stop thresholds, not measured J. Even ideal classification
saves only 1,368 or 465 records over capturing raw once. In return,
fresh scissored raster still pays setup (including outside triangles
unless binned), clipping, derivatives and coverage each view. Repeating
static admission in compute instead can avoid repeated raster but
needs explicit queue, address, counter and replay costs. Regeneration
can still be necessary **for capacity**, notably a hidden 4097th link.

## The safe cut, and what makes it fail

At 60a36a37b, `shaders/tier1/tier1_build.slang:7–28`,
`tier1_abuf.slang:20–41,56–70`, `tier1_card_build.slang:9–33`:

* Preserve the original four raw coverage bits, centre depth and two
  slopes, draw/sub-element, and premultiplied half words. Capture
  after raster ownership and face culling, before rejecting against
  changing opacity. Current direct shading uses raster varyings and
  front face, **not** the surviving mask, so can shade once even when
  hidden. Keep card map, plane and rounded layer-kept rule. Eligibility
  requires identical geometry, viewport, sample pattern, transforms,
  face rules, shading inputs, light, camera, exposure and numbering at
  **every** pose (`b891c133a:cpp/render/view3d/src/static.h`). No
  dependency on dynamic shadows. On the normal orbit even an unchanged
  model has changing projection and eye vector.
* Preserve the original interpolation site. Derive the plane from
  clip varyings and derivatives before divergent flow. Metal gates
  writes by first **raw** covered sample; Vulkan is pixel-rate.
  Moving the gate to the first survivor or rerasterizing as a cropped
  viewport can change interpolation. Even the gloss model had 3 / 93
  static records with multiple *nonempty* masks. A centroid-of-live
  shading rule would need a new proof. And identical shader expressions
  are insufficient proof of identical depth bits across stages:
  [the contraction counterexample](2026-12-17-link-words/README.md)
  changes a tie. Require parity with both build admission and resolve
  ordering, not merely a matching final depth range.
* For each covered lane use current reversed sample depth and accept
  iff opaque absent, nearer, or equal with later draw. Example: a
  stationary fragment at .5, draw 6, raw 0011. On lane 0, opaque
  (.5,7) → (.5,5) exposes the fragment at **unchanged depth**.
  Lane 1 stays visible. An opening-only mask loses lane 0 and can
  leave a wrong contribution even if the link survived. A fully
  hidden link needs its original words too. Merge live movers with
  these survivors in descending (depth,key,BA,RG), suppress equal
  (depth,key) only after lane admission; keep current opaque endpoint
  and opening sample-zero pick. Never cache a blended prefix across
  an interleaving mover (`tier1_list.slang:11–26`).
* `b891c133a:shaders/view3d/bind.py:95–118,142–153` and
  `resolve.slang:34–54` do raw capture with tagged links and retest
  both paths. Preserve granted counts on short capture. Incomplete
  attempts cannot expose picks or colour. The measured short capture
  cost two full trials. If raw paired depth exceeds the walk bound,
  discard and run normal fresh once; fresh failure still stands.

## Narrower predicate for that one moving sphere

If opening opaque is already available to capture, use the ordinary
accepted masks **outside** a conservative all-pose opaque-mover box;
inside retain raw and do the paired test. A moving translucent draw
does not change opaque admission. Outside, the opaque winning draw and
depth cannot change; sorted merge and tie handling are still needed.
A still tighter per-lane rule keeps opening survivors **or** raw lanes
whose opening opaque winner moves. Losing to a fixed winner is forever
fatal, since that same winner remains a candidate. A lane behind an
opening mover that leaves must test even against a later *fixed*
winner. This rule needs winner classification and may retest everywhere.

For scale, bound the sphere analytically in the pinned opening camera
at f17. Put a=60.5°, t=(17+k/16)/60, k=0…7, r=2.6 cos(πt−a),
q=2.6 sin(πt−a), z=.9+.3 sin(2πt), L=√60.25. Camera right, down and
forward coordinates of the centre are

    q, (2r−7.5(z−1.2))/L, (7.5(7.5−r)+2(3.2−z))/L.

Over these times they lie in [−.435,−.365], [.65,.69], [5.26,5.31].
Expand each by .31 for radius .3 plus model slack. With focal length
height/(2 tan 20°), pad 3 px and round outward to 8 px. The 320×180
box [112,168) × [96,144) is 2,688 pixels (4.67%); 1080p gives
[728,952) × [624,848), 50,176 (2.42%). This is a geometric model,
not a measured native bound. Use prepared guarded bounds or revert to
raw on uncertainty. A pixel percentage is **not** a link percentage.

The archived capture has **no opaque input** (`b891c133a:cpp/render/view3d/src/view.cpp:492–520`).
Moving the opening opaque pass ahead needs a real dependency, retention
of its attachments through first use, an extra mask test per exterior
static fragment and branching. A packed four-u16 box costs 8 bytes
once (or 256 B for a separate aligned slot), plus accesses; do not
assume spare push space. The paired path still imports every head and
count. **Keep raw capture as integration candidate with exact-depth and
admission prerequisites.** Don't add that dependency for the link
ceiling above. The other cost to isolate is the dense list directory,
not another approximation to the sphere.
