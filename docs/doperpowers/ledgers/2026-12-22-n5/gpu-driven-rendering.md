# N5: keep G2’s function, not its frame buffers

**Reasoned. Ship fresh work independently of reuse.** One `engine.overlay2d`
identity group, identical main/ids forms: admitted L4 work on GPU; Apple CPU
coverage → GPU split composite. Include exact CPU completion + upload for
unsupported or pathological work, never old Tier 0.

**Read.** Main `72d4d784f`, below-package §4.7 and §14 N5;
`graph/src/today.cpp:48–78,116–128` (paths relative to `cpp/`) makes one
node per distinct nonempty step. Preserve absent steps and ordered weights
downstream. Spike paths relative to `spikes/tier0n/`: G2 `5bbf22547`,
CPUX `b29b4bc16`. Follow `g2/src/model.{h,cpp}` and the **seven** stages
in `g2/src/g2.cpp:421–477`, not the six-pass shorthand.

## 1. Lowering and price

**Reasoned**, from `g2/shaders/g2_{geom,fine}.slang`. Nonregional
`graph::Executable`, shape-only Fragment. Pin resident geometry per
recording; Stream paints, index maps and constants. Push ≤128 B, addresses
from declared uses. One use/slot/pass, union stages, ReadWrite for updates.
No ordering between dispatches inside a pass (`gpu.h:69–76`).

| Compute template | Frame-local flow |
|---|---|
| P0 draws | Write draw bounds/counts (DX); stripe zeros across path-tile (PT) count/delta capacity and tile counts. Cut on maximum extent, guard each domain. |
| P1 prep | Scan DX to verb/PT/row bases; initialize status, totals and arguments. Check PT/row fit before P2. |
| P2 count | Verb ranges: flatten, clip, snap, atomic integer incidence counts and backdrop deltas. |
| P3 rows | Complete draw rows: prefix winding, classify, increment tile counts. Reset delta to placement cursor. Replace subgroup allocator with row-relative PT segment bases and one total per draw-row. |
| P4 scan | Prefix tile counts and row totals → entry offsets and segment row bases. Reset tile cursors; report both demands before P5. |
| P5 place | Row workers scatter entries; verb workers repeat P2 arithmetic, place incidences at row base + PT base + atomic cursor. Check slice and global bounds; no concurrent base fixup. |
| P6 fine | 256 lanes/tile. Recover row base via DX and tile y. Rank, cut, classify complexity, cover, composite. Write every pixel including background and requested ids. Fuse only with identical intermediate rounding. |

**Reasoned.** Bound P1/P4 single groups or use separate block scan, totals
and add passes. Separate args slot (Compute write → Indirect read), one
triple per bounded slice, or direct padded slices. Respect device and tuning
group limits; guard pushed range before data access, uniformly across
barriers. Never truncate. Split composite: two tile-cut templates in
`Fragment::complements` for all outputs. S owns simple and empty pixels,
C32 compacts complex pixels; disjoint stores, same validated records.
Pad zero work axes unless complemented. Absent overlay needs no producer.

**Measured in spike, not retimed.** L4 1080p, `results/tier0n-g2-timed-l4-g10-2104Z.jsonl`,
plain g2 medians: W-math 0.3335 ms (fine 0.1296), empty 0.0874 (six dispatches: no draws).
**Reasoned estimate:** ordinary unpinned path adds **zero compute dispatches**
on nonempty work if P0 includes the clears and P4 scans row totals too; budget one final
report copy if not writing a dedicated final Readback directly. Standalone
clears instead cost two Fill passes with separate packed PT counters and
tile counts. Gross clear writes = 8 × PT capacity + 4 × tiles; remove P6's
tile reset and two words/edged PT, keep P3/P4 intra-attempt resets. At
1,416 PT and 8,160 tiles: 43,968 B at fit versus 556,928 B with the spike's
65,536 PT floor. Don't inherit that floor. For admitted u32 offsets, budget
12 B/row (write, scan read/write), 4 B/verb for row origin, 4 B/incidence
for row base and 12 B/entry for DX lookup and base: ~42,732 B extra at
241 rows, 2,218 verbs, 6,122 incidences, 540 entries. Medians are scale
inputs, not a single frame. Excludes spill traffic, additional scan levels,
removed atomics and cache effects. For a known empty step, fill from background directly; do not add a clear dispatch. Pinning on GPU separately costs a
size pass (global cut, touches, complexity and chunk lengths), prefix and
placement in P6: **+2** minimum, ≥12 B/tile size/offset traffic plus a
second list/geometry walk and the records. Prefer CPU pins first. No ms
prediction; a second fine walk or large cold clears could erase the benefit.

