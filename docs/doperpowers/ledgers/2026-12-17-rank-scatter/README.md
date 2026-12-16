# Predict locations, never visibility

**Prior counts worked as addresses, not as a memory optimization.**
Test this only if the device is limited by head exchanges or dependent
gathers. It requires serial views, more peak bytes and a plan read on
every incoming fragment after opening. Keep native indexing first.

Private [CPU probe](scatter.cpp), [Linux observations](observed.txt)
at c34dfd1fb. Every packed run and spill chain checked against the
current pose. The stress rejected 4,084 of 4,105 requests with just
seven spill slots and 14 direct hits; both full restarts passed.
From an authorized Linux checkout: `bash docs/doperpowers/ledgers/2026-12-17-rank-scatter/run.sh`.
Same post-raster [moving orbit](../2026-12-17-shallow/README.md).
Does a *previous count*, with no other correspondence, buy enough
direct reads and writes on a moving camera to pay for its own storage,
prefix planning, misses and retries? A slot is not a visibility result.
Every pose still rasterizes, shades, tests against that pose's opaque
samples, orders and resolves exactly as fresh. A cut may strand all
the speculative slots. It must not assign any prior colour to a pixel.

## Results

On the 1080p f51 shutter the opening used **no previous data**. The
other seven poses used 94.76% of their reserved direct slots and placed
74.06% of incoming links there. Even counting opening, 2,047,296 of
3,221,945 nonempty shallow lists had no pointer chain. A hard limit:
every list longer than eight still walks at least one link. Of
16,992,255 links in those tails, 9,059,808 became directly addressable,
but none of the 1,304,760 sorts went away.

| Case | total requests | reserved | direct | vacant | 32 B splits of direct records |
|---|---:|---:|---:|---:|---:|
| 320 f51, 8 steps | 1,491,518 | 713,962 | 712,252 | 1,710 | 534,170 |
| 1920 f51, 8 steps | 30,022,994 | 20,532,686 | 19,456,831 | 1,075,855 | 14,592,822 |
| 320 f51 → f7 cut, 2 steps | 356,371 | 101,885 | 79,797 | 22,088 | 59,615 |

At 1080p, 500,477 nonempty group reservations in 1,814,400 groups
planning the next pose. 228,695,024 logical table bytes plus
10,438,080 extra ticket bytes exceed the 155,654,648 bytes of
predecessor traffic saved **if** charged once written and once read
per direct hit. Repeated lane reads or cache sharing could change this
balance in either direction. Helper lanes are not modeled. No attempt
to infer the cost of atomics from bytes.

Equal-budget pressure at 1080p, **including** a fresh replay on every
overflow. A bump attempt is one allocation request, not a count of
physical atomic instructions. No replay timing or hardware invocation
claim. Peaks are provisioned bytes *before* this limit.

| layout | peak B | retries | count adds | bump attempts | head exchanges |
|---|---:|---:|---:|---:|---:|
| fresh | 120,135,296 | 1 | 33,774,173 | 33,774,173 | 32,096,594 |
| fixed one | 160,073,792 | 8 | 60,045,988 | 55,519,283 | 44,671,267 |
| predicted | 122,764,564 | 1 | 33,774,173 | 14,317,342 | 12,554,549 |

Cold opening sets the predicted peak, 2,629,268 bytes above fresh.
The other seven steps need 115.98–116.06 MB versus 120.06–120.14 MB
fresh. Each planned step fits the diagnostic limit without disabling
its prefix, including the cut, where occupied direct slots fall from
101,640 at f51 + 1/16 to 79,797 at f7, raising that step's demand
above fresh. **No** guarantee the plan fits under a different cut or
physical budget. At opening, an additional 259,200 groups contribute
to failed-view raw counts in the predicted model. A device comparison
must charge this as well as the new header setup and barriers.

## Placement and bounds

1. Use the old value of #490's requested-count atomic as rank. Every
   surviving fragment takes a rank, even if denied storage. Successful
   pixels have at most 4096 requests, so no rank repeats. The production
   saturation path at 4097 must stay terminal, including during retries;
   a clamped rank is never a direct rank. No attempt to count concurrent
   GPU invocations here.
