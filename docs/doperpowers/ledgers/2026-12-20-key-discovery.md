# A missed chunk needn't cost two snapshot passes

**Probe the last key first to disprove a hit. Never approve a hit
from a sample.** On the [19 historical development edits](2026-12-20-revision-close.md)
all 220 dirty two-second groups have a mismatch at one end. This
lets a fused reader keep one extra serialized snapshot, not a whole
group, and evaluate exactly 23,823 snapshots for the revision, even
with nothing cached. The stock CLI can come close: 24,055 for the
prefix-only route. This does **not** skip key evaluation on copied
frames. Moving that work upstream needs another proof.

Private arithmetic on `60a36a37b:perf/c11/screen30/noto/inputs.json`
and `perf/c11/part-keys.json.gz`. Same-index length-preserving edits,
G=2×fps, full effective keys required for the actual device. Count
one call to PackageFrames::snapshot per evaluated position; no
extrapolation to elapsed cost, new renderer keys or changed lengths.
Assume an indexed, verified original and a legal reset policy, no
eviction or retry. No execution or host work.

## Witnesses

213 dirty groups have a different last position. The **seven** other
dirty groups are below. Each differs at its first position. All
other clean groups still need every key checked.

| Shot | Dirty interval with matching last | Length |
|---|---|---:|
| illustration | [240,360) | 120 |
| four_shapes | [1560,1584) | 24 |
| tetrahedron | [720,780) | 60 |
| linearity | [2340,2394) | 54 |
| tangent | [1920,1980) | 60 |
| area_scale | [600,625) | 25 |
| standing_wave | [300,360) | 60 |

Audit: except flask and standing_wave, last−first+1 equals changed
in each row of the development catalog, so the two endpoints and
count determine all changed positions. In flask the group ends at
659,719,…,1499 and 1519 all differ despite the six holes. In
standing_wave the labels at 300 differ (279 vs 1694); at 359 they
match (338), as they do through 539. At 599 and every later group
end including 1517 they differ. No extra interior clean group hidden
in either. The table sums to 403. In particular **none** of those
seven is the first dirty group of its file.

**A real crop breaks endpoint-only reuse.** Shift the group grid by
cropping both versions at the same offset (benchmark-audit, channel
c9038ca5:45). For a contiguous edit [u,v) shorter than G, a group
[s,s+G) encloses that edit with both endpoints clean iff
v−G < s < u. In these shots the full groups fit, giving G−(v−u)−1
such phases. Source coordinates:

| Shot | Example group | Changed | Bad phases | Fused replay below |
|---|---|---|---:|---:|
| tangent | [1866,1926) | [1878,1925) | 12/60 | 13 |
| linearity | [2309,2369) | [2311,2368) | 2/60 | 3 |
| illustration | [151,271) | [181,270) | 30/120 | 31 |

All six endpoint comparisons pass. Copying those units publishes
stale video. This is a property of the cuts, not a scene frequency.

## What can run through current jobs?

At `cpp/daemon/jobs/src/jobs.cpp:1074–1138`, keys resolves the preset
and epoch and takes snapshots but returns only descriptors, hashes
and clip membership. Encode calls render_frames, which snapshots
again even for a cache hit or a hold
(`cpp/render/delegate/src/delegate.cpp:392–422`). The original
encode listing supplies the prior ordered keys (jobs.cpp:904–906);
no separate prior discovery pass is needed. The following includes
new key work **and** new encode input evaluation. Original cost is
common, excluded.

| Reuse search | Discovery snapshots | Fresh inputs | Total snapshot calls | Extra over cold |
|---|---:|---:|---:|---:|
| Prefix, query everything | 23,823 | 13,923 | 37,746 | 13,923 |
| Prefix, one keys job per group until first miss | 11,220 | 13,923 | 25,143 | 1,320 |
| Prefix, last then verify possible prefix | 10,132 | 13,923 | 24,055 | 232 |
| All groups, query everything | 23,823 | 13,231 | 37,054 | 13,231 |
| All groups, last then verify candidates | 11,208 | 13,231 | 24,439 | 616 |
| All groups, both ends then verify interiors | 11,032 | 13,231 | 24,263 | 440 |

* **Prefix:** ask once per shot for the last position of **each**
  group. A mismatch bounds the reusable prefix from above. In one
  more request, check every not-yet-seen position before the first
  such group (or the entire remaining file if none). If that finds
  an earlier mismatch, shorten the prefix to its group start. Never
  binary-search a presumed monotone predicate. In this panel the
  upper bound is tight. 161 clean prefix groups, 9,900 positions:
  393 + 9,900 − 161 = 10,132 snapshots in 19+11 nonempty keys jobs,
  vs 161+19 jobs inspecting groups one at a time (16 first misses
  at 60 positions and three at 120). The latter is benchmark-audit's
  control, channel c9038ca5:44. Recap: 24 end probes plus 649 other
  keys, then 779 fresh, 13 extra. Physics: 19+118+990, 17 extra.
* **All groups:** same last probes but complete every candidate.
  Re-evaluate 213 single witnesses plus all 403 positions of the
  seven groups when encoding. Or request both ends initially; all
  220 dirty groups are rejected with two probes each. Then evaluate
  the 10,592−2×173 interiors of clean groups. Two batches per shot
  at most here. This is a count for the same-index comparison, not a
  miss against all possible donors in a move-aware index.

Each CLI job reopens and verifies the package, creates an evaluator
and pays IPC and JSON costs. Keep **one immutable package version**
across jobs: the CLI gets its desired package hash from the current
file **anew** per invocation (`cpp/daemon/cli/src/palladion.cpp:205–211,
349–361,386–398`; jobs.cpp:441–455 checks it per request). Two
successful requests can otherwise cover two different versions. Bind
the ordered ranges, preset, device epoch and length to that version.
Never issue an empty descriptor request hoping for an empty subset:
CLI keys special-cases it, the daemon resolver interprets empty as
**all**, and encode without indices also encodes all.

## Fused bound without new cache identity

Inside one live PackageFrames, hold the last snapshot of the current
group while walking from its first position. If the last differs,
route fresh from the beginning and consume that saved last in order.
If last matches, discard each matching earlier snapshot as it is
checked. If all match, copy the verified unit. If a mismatch occurs
at offset j before the last, **drop the saved last** when j>0, keep
the mismatching snapshot, regenerate the discarded prefix and stream
through the end. For j=0 directly use the current first, then the
remaining positions including the saved last. A one-position group
requires just its one check.

This uses one retained snapshot in addition to the normal transient
one. Mismatch at either end costs zero duplicate evaluations; an
interior miss costs j+1 extra, bounded by G−1. Failure, budget
overflow or loss of the donor forces a charged fallback or refusal,
not an inferred match. The retained vector is variable size: bound
bytes as well as count. At this pin `PackageFrames::snapshot` owns
its serialized result, its resources live with the package, and
`RenderDelegate::submit` takes those two inputs (delegate.h:98–142).
Keep the package alive and independent evaluation safe; preserve
diagnostics, reject failed probes and submit only in destination
order. The stock jobs lack this transfer of the serialized result.
A prefix-only route can stop probing permanently on its first miss.

The advantage over a forward-only fused scan is limited: benchmark-audit
counts just 459 matching positions before the first mismatch inside
the first dirty groups on this panel. **Don't buy a second evaluator,
unbounded buffering or renderer changes for this.** Use the two-batch
control to price actual discovery in a file comparison. If an
integrated path already has ordered snapshot access and memory for
one extra, compare the end-first order against forward-only at
equal keys, charging evaluator locality, cold open and delivery stalls.