## 2. Capacity, cuts and failure

**Read.** See `graph/include/palladion/graph/exec.h:232–286,340–409,437–544`,
`instance.h:56–102`, `registry.h:172–196`, `render/view3d/src/view.cpp:332–358`.
Apple default 8 ms, hard 25 ms; Vulkan default no time bound. Finest unit
over target is reported; over hard is DispatchBound, **not** a retry.

**Reasoned.** Count CPU-known extents exactly; use checked 64-bit sums/products
before narrowing, including workgroup padding, winding and per-draw collision
bounds. Prove atomic ranges **before** P2 (or take CPU); a wrapped count cannot size a retry. Preserve model grid band and curve guards. Size PT, row bases,
incidences, entries and optional kept words by separate capacity roles.
Use per-class nonzero provisional Cost terms for scans, curve expansion,
incidences, rank comparisons, edges, mask and fragment work. Price the
maximum indirect extent and worst tile, not mean density. Cut P6 and both
compositors on whole tiles (finest one); chunk begin offsets the tile ID.
P2/P5 need a bound even for **one** curve. Admit doubtful cases to CPU.

**Reasoned deep route.** 512 is local staging, not a refusal. For a deep
tile, sort its entire entry range by unique draw ordinal (bounded segmented
radix, not per-page sorts), reduce the last legal opaque solid across all
pages, then mark pixels touched by two different surviving edged ranks
across all pages before evaluating even the first. Preserve global ranks.
Stream in paint order. A cut **inside** a tile requires a separate
continuation form: e.g. size an ordered Axis::Tile repetition per rank page
over a batch of deep tiles. Separate classification and playback
repetition runs by a non-repeating finalization pass (consecutive like axes repeat together). Carry first-touch/cx, then exact simple accumulator or all six
ordered fragment masks and fixed colours (including merge state), four
float transmittances and requested pick state across passes. No page
means, composited page colours or per-page opaque cuts. Finish once. A
single huge entry still needs bounded segment reduction or CPU. First ship
the CPU route for deep work, including kept readers; do not run the spike's
quadratic sort or truncate `compose_begin` there.

**Reasoned retry.** Start fresh on every execution, step and retry, including
poisoned/recycled slots. Count/scan gives slices, not arbitrary bump grants;
P5 cursors permute already owned records. If a future pass really bumps,
declare `PassEncoder::bump` before dispatch, RW header and max request in
words, pushed indirect maxThreads. Unguarded needs whole header Fill/Copy
in this recording, no carry and capacity + Σ(threads × maxRequest) < 2³²;
guarded needs capacity + 2²⁴ × maxRequest < 2³² (so not a tile-sized
allocation). On refusal no write, no further request to that pool in this
pass; add remaining demand once for Exact, otherwise LowerBound. Judge
`BumpCounterWords::overflowed/demand` by form, never poll in shader
(`cpp/gpu/include/palladion/gpu/gpu.h:1252–1319,1343–1356`).

**Reasoned.** Gate downstream on prior-pass status, independently bound every
loop, copy final status into a segment-local judged Readback. Pure judge
reports valid demands only (never downstream guesses from partial input).
Use max demand per role (kind/member/preset); retry overrides history. Grow or partition on whole tiles via L7, replay the same work with identical global coordinates and backdrop prefixes. Reject before publication or
handoff; keep verdict with last producing segment. Carry whole unaffected
products only. Budget Wait means whenRoom(ticket), OwnEvent its named release, Never no blind retry. Invalid input and unmeetable demand are terminal.

## 3. Kept join and requests to e4

**Reasoned, agreed KC v2.** Version the private store and reject v1. Empty
tile has no record. Nonempty tile, u32 words (+4 B on plain tiles):

1. Full post-cut count n, then flags (bit 0 has intrinsic complexity block,
   bit 1 extensions; others zero). Bit 0 for ≥2 edged entries or inherited
   complexity. If present, eight words, bit 16y+x in raster order.
2. n entries in paint order: bits 0–29 display-list index including hidden
   ordinals, 31 edged, 30 opaque cut-eligible solid. Thus ≤2³⁰ list positions
   per target, not a 16-bit count. If bit 1, n references in rank order:
   zero ordinary, else one plus index in canonical target descriptor table
   (clip/group kind, child/clip binding and keys).
