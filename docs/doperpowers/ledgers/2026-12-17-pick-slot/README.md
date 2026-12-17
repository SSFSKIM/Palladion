# What could replace one opening shadow view?

**Only consider retaining visibility when an already resolved 3D view
will be read again for picks.** Keep the winning *position in the
description*, never an entity answer. The 13-mesh case needs one
additional MiB or less per held opening at 1080p when packed. A camera
move invalidates it; even a second pick at the next frame gave 27,549
wrong answers if we ignored that. No evidence here of the frequency of
eligible hits or native speed. No store, shader, job or graph change.

The motivating case at fff70c1e1 is
`cpp/render/view3d/tests/record_test.cpp:294–359`, not a cold
IDs-only root. That trace publishes eight main views without IDs.
On the pick, all eight are Read, **one** opening view is produced
again for IDs. The trace injects reports, not pixels. Compare against
one fresh opening shadow, not eight. Keep the opening overlay and
composite, the current picture obligation and the full-sized terminal
readback. On a main production the [existing fold](../2026-12-17-pick-front/README.md)
already has the key: no second resolve is warranted.

## Price of a held opening

[Linux CPU run](observed.txt), [source](slot.cpp) at 2777b62cf:
`bash docs/doperpowers/ledgers/2026-12-17-pick-slot/run.sh` in an
assigned checkout. The same two-sided W-3d diagnostic as pick-front.
Rebuild geometry and all four sample folds twice at frame 51, once to
form the visibility plane during ordinary production and once as the
fresh shadow oracle with new labels. A third independent rebuild at 52
tests invalidation. No actual scene cache or driver.

| One opening | 320×180 | 1920×1080 |
|---|---:|---:|
| Retain direct 32-bit slots | 230,400 B | 8,294,400 B |
| Retain 4-bit slots | 28,800 B | 1,036,800 B |
| Additional packed tail ORs / words with multiple writers | 8,335 / 1,119 | 163,309 / 25,464 |
| Nonzero lookups in the current 52 B table | 33,923 | 1,224,485 |
| Fresh raw links / 32 B records | 186,355 / 5,963,360 B | 3,751,179 / 120,037,728 B |
| Fresh differing pixels / 64 B records | 21,401 / 1,369,664 B | 558,496 / 35,743,744 B |
| Fresh transparent sample folds | 197,269 | 7,099,638 |

* **Cold publication, even without a later pick:** for each eight
  horizontal pixels the shallow group would exchange up to eight
  32-bit codes, synchronize and write one word for 4-bit slots.
  Pad the row at right. Deferred fields start at zero. A tail owner
  in a later pass can OR its nonzero field into the initialized word
  **atomically**, not load/modify/store it privately. Each pixel
  has exactly one owner; all late fields are disjoint. At 1080p
  this means 259,200 initial words plus 163,309 updates. Charging
  4 B read and 4 B write per OR gives 2,343,272 logical bytes,
  excluding group scratch. There is no full-plane temporary. Compare
  direct independent u32 stores without that synchronization or
  contention (8,294,400 B, plus 653,236 B if placeholders are
  written for deferred pixels and later replaced). Direct is the
  simpler first device control. The buffer packing model does not
  assume a native 4-bit texture format.
* **Warm hit:** read one word per eight pixels with a cooperating
  consumer, or up to eight word loads per word for independent
  decoding. Make a fresh 8,294,400 B view ID plane; don't subtract
  that output or the current table lookups, also needed in a fresh
  shadow. The composite still consumes the plane and writes its own
  8,294,400 B ID readback. The potential saving is the shadow's
  rasterization, link construction, ordering and sample store. The
  155,781,472 B sum of link and sample records is only payload written
  by one fresh opening in this model, not peak allocation, transfer
  or physical traffic. Even the [linear selector](../2026-12-17-pick-front/observed.txt)
  would still need those 3,751,179 accepted links as input and a
  separate verdict.
