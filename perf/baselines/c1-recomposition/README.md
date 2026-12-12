# C1's recomposition rows

The baseline of the present tree's renderer (`cpp/rhi` and the frame path over it, the oracle from here on) that
C12's `NA1` and `NA4` are read against: FD16's rows of `docs/doperpowers/plans/2026-12-05-p1-c1-foundation.md`,
retaken on one commit. Each take's raw output is kept here as the tool wrote it, in a directory per take, with the
log of the hold that took it; the table in the plan is computed from these files and nothing else.

## What is taken, and how

| Run | Rows | Hosts | Set |
|---|---|---|---|
| 1 | `W-3d` and `f12` through the frame pipeline: 1 and 3 in flight, derived against oracle, `tile` against the A-buffer, Tier 1's memory | mini, palladion-l4 | `w3d` (the `w3d-replay` job's script) |
| 2 | The hardware sink against readback at the encoder's present setting | mini | `media` |
| 3 | Both expression evaluators: frame cost and edit latency | mini, palladion-l4 | `expr` |
| 4 | The fixture's cost per frame through the daemon's path | mini, palladion-l4 | `fixture` |
| 4e | The edit loop, with the SDK's bytecode on disk | mini, palladion-l4 | `edit` |
| 4s | The frame cache's zstd levels by writer counts (the table its defaults were chosen from) | palladion-l4 | `sweep` |
| 7 | `W-math` through production Tier 0 | mini, palladion-l4 | the gate's timed job `tier0-replay` |

A set is one timed hold: `tools/gate hold <mac or l4> --timed -- 'C1R_COMMIT=<sha> perf/baselines/c1-recomposition/take.sh <set>'`
from a clean worktree at that commit (a hold syncs the worktree as it is and records no commit on the host, so the
caller names it). Each timed command runs under the machine's measurement lock, after an untimed `tools/gate run
build` of the same commit on that host; no build runs inside a hold. Before a host's first timed hold the script runs
there once untimed in its trial mode (`C1R_TRIAL=1`: every set at its smallest size).

Validation is off in every baseline row, and each tool says so in its output where it prints it. On Linux the
`fixture` and `sweep` sets also take the cost tool's rows with validation on (the files named `-validation`): the tool
ran that way on Vulkan until this recomposition, so those rows compare with FD16's earlier figures and are not the
baseline.

The edit loop is taken with the bytecode of the SDK and the materializer (both trees `tools/env` puts on the path) on
disk, which the `edit` set writes first (`compileall`), because
that is what an agent's loop meets and because the other state is not a state the script controls: a gate job's
Python runs with `PYTHONDONTWRITEBYTECODE` set (`tools/lib/py` sets it for the gate's own scripts, and a job inherits
it), and a host checkout holds no `__pycache__` until something outside a job writes one. Without bytecode every
process of a row compiles the SDK from source (`import palladion`: 0.51 s on palladion-l4 against 0.13 s with it).
The `fixture` set held the edit rows until the commit that split them out; its takes before that (named in the
Record) hold edit rows taken without bytecode, kept as what a gate job's Python pays and not as the baseline.

## What is recorded beside a row

- **palladion-l4:** one line of `perf/tools/mark.sh` before a row starts and one after it ends, never while it runs:
  the time, the seconds since boot, the load average, the processor ticks the hypervisor gave to others (steal) and
  all ticks, both cumulative, with the CPU count, and the GPU's utilisation and memory with the processes on it.
  For run 1 the lines are taken per row inside the lock (`marks.txt`); for the other sets around each step, the
  tool's own wait for the lock included.
- **mini:** the same line holds the time, the seconds since boot and the load average; macOS has no steal figure and
  no list of the GPU's processes. Run 1 also notes `uptime` and the busiest processes beside every row.
- **Run 7** is a gate job: its own lines carry the load average, and nothing else is recorded beside them.
- Rows of one host come from one boot: the seconds since boot in the marks count up with the clock across the takes.

## When a row is void, by rules fixed before the takes they judge

A rented GPU host can lose a stretch to a neighbour that nothing inside it shows (the twenty-first landing's premerge
met one: a battery's second half ran 1.6 to 1.8 times slower with nothing of ours beside it). A disturbed row is
retaken; it is never folded into a spread. Every take is kept here, void ones marked below with the reason; none is
deleted and none is averaged away.

1. **Two takes.** Every set is taken twice in the same boot. A figure stands when its two takes agree within 10%; it
   is reported from the second take with the first beside it. A figure whose takes differ by more is taken a third
   time and reported as the median of three with its range.
2. **A foreign GPU process (palladion-l4).** A process on the GPU at a row's start or end that the set did not start
   voids the row. (The list does show a Vulkan process: both the premerge's daemon and this script's own were listed
   in the trials.)
3. **Stolen time (palladion-l4).** More than one stolen tick per second of a row's span (1% of what one CPU gives,
   100 ticks a second) voids the row.
4. **Load (mini).** A one-minute load average above 8 at a row's start voids the row. Earlier accepted rows there
   were taken at loads up to 7; rows at 16 to 21 were marked provisional.
5. **Spread inside a row.** Where a row holds repetitions (the frames of a `W-3d` row by GPU time, the edits of an
   edit-latency row, the runs of an edit-loop row by `total`), a slowest repetition more than 1.25 times the fastest
   marks the row for its second take. If both takes show it and their medians agree within 10%, the spread is the
   row's own (a first edit that compiles, frames queued three deep) and the row stands, reported with its range.

6. **Three takes at most.** A set is taken at most three times at one commit of this script. A row void in every
   take is reported from its least disturbed take (the lowest stolen-tick rate on palladion-l4, the lowest load at
   its start on the mini), with that figure stated beside it.

A row's start marker is taken before its tool waits for the measurement lock (run 1's are taken inside it). A row
whose span is much longer than its tool's own time waited for another session's row: it is judged by its end marker
alone and retaken.

Rule 1 and the second sentence of rule 5 were written on 2026-12-12 at about 01:25Z, after an independent read of
this file and the script and with the first takes of runs 1, 3, 4 and 4s on palladion-l4 already in; rule 3 was
tightened then from 1% of all CPUs' ticks. They are applied to the first takes as well, and each first take's
standing under them is stated below. Rule 6 was written at about 01:45Z the same day, with three takes of `fixture`
and `sweep` on palladion-l4 in: it adds no take and voids none, it says what is reported when the takes run out.

## Record

(filled as the takes are made: the commit, each take's directory, host, hold id, start and end, and any void take
with its reason)
