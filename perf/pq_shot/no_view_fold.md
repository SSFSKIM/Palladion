# Actual no-view shutter: CPU comparison for grid_test

Private **source only** for `9ce848497:cpp/render/regions/tests/grid_test.cpp`.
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

**Decision after a pass:** with products already live, compare direct
against the same locality and against the paired producer's actual
loads. With serial release, demand a peak saving larger than serial's
extra state and map: if `(keys − interval_peak) × 16 × pixels` does
not exceed `serial.run_bytes + serial.map_bytes − direct.map_bytes`,
even ideal just-in-time scheduling without rebuilds does not buy
capacity here. Dispatch length and real spill costs remain separate.
