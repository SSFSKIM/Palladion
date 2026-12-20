# Actual no-view shutter: what the package changed

**Prefer direct consumption. With prepared strips, first try one
8×4 presence mask for the entire exposure.** On 14 of 15 frames
every marked site consumed all eight records. Reading all eight on
the union from dense inputs would cost only 62,976 B more **in
total** than the observed selective reads. The bigger opportunity
is to avoid producing full planes of 16-byte overlay records (Y5).
Even the largest measured compact grid, all eight steps together,
fits in less logical Y5 + index space than **one** dense plane.
Keep 32-byte serial for an actual capacity or dispatch constraint,
not as the default consumer.

## What ran

Advisor CPU execution on palladion-eng3, private `736f77ffa`,
`cpp/render/regions/tests/grid_test.cpp:339–369,489–523`. Same header
blob `cdc511c5cdc0090965ad33b03188742aa1f327f7` as `b69b2cbc1`.
Both tests passed (performance-quality :320–321); per-frame source
of the arithmetic below is
`f9ff4339b:docs/doperpowers/ledgers/2026-12-20-resource-fold.counts`.
Package key
`170712cbeea9e918edbe23770e59c3816608947a789958f52c4c3fa18feac5ac`;
not established as the timed N1 host's file. Real w_math frames
0–14 at 60 Hz, 1920×1080, eight instants per frame, black canvas,
no 3D view. Not the earlier [lift](overlay_fold.md), the whole
600-frame window, a native shader run or elapsed-time evidence.

An independently opened package supplied the full production snapshots
and CPU resolve. Across 31,104,000 pixel exposures, dense recurrence,
local serial and local direct agreed on raw split positions, linear RGB
words and packed output. The caller also checked the dense result against
its independent run scanner on **every** pixel. Separate grid comparison
reconstructed all eight raw records and checked opening IDs and both
outputs, including missing pages. The counts file records a 12,060,444 B
page handoff and exact decoded pictures; that output is the grid
consumer's, not an extra saving of the fold.

* 217,728,000 adjacent comparisons minus 216,738,279 repeats gives
  **989,721 splits**. Of these **94,426 (9.54%)** changed only
  labelled point alpha. Every frame had some (3,828–8,908). This
  counts boundaries, not wrong bytes if ignored. The separate
  nonblack control passed with red 4 vs 5 when misgrouped, and
  rejected a corrupted point half on a held tile.
* Every plan marked 3,648 tiles, A = 233,472 pixels. Every frame had
  eight distinct overlay keys despite those repeats. Index: 2,337
  entries, 112,200 B retained; not charged to the consumer below.

## Compare the same work

Per frame, bytes. IO = Y5 reads + external run reads/writes. Peak =
live Y5 + run + slot maps/directories, before allocator rounding.
The first three measured traversals read the **same dense** sources.
The 64-byte local control uses the observed serial counts repriced
at production stride. Grid is the separate paired trial; its row
uses mean IO and maximum peak, charging the inverse map as in direct.

| Consumer | Y5 reads | IO | Peak with eight products |
|---|---:|---:|---:|
| Dense production recurrence | 265,420,800 | 2,123,366,400 | 398,131,204 |
| Local serial 32 | 59,326,464 | 163,921,920 | 273,036,096 |
| Local direct | 59,326,464 | 59,326,464 | 265,550,400 |
| Local 64 (derived) | 59,326,464 | 268,517,376 | 280,507,200 |
| Grid direct | 25,465,548.8 | 25,465,548.8 | 27,127,488 |

For the first four rows add **265,420,800 B** of dense producer
writes if all eight are fresh. The grid resolved 25,064,448 sites
and read 23,873,952 across the fifteen frames: at 16 B/site, mean
writes + reads **52,200,960 B**, vs 324,747,264 B local direct on
fresh dense. It read 95.25% of what it resolved, leaving only
1,269,862.4 B/frame of potential payload writes to eliminate by
tighter packing alone. No credit for strip building, command scans,
metadata traffic, ID planes, scratch, test-oracle allocations or
the final output. A full linear destination still costs 33,177,600 B
of writes; the private sparse page path has a different sink.

