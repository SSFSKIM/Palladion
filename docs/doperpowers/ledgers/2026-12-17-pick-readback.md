# Bounded entity reads: the ninth and 257th points

Private CPU model of **legacy** `FrameRenderer::read_entities` at
`a1486a92d`. Synthetic IDs, no device, no timing, no change to picks,
commands, renderer or API. Start with the ID plane already produced
and still owned by the finished output. The full plane (4N bytes
per slot), rendering, retries, refusal checks, colour target, and
job metadata lookup are **not** savings.

Do not transfer these numbers to C12. At `fff70c1e1`
`cpp/render/regions/src/composite.cpp:276–283` already gives the IDs
component Readback memory. `shaders/regions/compose.slang:148–154`
writes the opening overlay ID or, when zero, the view ID *before*
the held return. `cpp/graph/tests/instance_test.cpp:2664` checks the
picture with only an IDs root. Adding a sparse copy there doesn't
remove the full write or skip the picture. The planned loop's baseline is
CPU lookup: N4 S2/R1 takes a hold during the last-writing segment's
hook, not a variable-size gather in a constant-work callback. The
whole physical chunk remains charged until the last hold drops. Use
bytes only after the final verdict (gpu.h:1218–1239); copying selected
IDs after that can shorten hold lifetime, not shrink that hold.
This describes intended use, not verified graph/hold compatibility.

## What to take forward

**For legacy, try a single exact hull first when positions cluster.**
Keep the existing tiny destination separate. Price splitting against
that hull including clear, not just against a full plane. For a sparse
but widely scattered request, compare direct gather without a sort.
Keep dense as a serious competitor when much of the plane is requested.
For C12 compare against direct CPU lookup on the accepted root, not
against adding the legacy readback. No host-specific crossover or
default is established here.

Private code `6977503c3`, run with only the accompanying prose added
at `ba7ab27c7`. [Raw counters](2026-12-17-pick-readback.txt). First
attempt at `a6822d31b` passed the partition controls then hit a harness
assertion: a negative case reused the previous invocation's counter
as a destination offset. The corrected run uses a local cursor, resets
per-call counters, retains the readback and explicitly retests that case.
15,360 partition checks passed against a separate dynamic program
(all nonempty subsets of ten indices, each cap up to unique count,
three penalties, duplicate and rotated input). All 28 case/cap pairs
matched direct indexing in each applicable arm. Grid proved 14,
declined 14; 16 warm calls and all failure controls passed.

Cold copied bytes, λ=0. K is a command cap, not a device measurement.
Each multi-span entry **also clears** the same number of bytes. Direct
adds an index upload of copied bytes + 4, a dispatch and a compact
device buffer. All rows except the last two use a 1920×1080 plane.

| request | stock | spans | copies | direct |
|---|---:|---:|---:|---:|
| 9 consecutive, K=8 | 8,294,400 | 36 | 1 | 36 |
| 257 consecutive, K=256 | 8,294,400 | 1,028 | 1 | 1,028 |
| 9 worst spaced, K=8 | 8,294,400 | 1,036,828 | 8 | 36 |
| 257 worst spaced, K=256 | 8,294,400 | 33,420 | 256 | 1,028 |
| 4,096 entries, three distinct, either | 8,294,400 | 12 | 3 | 16,384 |
| 96×64 box, K=8 | 8,294,400 | 433,152 | 8 | 24,576 |
| same box, K=256 | 8,294,400 | 24,576 | 64 | 24,576 |
| random 4,096, K=8 | 8,294,400 | 8,183,040 | 8 | 16,384 |
| same random, K=256 | 8,294,400 | 6,339,012 | 256 | 16,384 |
| reverse stride 17 on 331×197, K=8 | 260,828 | 260,336 | 8 | 15,344 |
| same stride, K=256 | 260,828 | 244,464 | 256 | 15,344 |

