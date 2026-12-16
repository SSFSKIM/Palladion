# Predict locations, never visibility

Private [CPU probe](scatter.cpp), c34dfd1fb, authored but unverified.
From an authorized Linux checkout: `bash docs/doperpowers/ledgers/2026-12-17-rank-scatter/run.sh`.
Same post-raster [moving orbit](../2026-12-17-shallow/README.md).
Does a *previous count*, with no other correspondence, buy enough
direct reads and writes on a moving camera to pay for its own storage,
prefix planning, misses and retries? A slot is not a visibility result.
Every pose still rasterizes, shades, tests against that pose's opaque
samples, orders and resolves exactly as fresh. A cut may strand all
the speculative slots. It must not assign any prior colour to a pixel.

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