3. Eight offsets per edged rank (row pairs in order); zero absent, else two row words
   (full low 16, touched high 16) then raster payload per touch: simple
   coverage bits 0–16 and four point bits 17–20, complex mask low/high.
   Group extension rows full/touch only, no draw payload. Compare expanded
   16 rows then payload per edged entry, zero padding, never physical
   offsets. Page large streams with checked wide logical bases and u32
   page-local word offsets; no address-space wrap. Update model, CPUX
   emit, validators, rank-copy and **all** readers together.

**Reasoned.** Promotion is separate: on first demand for a child tile,
generate masks for *all* its intrinsically simple touched pixels (one touched
rank each); no flat-scene allocation. Per-tile u32 offset (zero absent),
eight presence words then low/high masks in pixel order: 32+8m B plus
offset. Key by intrinsic child coverage, never parent demand. Clip taps
consume masks; effective complexity is transient. A parent edge can replace
analytic area by a sampled mask and cause flicker; measure that transition
separately (render-research). Don't infer masks from area.

**Read → proposed changes** (no new GPU allocator):

* **Private store.** GPU already has immutable Complete Products, bindings
  and budgets (`gpu.h:653–694,1207–1228`); graph SlotRef names only
  Own/Input/Output and record-time pin is for resident inputs. Add optional
  implementation-private derived read/produce bindings resolved at instance
  time, with split metadata, budget, dependency and verdict lifetime like
  existing products. Deduplicate identical reads; publish every component
  together. No GPU allocator or public port change. Name one completed
  reference, copy hits into any new pin, never chain; on miss run fresh.
  Guard by version, grid, extent, tolerance and sample pattern. For moves
  compare 128-bit same-position coverage keys (post-cut ranks, fill, backdrop,
  snapped segments and child dependencies), remap to current paints/ids; retain the recompute-and-compare mode.
  For no-front-pass reuse require complete valid records, geometry/order,
  shows, count, transforms, paths, rules and solid opacity match; otherwise
  rebuild. Without binding: **ship fresh**, CPU Stream join and split
  composite, no cross-frame GPU pin.
* **Stream sizing.** CPUX `cpux/src/cpux.cpp:1216–1277` knows bytes only
  after building coverage. `graph/src/instance.cpp:3510–3549` gives CPU
  callbacks fixed spans, no resize verdict; a retry cannot rewrite a key at
  another length. Allow a budgeted per-miss worker preparation result
  (exact lengths + immutable handle) before reservation, consumed by sizes
  and CPU write, retained through retry, released on settlement/cancellation. No
  GPU Stream change. Without it count/build in advance in frame data and
  copy once (charge eager hits and host memory), or count and rebuild.
* **Choice.** Loop uses FirstChooser; Chooser sees names, not values;
  fusion can supersede picks (`render/loop/src/engine.cpp:1489,1563`,
  `graph/src/instance.cpp:954–997,1257–1276`). Give the loop a per-attempt
  preflight choice with node context and chain veto. Before recording,
  bound overlaps by draw tile boxes and worst per-entry work; choose CPU
  when unsafe, including full CPU completion if split composite exceeds
  bounds. Until then select conservatively frame-wide, unfused, via an
  attempt-local chooser. If GPU discovers an inadmissible extent, retire
  the rejected attempt and instantiate fresh on CPU with new stream keys
  or a fresh frame, not an in-place member swap. This restart needs loop
  wiring; without it require a proven preflight ceiling. Same group, current
  inputs and canonical comparison, never relax arithmetic on retry.
* **Capabilities.** Vulkan enables shaderInt64 but subgroupSize alone
  doesn't certify consecutive lanes, operations, 1024 threads or shared
  memory (`gpu/vulkan/device_vk.cpp:162,190–191`, `device_class.h`).
  Expose missing limits/operations for Need checks; qualify lane mapping
  or use portable scans/CPU. Mark every member and fusion module
  `NO_CONTRACT` (`gpu.h:1090–1107`, `graph/src/registry.cpp:251–278`).
  Extended ops aren't covered. Keep strict host FP, model corrected
  division/sqrt, signed input denormal flush and direction-only |x|<2⁻¹⁰⁰
  zero. No unsupported mutation-safe claim for GPU-generated addresses.

**Unsettled.** No new runs. Compare canonical records, output and ids
across model/CPUX/Metal/Vulkan under poison, retries, step/list cuts,
511/512/513 and 65,535/65,536 draws, cross-page touch/cut/fragment overflow,
stale pins and denormals. Retake W-math empty/full and heavy frames including
host prep. Change allocation or deep route if it wins at those same bytes.