2. During shallow resolve, plan the *next* image in groups of eight
   adjacent pixels. One group reservation for the sum of the lengths,
   each capped at eight, at most 64 slots. Empty groups write zero
   widths. A group consumes its old entry before replacing it; cross-pass
   barriers separate raster reads from these writes and the next raster.
   Intra-group barriers and a single writer per entry are needed, not a
   device-wide prefix sum. Table: one base and eight packed nibbles,
   eight bytes per group. Each lookup derives the pixel's base by
   summing lower nibbles. The CPU runs groups in row order and keeps
   separate old/new arrays for checking. Widths are multiples of eight;
   a native last group would need zero-length padding. This private
   scratch implies serial steps and cannot alias across active frames.
3. Ranks below the planned length get seven contiguous words each (all
   fields except the link, including full key and mask; no moved depth
   expression). Others take the ordinary guarded eight words and exchange
   a head. One arena: align the first spill to eight words. Count the
   prefix including vacancies against capacity *before* accepting any
   spill. A candidate must order a header initializer with that prior
   total ahead of build, leaving the recorded capacity fixed. Disable
   the whole plan if it cannot fit. Do not truncate allocations in a way
   that makes the result depend on which group reserved first.
4. Read the direct records by rank up to min(new count, planned length)
   and traverse only the overflow chain. They are a permutation of the
   fresh inputs; do not assume any depth order. At a tail put this
   actual direct run in a third ticket word: 0 absent, else count−1 in
   the high three bits, base+1 in 29 bits. The old table does not outlive
   shallow, nor are head/count planes available at the largest sort.
   Successful `sum(min(n,8))` cannot exceed the physical request count.
   Explicitly cap plans at 2^29−1 and keep guards on *word* arithmetic.
   For a device tail, use one-based word offsets for both direct and
   spill records in its five-word keys (point at the payload, not the
   preceding link). The maximum raw count still sets the class. No
   changes to membership, dedup, sample sort, coincident keys, opaque
   end or pick allowed. Ticket capacities, guarded request size, argument
   generation, page/band extents and admission would all change together.
5. Never plan from a failed view. On allocation failure count true
   raw requests from the still-live count plane during shallow, not from
   the word demand, which includes holes and mixed strides. A bounded
   group sum per eight plus low/high carry suffices when not terminal.
   Suppress tail sorts on a node miss. Refuse >4096 and unaddressable
   sizes. Replay the whole failed step freshly sized without a prefix;
   discard any unpublished dependents, never double-add a contribution.
   No forecast, carried reuse or retry-cut change is assumed authorized.

## Controls and accounting

`budget 0` is the current requested-count list; `1` an optimistic
one-direct-slot-per-pixel control with no plan, distinct from historical
S3 +ps; `2` the predicted group table. All count every fragment. The
probe checks seven payload words per record by rank against the source
and the full spill chain in reverse exchange order; no GPU or final
picture is run. The stress test forces a partial grant with 4096 + 9
records, then compares full replay with and without the plan, including
a high card-like key. It does not test GPU synchronization or retry hooks.

* **Provisioned:** read `direct`, `spilled`, `vacant`, ticket bytes,
  sector straddles and `peakBytes` at actual demand, ignoring failures.
  Compare payload + additional metadata relative to the same common
  head/count and two-word tickets. Plan reads count eight bytes per
  fragment plus one group read per active group, writes even for empty
  groups except at close. No caching discount, no native coalescing
  claim. Resolving a group needs communication to share that read.
* **Pressure:** equal incremental byte limit, one 32-byte slot per pixel
  at opening, thereafter previous raw total plus 1/32 rounded up (a
  diagnostic rule, not an engine forecast). Subtract the table and
  extra ticket word at *actual* tail demand, then round down to complete
  slots. This is optimistic about other pools. Charge a full fresh replay
  on a miss including raw-count increments, bump attempts and exchanges.
  Successful table statistics above are not retry totals. The model
  omits any replay of other steps, fixed header bytes, extra pass costs
  and attempts caused by different pools.
* A cooperative fresh allocator might coalesce global counter updates
  without speculative storage. It still needs a per-record head exchange
  and dependent list gather. Compare those separately from bump attempts.
  A second strong storage control is [seven-word mesh links](../2026-12-17-link-words/README.md),
  requiring neither feedback nor serial views. No smaller payload here
  proves an advantage over that control.