## Why the common mask is enough here

Let U = pixels − blank in each grid row; L = loads. The paired
producer retains one 64×4 page per nonempty directory entry, with
eight 8×4 bits. It removes later held bits, **not** opening. On
these aligned, freshly prepared inputs, L counts one load per
present step per site. Thus 8U − L counts missing site-steps
*within* the union, with no cancellation.

* Frames 1–14: U = 198,976, L = 1,591,808 = 8U. Within each
  frame all masks coincide, every marked site is active, and even
  the ranked addresses coincide (same ordered scan). No inference
  of equality between frames. At 816 wide pages/step the raw slots
  cost 26,738,688 B together, plus 259,200 B of directories and
  129,600 B of inverse map. With an actual equality check over the
  eight complete directories, one shared directory would suffice:
  26,771,088 B including that directory, no held lookup. Fall back
  to the existing paired reader when they differ.
* Frame 0: U = 199,072, L = 1,588,640. The deficit is 3,936
  site-steps or 123 page-bits. On **dense** inputs read all eight
  at each marked site, literal zero outside. One byte per wide tile
  (8,100 B) suffices after union. The extra 3,936 × 16 B is 0.0165%
  of union reads across all 15 frames. This control is derived,
  not executed. It requires ready proofs for all omitted reads;
  unknown is not blank, never prepare a hit merely for the proof.
  On **compact** inputs a missing later held page may represent
  nonzero opening ink. A union alone cannot address it.

## Capacity decision

The serial run plus maps cost 7,615,296 B. With only one **dense**
step live the total would be 40,792,896 B. The keys permit that
interval schedule here; they do not grant it. At `736f77ffa`,
`cpp/graph/src/instance.cpp:1899–1969` counts individual reader
elements, declining a group on a repeated producer even in A,A,B,B;
lines 453–461 refuse `timed` with a marked product. The separate
`071596d2a` overlay2d source has no recyclable declaration.

For a fair capacity comparison a future serial reader could also
use **compact** inputs. An upper bound on one frame's union of
wide pages is (resolved/256 + (8U − L)/32)/8, rounded down: each
missing wide step in that union accounts for at least one missing
8×4 bit. At frame 0 this is 829. Even keeping the opening grid
through the end for held ink and reusing a second slot for the
rest gives at most 7,615,296 + 2 × (829 × 4,096 + 32,400) =
**14,471,264 B** for these payloads. Frames 1–14 need no retained
opening with the identical-mask proof. This is conditional on
whole-grid recycling and ready proofs, not measured allocation.
It still pays 104,595,456 B of run transfers on the same active
plan. Test that alternative only if the paired direct peak matters.

## Original drop-in interface

For `9ce848497:cpp/render/regions/tests/grid_test.cpp` plus the
package-aware bounds in `075fcb9e8` (already wired at `736f77ffa`).
Include [no_view_fold.h](no_view_fold.h) at file scope. In
`MathPackage.FirstFifteenPages`, immediately after the successful
`pair.build`, before `pair.compare`:

```cpp
const auto fold = no_view_fold::compare(plan, pair.bg,
    [&](U k, U p) -> const Record& { return pair.oracle[k].raw.at(p); });
std::cout << "fold frame=" << frame << ' ' << fold << '\n';
```

Use the package fixture's existing guards and independent snapshot.
Keep `pair.compare` and its opening picks. Do not call from the archive
loop. Require the package hash, all frames 0–14 and actual test PASS,
not a skip. The plan must come from the package-aware implementation;
a resource path is not itself a proof. No grid-page or producer savings
are credited here.

## Two controls in the existing small test

Place after `setup(pair, plan)` in
`CompactGrid.ZeroHeldTransientPointAlphaAndMissingProof`. Use its real
nonblack background, raw half words and ragged plan. Validate the
dense recurrence independently against the existing run scanner.
Merging just the point-only boundary changes red 4 to 5. The second
control changes *only* one point half in held ink, leaving the output
potentially unchanged. It must fail the held proof before a colour
comparison could mask the violation.

