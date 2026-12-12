# C1's recomposition rows

The baseline of the present tree's renderer (`cpp/rhi` and the frame path over it, the oracle from here on) that
C12's `NA1` and `NA4` are read against: FD16's rows of `docs/doperpowers/plans/2026-12-05-p1-c1-foundation.md`,
retaken on one commit. Each run's raw output is kept here as the tool wrote it, in a directory per run, with the
log of the hold or gate run that took it; the table in the plan is computed from these files and nothing else.

## What is taken, and how

| Run | Rows | Hosts | Command |
|---|---|---|---|
| 1 | `W-3d` and `f12` through the frame pipeline: 1 and 3 in flight, derived against oracle, `tile` against the A-buffer, Tier 1's memory | mini, palladion-l4 | `tools/gate hold <mac or l4> --timed -- 'perf/baselines/c1-recomposition/take.sh w3d'` (the `w3d-replay` job's script) |
| 2 | The hardware sink against readback at the encoder's present setting | mini | `tools/gate hold mac --timed -- 'perf/baselines/c1-recomposition/take.sh media'` |
| 3 | Both expression evaluators: frame cost and edit latency | mini, palladion-l4 | `tools/gate hold <mac or l4> --timed -- 'perf/baselines/c1-recomposition/take.sh expr'` |
| 4 | The fixture's cost per frame through the daemon's path (validation off; on Linux also with it on, as the tool ran before, for comparison with FD16's rows), and the edit loop | mini, palladion-l4 | `tools/gate hold <mac or l4> --timed -- 'perf/baselines/c1-recomposition/take.sh fixture'` |
| 4s | The frame cache's levels by writer counts (the table its defaults were chosen from), validation off; on Linux also with it on | palladion-l4 | `tools/gate hold l4 --timed -- 'perf/baselines/c1-recomposition/take.sh sweep'` |
| 7 | `W-math` through production Tier 0 | mini, palladion-l4 | `tools/gate run tier0-replay --host <host>` (a timed job) |

Every row is taken with the device's validation off; each tool says so in its own output where it prints it.
Each timed command runs under the machine's measurement lock after an untimed `tools/gate run build` of the same
commit on that host; no build runs inside a hold. Rows of one host come from one boot of it.

The commands above are shown without the `C1R_COMMIT=<sha>` the script's header asks for: a hold syncs the worktree as
it is, so the caller names the commit its clean worktree is at.

## A row that is disturbed is void, by a rule fixed before any row was taken

A rented GPU host can lose a stretch to a neighbour that nothing inside it shows (the twenty-first landing's
premerge met one: a battery's second half ran 1.6 to 1.8 times slower with nothing of ours beside it). A disturbed
row is retaken; it is never folded into a spread.

- What each row records, at its start and at its end, never while it runs: the time, the load average, and on
  Linux the processor ticks the hypervisor gave to others of all ticks (cumulative, so the row's share is the
  difference) and the GPU's utilisation and memory with the compute processes on it (`take.sh`'s markers). Run 1's
  script also notes `uptime` and the busiest processes beside every row.
- Void on evidence: a compute process that is not the row's on the GPU at either end, or stolen ticks above 1%
  of the ticks the row spans.
- Void on its own repetitions: a row whose slowest repetition is more than 1.25 times its fastest.
- A row with one repetition is compared with its last figure in FD16: more than 1.25 times that figure, and it
  is taken a second time. Two takes within 5% of each other stand as the tree's figure (the tree changed, not
  the host); two that disagree mean a third, and the two that agree are reported.
- A void row is retaken once in the same boot. Every take is kept here, void ones marked in this file with the
  reason; none is deleted and none is averaged with another.

## Record

(filled as the runs are taken: the commit, each run's directory, host, hold or run id, start and end, and any
void take with its reason)