* Input order matters to CPU work even for identical pixels. The
  ordered box needed no sort. Shuffled, it cost 96,033 comparisons
  and another 24,576 B of ordinal scratch. Grid required just 20 B
  of upload for the ordered box and the reverse sweep but declined
  the shuffle. The regular nearly full case on 331×197 is a warning:
  252,412 B back + 252,416 B direct upload exceeds dense, even before
  device work. Grid proves this pattern too, but saves only 8,416 B
  of readback at the cost of 493 groups and 63,133 discovery visits.
* Unique gather cut 4,096 repetitions of three points to 16 B up and
  12 B back, paying 40,394 comparisons and 32,772 B CPU scratch. On
  the random input it saved only 8 B each way over direct for 58,851
  comparisons. These are individual experiments; selecting an arm
  after first sorting or probing a pattern must charge that work too.
* Retention can erase a win. After the random K=8 batch, nine adjacent
  points copied 36 B but cleared and mapped **8,183,040 B** on a
  grow-only span destination. Replacing buffers above twice the need
  reduced this to a 36 B map, no clear, but cost two more allocations
  over random → nine → four → random. Four points still mapped the
  separate 32 B stock buffer. Held bytes count both destinations,
  not allocator granularity, pending frees or the input plane.

## What actually crosses

[Job](../../../cpp/daemon/jobs/src/jobs.cpp#L1191) validates pairs,
bounds x and y separately and flattens into n u64 indices. Frame-local
entities do not come from a cached colour. The returned n u32s must
preserve order, duplicates and zero; the job builds one provenance
answer per occurrence. Empty points are legal at the renderer with
IDs, not at the CLI. Even an empty renderer read first requires IDs.
No query reorders a job's frames.

[Stock](../../../cpp/render/frame/src/frame.cpp#L805) chooses n single
word copies only for n ≤ K **and** n < N. K = 8 on Metal, 256 otherwise.
It clears its dedicated point destination first (4 × K bytes);
otherwise it copies the whole plane. Larger retained buffers are
cleared before partial overwrite. The cap is on ID copies, not counting
that clear. Each invocation has one blocking submit/wait and one map
on success (none for empty or invalid input). The mapped buffer's size
is not another transfer:
[Metal](../../../cpp/rhi/src/metal/device_mtl.mm#L1073) returns contents,
[Vulkan](../../../cpp/rhi/src/vulkan/device_vk.cpp#L913) a mapped pointer.
Stock point and dense buffers can coexist until renderer destruction.

## Exact alternatives

* **Spans.** Sort the caller ordinals by index, skipping the sort for
  ascending or descending input. Collapse adjacent equals in the scan.
  Start with the smallest enclosing interval. Keep the K−1 largest
  positive gaps with a bounded heap; split there, concatenate in order
  and scatter to the original positions, subtracting preceding holes.
  Splits can only save unrequested interior words: every cover can be
  made disjoint and trimmed to requested endpoints. Thus these are
  minimum words for this many ordered copies, not minimum runtime.
  Charging λ extra words per copy just excludes gaps ≤ λ before
  taking the top set. The λ=256 row is illustrative, not calibrated.
  This objective excludes clear, sync, sort and retained memory.
* With K+1 distinct indices even the **worst** minimum is at most
  K+1 + floor((N−K−1)/K) words: one of K intervening gaps is no
  larger than their mean. Equally spaced endpoints attain it. This
  sharply bounds the cliff but doesn't generalize to a widely
  scattered batch of thousands.
* **Direct / unique.** Upload a u32 count and either the indices in
  caller order or sorted unique indices. Model a 128-thread gather
  from entity storage into a private compact buffer, then one copy
  to readback. Unique needs a sorted CPU replay for duplicates.
  **Grid** instead sends five u32s: n, origin, dx, row length,
  row stride. Infer from the first change in spacing; prove the
  generated address for *every* ordinal after checking original u64
  bounds. Unsigned wrap supports reverse walks. A miss is not a
  result: it costs discovery, then needs another arm. This is not
  a complete detector. No claim of native pipeline availability.
* Gather model restricts count to u32 and n to 65,535 groups of
  128. Outside those or actual binding, dispatch or staging limits,
  retain stock **before** attempting GPU work. One logical upload
  also costs device index storage and potentially staged bytes;
  [writeBuffer](../../../cpp/rhi/include/palladion/rhi/rhi.h#L793)
  can use in-place Metal writes when idle. Count the gather ID
  loads, compact writes, copy reads and readback writes, not just
  the host-facing bytes. In particular a direct gather spends more
  upload+readback than dense when 2n+1 > N. No timings inferred
  from bytes or map calls.

## Failure windows

Keep [finish_read](../../../cpp/render/frame/src/frame.cpp#L354):
wait on the **read's** submission (including uploads and gather),
then check failures since construction through the **slot's** last
frame serial. Not through the copy: a later failure on a different
slot must not suppress an earlier valid output. Do not extend the
slot lifetime: a stale reference can address its replacement.

There's another window at [mapRead](../../../cpp/rhi/include/palladion/rhi/rhi.h#L872).
[Metal](../../../cpp/rhi/src/metal/device_mtl.mm#L2333) and
[Vulkan](../../../cpp/rhi/src/vulkan/device_vk.cpp#L3045) recognize an
individual whole-destination overwrite. Multiple partial copies
covering it exactly do **not** reset that history. Charge a whole
clear for multiple spans or an oversized destination. Partial
copies share the same destination and can incur synchronization
each time even with disjoint offsets. Failure of a submitted read
or upload is not a reason to retry dense and publish unverified IDs.
The [driver](../../../cpp/media/tests/delivery/pick.cpp) simulates
the wait failure (nested), slot window and refused mapping separately,
including a poisoned two-word destination overwritten by two
single-word copies without a clear. It changes IDs at identical
points with colour held irrelevant. These are model controls, not
backend error injection or proof of native admission.

## Choosing spans when clears matter

For a *cold exact-sized* readback the single-hull candidate costs
A + B H, where H is hull words, A a per-copy price and B a price per
copied word. For m ≥ 2, copied words T, clear launch D and price C
per cleared word, charge m A + (B+C) T + D. Thus the best multi-span
candidate under this **illustrative** linear price cuts gaps larger
than A/(B+C) up to the cap. If none qualifies, even a second span
cannot beat one; otherwise compare against one explicitly. Paying for
clear only on a split can reverse the preference. Example: on the
64-row box at cap eight the seven cuts save just 12,768 words of a
121,056-word hull. One exact copy beats the minimum-byte cover on
destination writes alone (121,056 vs 2 × 108,288). A larger retained
buffer changes that formula: a clear now costs its **capacity**, even
for an otherwise single full span smaller than that buffer. Separate
input preprocessing and scatter still count. This calculation is not
a fitted crossover or an automatic policy.

## Reading the counters

[Code](../../../cpp/media/tests/delivery/pick.inc) with
[runner](../../../cpp/media/tests/delivery/probe.sh) `--pick` under
the private serial CPU constraints. Input indices (8n B), original ID
plane and output vector (4n B) are common; no RGB crosses. At least
n range tests before any submission. On
spans and unique also check both monotonic directions on n−1 pairs.
`visits` counts planning and replay index visits beyond validation,
not all memory accesses (grid step comparisons use two indices).
`cmp` counts sort comparisons through the ordinal array; `gapcmp`
includes heap and endpoint sort comparisons, `cuts` heap insertions
including replacements. `scatter` counts indexed output placements
rather than the direct result loop. All successful arms still read n
mapped words and write n answers, including duplicates. `scratch_B`
counts capacities in caller ordinals, gap storage and host upload
vectors, not allocator overhead, sort stack or fixture/control data.
A grid line with no commands is a rejected pattern, not free work.

`copy_B` is destination data, `clear_B` a separate zero fill,
`map_B` the full allocation. `commands` counts explicit ID copies
(excludes clear, dispatch and internal upload handling). Each gather
uses `upload_B` plus any staging, `groups` groups and
`gather_load_B` source bytes with equal compact output bytes,
in addition to the readback copy. No estimate of physical bus
transactions or simultaneous bandwidth. Host and device control
loops are sequential emulations, not timing surrogates.
