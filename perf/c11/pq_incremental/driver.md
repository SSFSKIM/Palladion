# Exact shared subexpressions inside moving paths

Private, CPU-only. Can a path with a genuinely new shape avoid work on
**this** evaluation? Not a study of whole-frame, path or image reuse.

The input is the verified expression DAG and per-instant ExprPath outputs
of one opened scene. An input node's consumer set contains that of each
user. Reverse-propagate one bit per path. Sort distinct masks numerically
descending: every producer then precedes its users, except equal masks,
where we already have graph order. Within each mask split off constants
and then the "drivers": dynamic leaves and the ancestors (inclusive) of
nodes with 16 or more operand uses. This gives a small chance to observe
equality *after* a clock, sampled function or shared parameter changes,
but before fanning out across hundreds of coordinates. The split is a
cost heuristic. It does not imply equality.

Store one result per graph node, not per path or position. Each block
has one writer, and a path calls only blocks whose mask contains it.
On first use evaluate. On later use compare every external dynamic
operand and direct time/input/read binding against the last evaluation
of **that block**, as binary64 bits. Constant inputs belong to the fixed
graph. Consequently a skipped block has exactly the inputs it used to
produce its current values; another path calling it in between cannot
leave a stale value. No dependence on screen coordinates, sample order,
monotone time, a different node's read snapshot or equality of timestamps.
Ordinary OpRow rules, no reassociation, angle identities or arithmetic
approximations. Final output gathers and all verbs are still paid.

The private executable supplies the pinned expr_path.cpp to a static
link with only its points evaluator routed through the comparison. Open
and Worker construction are stock. The trial runs on actual per-instant
calls inside describe, **after** the Worker's existing skip/memo policy.
We do not assume every geometry miss is an expression path. A fresh
Program::evaluate at exactly the current reads is compared byte-for-byte
with every candidate result. Candidate points flow to the normal
geometry, narrowing and snapshot code. The reducer separately checks all
projected IR keys against C11, and both package hashes for every pair.
Original and edit use separate opens, workers and plans. No warm start.

## Screen

One 1080p, one-step Worker per job. Chosen cases, **not** a corpus
estimate. The waves have moving 601-corner fields, tetrahedron has
projected arcs, physics has many radius programs with clamp intervals,
camera_pixels is the no-ExprPath control. [Receipts](driver.tsv).
Original + edit in each row, including setup positions and every call
regardless of subsequent opacity or delivery eligibility.

| Pair | Calls | Stock nodes | Constant fold | Joint control | Executed | Bit guards |
|---|---:|---:|---:|---:|---:|---:|
| standing_wave | 28,518 | 108,757,244 | 84,084,790 | 68,414,536 | 54,241,930 | 8,671,814 |
| tetrahedron | 41,856 | 46,013,696 | 44,365,764 | 41,709,714 | 34,012,132 | 1,182,432 |
| physics | 153,180 | 13,411,020 | 8,362,852 | 8,063,248 | 3,159,976 | 606,060 |
| camera_pixels | 0 | 0 | 0 | 0 | 0 | 0 |
| Total | 223,554 | 168,181,960 | 136,813,406 | 118,187,498 | 91,414,038 | 10,460,306 |

Each stock compiled program already evaluates a reached DAG node once.
Raw counts that work (including leaves); folded gives each program
its own constant nodes once. Joint goes further: all reached dynamic
graph indices once per position across paths, constants once per job,
no cost to share. This is an optimistic within-frame control, **not**
an admission rule (reads within a position might differ). Made counts
actual OpRow evaluations, including first use. No evaluation in loops:
a reachable loop, parameter, >128 paths or over-budget plan is unsupported;
this research driver fails the run rather than counting a speedup. A real
caller would need stock fallback. The first 64-bit limit excluded physics
(69); the current 128-bit implementation covers all eight jobs.

* 22.7% fewer nodes than joint. Excluding leaves, 136,418,758 stock
  calls to 91,394,890. Pow through Log inclusive (enum 9–21; excludes
  sqrt) 10,041,436 to 4,263,812, versus 5,229,384 joint.
* 96,464 calls gave different f64 output from the same program's previous
  invocation (excluding first use). Within **these** calls the folded
  104,028,434 nodes became 89,832,722 (13.6% fewer), including 8,001,206
  to 4,125,188 Pow–Log calls. Work attributed where executed: earlier
  calls can have populated shared blocks. Not savings over a hypothetical
  oracle that skipped the other calls. Do not call physics a general
  deformation win: of 4,181,426 folded nodes on its original, 1,420,024
  were in changed calls; those still cost 1,372,249.
* The cut cannot remove 48,082,740 f64 output gathers/stores or subsequent
  path processing. Pay 2,136,516 block visits (308,508 runs), all guards,
  and path routing: the harness linearly scans the prep pointers up to
  12/24/69 per call respectively, enough to spoil small-path economics.
  An integrated plan could index by prepared node instead. No work is
  claimed saved on non-ExprPath frames. Memo hits/misses are for **all**
  Worker geometry, not the denominator of this intervention.

## Cost and reproduction

No elapsed claim. Build-time discovery includes scanning the scene nodes
for per-instant paths, seeding masks (outputs_seen), four full graph
sweeps (discovery), operand traversals (edges is unique reached operand
incidences, traversed up to four times), ordered-map insertion per reached
node, sorting/deduplicating block watch lists and one block scan per path
to build schedules. The experiment uses the opened Graph's node and table
storage, not packed instructions. The op counts do **not** price those
reads or the compiler. The 4 MiB cap per single producer charges the fixed
object plus actual PMR allocations (including capacities and transient
growth) at build and use; no allocation for evaluator scratch during calls.
Highest combined 2,320,252 bytes, retained 860,284. Separate stock
programs, scene, Worker memos and output storage still live. Excludes
allocator internals, stack, validation-only fresh/previous vectors,
snapshot projection and file checks. No cross-worker lifetime assumption.

Use [novel.md](novel.md)'s private SDK and release setup for just the four
named pairs; same input directory, edit names, gzip key streams and
CMake include. On assigned Linux CPU only:

```bash
set -e -o pipefail
p=perf/c11/pq_incremental
exe=build/release/bin/pq-driver
# build target pq-driver under the lane's job and load limits
"$exe" --controls
for n in standing_wave tetrahedron physics camera_pixels; do
  "$exe" "$r/input/$n.pldn" "$r/edits/$n-edit.pldn" > "$r/field-$n.log" || exit 1
done
python3 -I -B "$p/driver.py" "$r" | cmp - "$p/driver.tsv"
```

The stock-only control first failed the shared sine count. The 65th
consumer failed under the original mask limit. Controls also cover
signed zero in a live read at equal time, input changes, discontinuous
drivers, A/B/A, and refusing a tiny allocation. Keep the result private;
it justifies targeting shared parameter fields, not installing a second
evaluator or changing the frozen overlay comparison.
