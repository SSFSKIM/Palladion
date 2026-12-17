# Repeated dense overlay products: schedule before changing the format

**A lone return can be served in two dense planes with no extra
first-attempt writes.** That's a better target than remaking every
visit. It doesn't generalize to an interleaved exposure, and savings
are not free on retry. This is a bounded scheduling model, not a new
graph rule, a measured render or an instruction to reuse published
memory.

[Implementation](schedule.cpp) · [per-pose weights and schedules](schedule.tsv).
The [anchor study](anchor.md) addresses a different choice: selectively
compute and store the changed records. Here every emission writes a
whole dense Y5 before its first read, and every requested step is
read once, in order. A plane D is 33,177,600 B at 1920×1080. No
cross-pixel proof, delta address, overlay tolerance or change to
picking or the backdrop. Placement requires the previous read to be
**finished**, including all bands, before any reuse.

## Baseline and traces

At cb00d6d9f, cpp/graph/src/instance.cpp:1878–1929, more than one
read of a product declines the whole list's recycling. The fixture
at cpp/render/frame/tests/shutter_trace.h:174–203 checks 7 screen
slots for 01234563, without losing 3D recycling. Repeated inputs
therefore use the **store** rows here given one distinct product per
symbol, no other consumers or sharing. Distinct eligible 01234567
can use one slot with eight writes already. A held single-element
broadcast is not a repeated eight-element list.

Symbols are prescribed equality classes, not keys to infer in a live
renderer. Weight i with actual stock Hybrid64 strips of W-math frame i
from [the PDL inputs](spans.md). The heterogeneous stress substitutes
W-illus-flat frame 0 for symbol 1. These are constructed eight-use
orders, not authored shutter or retry frequencies. No graph
instantiation or new capture. Price producer writes and 256-lane
command range tests separately; a test isn't a pixel blend, a byte,
or a time. All poses have the same output size. Assume prepared strip
inputs remain available when emitting again: 1,361,840 logical bytes
for math 0–3, 2,386,816 for 0–6. Otherwise pay strip rebuilding or
repacking too; the weight rows include segments and strip word counts.
No claim a folded recording allows this lifetime.

## Cold placement

For 01234563 keep 3 in its own slot through its return. Use the other
for 0,1,2,4,5,6. The two live values at step 4 prove the lower
bound if nothing may be rebuilt. Instead of seven planes (232.24 MB),
two suffice (66.36 MB), both with seven whole writes and 2,164,224
command tests. One plane needs eight writes and 2,476,800 tests.

For **01223201**, the [return pattern](anchor.md), first use of
3 (step 4) crosses pending returns to 0,1,2. Four planes are
unavoidable without recomputation. Cold optimum by number of writes:

| Planes | Slot by step | Writes | Command tests | Extra writes vs store |
|---:|---|---:|---:|---:|
| 1 | 00000000 | 7 | 2,165,504 | 3 |
| 2 | 11001011 | 6 | 1,846,272 | 2 |
| 3 | 20112120 | 5 | 1,540,608 | 1 |
| 4 (store) | 01223201 | 4 | 1,239,040 | 0 |

A slot digit identifies storage, not the value. At one slot the
adjacent 2 is free; each other return is a new full emission.

**Write count can recommend the wrong value to keep.** In 01232310
the two inner repeat intervals can share two planes at the expense
of re-emitting both outer poses. With heavy flat art at 1 the
two-plane minimum-write plan needs six writes but 113,308,160
command tests. Keeping 1 instead costs seven writes but 57,903,360
tests, near store's 56,969,984 at four planes. The extra write is D;
there is no measured exchange rate for those tests. At three planes
five writes suffice with 57,271,552 tests. With all math, the
two objectives agree on six writes.

## Retry price is not peak capacity

Cut k means a failure just **before** step k's scheduled first
write or read, with one hypothetical segment per step. Include
every cold emission in the attempted recording. Retry the whole
fold, not just its suffix. Only a dedicated, once-written kept
product last written strictly before the cut may skip emission.
No carry from a reused slot, even if its bytes happen to match.
A final-segment first write cannot be kept here. These follow the
keep and cutoff conditions in cb00d6d9f instance.cpp:2777–2785 and
3754–3761. Real segment cuts can differ; this is not a measured
retry of the graph fixture.

Each cell below is **additional writes / simultaneous planes at
retry bind**. Reuse the selected schedule, not a new optimum chosen
after seeing the failure. Prior kept but uncarried allocations can
still be live when binding the new recording (instance.h:699–708).
Count steady planes plus those prior uncarried kept planes; carried
ones alias once. This models logical Y5 slots only, not the device's
rounded part charges, growth, free lists or stale allocations from
multiple retries. No re-reading an invalid product.

| 01223201 | Before 1 (k=1) | Before first 3 (k=4) | Late return (k=7) |
|---|---:|---:|---:|
| One | 7 / 1 | 7 / 1 | 7 / 1 |
| Two | 6 / 3 | 5 / 2 | 5 / 2 |
| Three | 5 / 5 | 3 / 3 | 3 / 3 |
| Store | 3 / 7 | 1 / 5 | 0 / 4 |

At k=4 store remakes only 3 (312,576 tests). One, two and three
planes re-emit 2,165,504, 1,527,040 and 915,712 tests respectively.
At k=7 those costs remain and store re-emits **nothing**. A fixed
capacity admitting the first recording needn't fit its retry.

For **01234563**, the two-plane solution carries only 3 at k=7:
six extra writes and 1,851,648 tests versus zero for store. At
k=3 it cannot carry 3 yet; seven extra writes vs four. On the
heterogeneous trace a late retry with two planes re-emits 112,988,928
tests under the six-write policy vs 1,866,752 under the seven-write
policy. Neither beats store on retry work. If retries matter, value
preserving expensive products explicitly.

## Why these are optima, and the limits

Every repeated use can either keep the value across the preceding
gap or write it again at use. No earlier speculative production helps
an in-order, whole-plane, positive-cost objective. Enumerate the gap
choices. Each emission starts a closed interval through the last read
it must supply. Assign an available slot in first-use order. Opening
a slot when all are occupied witnesses that many simultaneously live
intervals, so this minimizes the needed slots. For retry protection
also enumerate permanently dedicated planes for eligible symbols.
No cross-attempt sharing of private intervals. Rank cold choices by
writes then tests, or tests then writes, then fewer slots, then the
corresponding late retry cost. The optimizer doesn't minimize
expected retries or early retry growth. A larger allowed budget can
return the same plan; it is an upper bound, not a reservation.

An independent dynamic program over resident sets, evicting each
possible prior value on a full miss, agreed on both cold costs at
every budget on every trace. Replay checked the owner at every read
for cold and all eight retry cuts. Overwriting 3 before its final
read and carrying a recycled plane are rejected. The one-slot-only
baseline failed the three-slot return check. These are symbolic
whole-write and lifetime checks, not pixel or GPU tests.

Pose rows: source, pose, frame, flattened segments, strip words
including paints, command tests, lane applications. Schedule rows:
trace, objective, budget, used planes, slot string, emission mask,
kept mask (both bit i = step i), cold writes, cold tests, then
eight triples in cut order: retry writes, retry tests, bind planes.

On the assigned Linux CPU with [the same files](spans.md):

```bash
set -e -o pipefail
d=perf/c11/pq_incremental
bash "$d/halves.sh" schedule
build/schedule build/captures/spikes/s1/data/W-math.pdl build/W-illus-flat.pdl | cmp - "$d/schedule.tsv"
```