```cpp
const auto read = [&](U k, U p) -> const Record& { return pair.oracle[k].raw.at(p); };
const auto fold = no_view_fold::compare(plan, pair.bg, read,
    [&](U p, const no_view_fold::Sample& got) {
      const auto ref = finish(pair.fresh(p), pair.oracle[0].ids.at(p), pair.bg);
      EXPECT_EQ(got.linear, ref.linear);
      EXPECT_EQ(got.rgba, ref.rgba);
      if (p == 5*w + 8) {
        EXPECT_EQ(got.splits, 0x84u); // new runs at 2 and 7
        EXPECT_EQ(got.linear[0], 0x3ab3070au);
        EXPECT_EQ(got.rgba & 255u, 4u);
      }
    });
EXPECT_GT(fold.point_only, 0u);
EXPECT_GT(fold.repeats, 0u);
EXPECT_GT(fold.serial.padding, 0u);
EXPECT_EQ(fold.products, 4u); // left, right, right+flash, opaque
EXPECT_EQ(fold.live, 2u);     // right reappears after the flash
const U held_pixel = 5*w + 74;
ASSERT_EQ(plan.tiles()[74/8], 0u);
auto broken = [&](U k, U p) {
  Record record = read(k, p);
  if (k == 3 && p == held_pixel) record[4] ^= 1u;
  return record;
};
EXPECT_THROW((void)no_view_fold::compare(plan, pair.bg, broken), std::runtime_error);
```

## Reading a line

* The baseline follows `shaders/regions/compose.slang` with no view,
  general Run, no locality. Serial keeps raw, float3 closed and length,
  using the plan's actual one-based map and compact middle list. Direct
  scans one pixel in order, using just the inverse map; neither reads
  unrelated step records on held tiles. Serial reads held at step 7,
  direct at 0. All three use the same CPU transfer functions, no FMA
  (`cmake/Palladion.cmake`); the fixture above also checks the transfer
  against a separate implementation. Not native shader parity.
* `repeats` and `point_only` count adjacent per-pixel transitions in
  dense Y5; the latter requires equal first four words and a change
  among the last four. A frame needn't have point-only changes. Check
  boundaries at every pixel even if linear RGB and packed RGBA agree.
  Linear alpha is invariant 1. IDs are outside this fold.
* Y5, run reads, stores (including padding or the empty dummy), picture
  writes and map words count visits, **not bytes**. One map lookup per
  tile visit in this CPU traversal. `Y5_run_IO_B` prices just Y5 reads
  and state transfers. A locality-matched 64 B price can be derived
  from serial counts by doubling only its run bytes and transfers.
  Dense products, preparation, graph hits, table reads, map traffic,
  final 16 B picture writes, IDs and encoding are not savings.
* Peak columns include Y5, run and map slots only. Eight physical
  planes as in the test vs one per distinct overlay key with all
  products live (`graph/src/today.cpp`). No allocation rounding.
  The comparator itself adds one 20 B/pixel evidence array and at
  most one arm's state concurrently: 174,182,400 B at 1080p in the
  dense pass, freed state before serial. No extra copies of Pair.
  This is not a process memory guarantee.
* Serial `if_JIT_B` assumes producing each demanded key just before
  first use and releasing immediately after last use. The highest
  number of overlapping inclusive key intervals is necessary and
  sufficient for equal-size whole planes under that schedule. The
  one-slot floor needs rebuilding or reloading for interleaved keys.
  Neither is evidence of a recyclable product; check actual
  `Unit::recycling`, lifetime, complete writes, retries and any
  additional readers (`graph/include/palladion/graph/exec.h:411`).
  Never equate raw repeats with equal keys or remove a logical step.

For other exposures, demand a peak saving larger than serial's
extra state and map: if `(keys − interval_peak) × 16 × pixels` does
not exceed `serial.run_bytes + serial.map_bytes − direct.map_bytes`,
even ideal just-in-time scheduling without rebuilds does not buy
capacity here. Dispatch length and real spill costs remain separate.