* **Miss:** the old plane buys nothing. Charge admission and lifetime
  against other cache users. Ninety-six distinct such openings would
  occupy 99,532,800 B packed plus metadata before any alignment,
  eviction, publication staging or old/new overlap. A new view still
  needs its ordinary full resolve. A failed proof on a Read needs the
  stock shadow. If today's resolver never retains the relevant view,
  there is no opportunity in that route.

## Why rebinding works, and when it does not

At fff70c1e1 `shaders/view3d/resolve_store.slang:38–39` looks up
`entitySlot(front)` only after the complete visibility decision.
By `shaders/tier1/tier1_scene.slang:48–49` this is draw metadata
base + original sub-element. Store **that slot + 1**, or zero when
there was no winner. For M meshes and original card lengths L, mesh i
has slot i; card c, subdraw j has slot M + sum(L before c) + j.
`cpp/render/view3d/src/prepare.cpp:230–275,334–355,380–404` keeps an
entry even for a subdraw with no quad. The current entry is the
subdraw's entity if nonzero, else the card's. A zero *effective*
entry stays zero, never a request to see through to the runner-up.
The draw and per-card limits imply at most 65,535² slots, fitting
the one-based u32 encoding. Use 4/8/16/32 bits for at most
15/255/65,535/more slots. The boundary test covers nine sizes and
all 256 deferred masks including a partial group. It simulates ORs
serially, not device synchronization.

A native proof needs **both** of these, independent of a colour hit:

1. Identical visibility inputs and slot meaning, including ordered
   draw and card contents, original per-card counts and empty ordinals,
   current validated resources, transforms, camera, sampling, extent,
   pose index, material, depth arithmetic and implementation identity.
   One conservative source is exact matching of the validated view
   and scene descriptions excluding only entity fields, plus preset,
   device and producer provenance. See `cpp/scene/src/hashes.cpp:61–116`,
   `leaf4.cpp:66–103` and `description.cpp:193–220` (Direct card
   placement). The test's source record identifies an immutable
   generator, frame and dimensions, plus explicit layout and fixture
   revisions; it is **not** a proposed production key. A layout check
   alone cannot detect different visibility with identical counts.
2. A live, completely written plane from the same successful attempt,
   with a clean count witness and a new, valid admission decision.
   E.g. keep the 104 B successful report alongside provenance; on
   guarded success the six used counts are actual demand in words,
   not the caps (`cpp/gpu/include/palladion/gpu/gpu.h:947–959`).
   Check against the **current** shadow sizes, which may differ from
   the stored split (`cpp/graph/tests/instance_test.cpp:2358–2408`).
   The model tests lowered node, edge and occupied queue caps, a
   dropped hold, dirty evidence and table extent. It assumes exact
   input identity and a deterministically complete stream. Count
   checks do not prove byte or dispatch admission, ticket layout,
   retries, backend success or other frame verdicts. No ID may escape
   on a failed job. Defer to stock whenever unproved; cannot claim
   that removing the shadow also removes its reservation under the
   same failure contract.

With both conditions, the front key and its slot are unchanged and
the table lookup is made **now**. Every mesh code and current ID matched
fresh, both before and after applying the opening rule (nonzero current
overlay wins; zero selects view). Reusing the old ID instead would miss
1,224,485 pixels at 1080p, 1,113,160 even after masking. These are
deliberately changed synthetic labels, not a predicted edit rate.
In the card control, inserting an invisible earlier subdraw left the
winner key unchanged but the stale slot returned 82 instead of 691.
Changing the card boundary at equal total length also invalidated.
The effective zero and parent-fallback cases use supplied table values,
not the engine's card builder.

The binding contract still makes entity IDs frame-local, never a store
read (`docs/doperpowers/specs/2026-12-11-below-package-design.md:775`).
Treat any retained visibility data as a separate, independently proved
producer experiment; these counts grant no change to that contract.
