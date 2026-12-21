# Does removing the cache store wait change delivery?

**Experiment only, not for landing.** Measure the same two files as the
[first 4K cube sitting](cube4k/README.md). That sitting's extra 3.886 s
includes both files (241 new frames written). It motivates this trial;
it is **not** the before arm. The artist input stays fixed, but use the
current schema, recheck both package hashes and require the same
packages across all three arms. Schema 34 package hashes from the
Linux release at `70d6b6458`, original and edit:

- `ccf0843569259bc709b52a90a51c1cc3acfc08ceee47d7c5dc32369fe7382023`
- `25c4102415422e17582e50af5cface885174ec306e3cb63e45afc8a84cad1d8a`

No forecast from pixel counts. This compares store paths as a whole,
including where pixels are copied or mapped. It does not isolate the
cost of waiting. Full-ring counts track blocked attempts, not distinct
frames or time spent.

Plan SHA-256 `168e5f68251919e351e7309f4f7bc117030a2bc950bdda3c3c83b00f9e03a151`.
Run only on a booked `palladion-l4-spot2`. One executable, one boot,
native 3840×2160, master-1080p preset, 30 Hz, one step, hardware HEVC.
Three policies: no frame cache, synchronous store, asynchronous store.
All six permutations once, paired by rotation and its reverse. A take
starts from an empty private cache and a fresh daemon. Retain those
for the edit. No pause for cooling, no timed retries or trimming.
The redraw verification probe is separate.

**Primary comparison:** synchronous minus asynchronous through both
file closes, summing before mirroring. Report the three mirrored
differences, not a comparison with a previous build. Report median
of each route's three mirrored means. A tie or mixed signs leaves
direction unresolved. Also compare to redrawing twice: a faster
writer does not imply a good caching decision.

**Secondary:** original and edit separately. The original exposes
population with no hits. Require 121 original stores, 120 edit stores
and one cross-version hit with either writer. Both versions have 59
source holds. Reject partial writes, errors or a silent switch back to
the synchronous path. Count waits on a full ring separately from API
host visibility barriers. Writer hash, compression and file times add
work over concurrent workers; never sum them into the critical path.

In the validation job only, after producing both hardware files of a
writer, read the same two complete timelines back from the same cache
through the NV12 sink. Require 121 cached and 59 reused positions in
each, never a render. Match every ordered key and both whole NV12
hashes to the no-cache source replay. This tests the entire stored
population at the sink's input format, not RGBA equality. Keep the
ordinary K4 windows on both versions, HEVC decode identities across
arms, per-file counters and gate/boot match before claiming a speedup.
