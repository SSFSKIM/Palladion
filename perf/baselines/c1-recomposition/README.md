# C1's recomposition rows

The baseline of the present tree's renderer (`cpp/rhi` and the frame path over it, the oracle from here on) that
C12's `NA1` and `NA4` are read against: FD16's rows of `docs/doperpowers/plans/2026-12-05-p1-c1-foundation.md`,
retaken on one tree. Each take's raw output is kept under `takes/<host>/<set>-take<n>/` as the tool wrote it, with a
`SHA256SUMS` whose lines equal the ones the take's hold printed into its log; the table in the plan is computed from
these files by `tables.py` and from nothing else. The holds' logs are not committed: a `W-3d` row's notes list the
busiest processes on the machine beside it, which on the mini are other projects', so `ps.txt`, `uptime.txt` and the
logs that quote them stay with the session, and `marks.txt` carries what the rules below need for run 1 (its
first take on palladion-l4 predates the per-row marks and was judged on the set's own markers in its log).

## What is taken, and how

| Run | Rows | Hosts | Set |
|---|---|---|---|
| 1 | `W-3d` and `f12` through the frame pipeline: 1 and 3 in flight, derived against oracle, Tier 1's memory; on the mini also `tile` against the A-buffer | mini, palladion-l4 | `w3d` (the `w3d-replay` job's script) |
| 2 | The hardware sink against readback at the encoder's present setting | mini | `media` |
| 3 | Both expression evaluators: frame cost and edit latency | mini, palladion-l4 | `expr` |
| 4 | The fixture's cost per frame through the daemon's path | mini, palladion-l4 | `fixture` |
| 4e | The edit loop, with the SDK's bytecode on disk | mini, palladion-l4 | `edit` |
| 4s | The frame cache's zstd levels by writer counts (the table its defaults were chosen from) | mini, palladion-l4 | `sweep` |
| 5 | The differential fuzz of derived against oracle synchronisation, 1,000 seeds, untimed | mini, palladion-l4 | the gate's job `rhi-fuzz`, on the tree that holds `K2.i` |
| 6 | `G7`'s 2D clip rendered again, untimed, against the clip the owner accepted | mini, palladion-l4 | by hand, from a private directory on the host |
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
process of a row compiles the SDK from source: `python -c "import palladion"`, as the edit loop times it, takes
0.50 to 0.60 s on palladion-l4 without bytecode and 0.17 to 0.24 s with it, 0.34 s and 0.11 s on the mini (the
medians of the rows; single runs range wider).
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
   A row wide in one take only stands as well: one slow repetition inside a median.

6. **Three takes at most.** A set is taken at most three times while its own branch of this script is unchanged. A
   row void in every take is reported from its least disturbed take (the lowest stolen-tick rate on palladion-l4, the lowest load at
   its start on the mini), with that figure stated beside it.

A row's start marker is taken before its tool waits for the measurement lock (run 1's are taken inside it). A row
whose span is more than twice the time its tool reports waited for another session's row: rule 2 is read from its
end marker alone, rules 3 and 4 cannot be read for it, and it is retaken as one of its set's three takes. No row
of this record waited: each set ran in a timed hold of its own.

Rule 1 and the second sentence of rule 5 were written on 2026-12-12 at about 01:25Z, after an independent read of
this file and the script and with the first takes of runs 1, 3, 4 and 4s on palladion-l4 already in; rule 3 was
tightened then from 1% of all CPUs' ticks. They are applied to the first takes as well, and each first take's
standing under them is stated below. Rule 6 was written at about 01:45Z the same day, with three takes of `fixture`
and `sweep` on palladion-l4 in: it adds no take and voids none, it says what is reported when the takes run out.
The paragraph on a row that waited, rule 5's last sentence and the present wording of rules 3 and 6 were written
at about 01:50Z and 02:40Z, after a second and a third read; they void no take and add none.

## Record

The tree is the twenty-first landing's (`main` at ff05ec4e) with this directory's files and the cost tool's change
on top: outside `docs/` the measured commits differ from that merge in `perf/baselines/c1-recomposition/`,
`perf/tools/cache/pld_cache_cost.cpp`, `perf/tools/mark.sh` and `perf/tools/w3d/replay.sh` and nowhere else. The takes
at 167873d2 ran the same timed commands as those at f646ab1e (the script's review fell between them); the `edit`
takes at 825adf76 compiled the SDK's bytecode but not the materializer's, those at 286b6130 both. Each host's takes
are from one boot.

| Host | Set | Take | Commit | Hold | Rows from, to (UTC, 2026-12-12) | Void rows, with the reason |
|---|---|---|---|---|---|---|
| palladion-l4 | `edit` | 1 | 825adf76c | `20261212-014147-hold-c1-recomp-99517` | 01:42:09 to 01:42:44 | edit vertex_form-curve (10.0 stolen ticks a second); edit expr_surface-exprir (4.2 stolen ticks a second); edit foundation_seams (3.6 stolen ticks a second); edit vertex_form (4.7 stolen ticks a second) |
| palladion-l4 | `edit` | 2 | 825adf76c | `20261212-014246-hold-c1-recomp-15453` | 01:43:13 to 01:43:51 | edit foundation_seams-curve (10.0 stolen ticks a second); edit vertex_form-curve (6.4 stolen ticks a second); edit vertex_form (4.8 stolen ticks a second) |
| palladion-l4 | `edit` | 3 | 825adf76c | `20261212-014405-hold-c1-recomp-36454` | 01:44:26 to 01:45:03 | edit foundation_seams-curve (5.0 stolen ticks a second); edit expr_surface-exprir (1.7 stolen ticks a second); edit expr_surface (1.5 stolen ticks a second) |
| palladion-l4 | `edit` | 4 | 286b61309 | `20261212-014620-hold-c1-recomp-64963` | 01:46:42 to 01:47:18 | edit foundation_seams-curve (11.3 stolen ticks a second); edit vertex_form-curve (1.7 stolen ticks a second); edit expr_surface-exprir (10.6 stolen ticks a second); edit foundation_seams (1.8 stolen ticks a second); edit vertex_form (7.3 stolen ticks a second) |
| palladion-l4 | `edit` | 5 | 286b61309 | `20261212-014719-hold-c1-recomp-75389` | 01:47:49 to 01:48:25 | edit foundation_seams-curve (14.5 stolen ticks a second); edit expr_surface-exprir (18.4 stolen ticks a second); edit vertex_form (1.4 stolen ticks a second) |
| palladion-l4 | `expr` | 1 | 167873d2d | `20261212-011451-hold-c1-recomp-80662` | 01:15:18 to 01:15:25 | none |
| palladion-l4 | `expr` | 2 | f646ab1e9 | `20261212-012530-hold-c1-recomp-84964` | 01:25:51 to 01:25:58 | none |
| palladion-l4 | `fixture` | 1 | 167873d2d | `20261212-011526-hold-c1-recomp-86430` | 01:15:48 to 01:17:27 | cost foundation_seams-validation (1.1 stolen ticks a second); edit foundation_seams-curve (1.8 stolen ticks a second); edit foundation_seams (5.0 stolen ticks a second); edit expr_surface (5.4 stolen ticks a second) |
| palladion-l4 | `fixture` | 2 | f646ab1e9 | `20261212-012559-hold-c1-recomp-89383` | 01:26:22 to 01:28:05 | cost foundation_seams (2.0 stolen ticks a second); cost foundation_seams-validation (1.5 stolen ticks a second); cost vertex_form-validation (1.7 stolen ticks a second); edit foundation_seams-curve (10.2 stolen ticks a second); edit vertex_form-curve (8.4 stolen ticks a second); edit expr_surface-exprir (11.8 stolen ticks a second) |
| palladion-l4 | `fixture` | 3 | f646ab1e9 | `20261212-013122-hold-c1-recomp-45408` | 01:31:45 to 01:33:31 | edit foundation_seams-curve (3.5 stolen ticks a second); edit vertex_form-curve (4.2 stolen ticks a second); edit expr_surface-exprir (7.2 stolen ticks a second); edit foundation_seams (10.2 stolen ticks a second); edit vertex_form (1.5 stolen ticks a second); edit expr_surface (2.1 stolen ticks a second) |
| palladion-l4 | `sweep` | 1 | 167873d2d | `20261212-011729-hold-c1-recomp-7639` | 01:17:54 to 01:20:45 | none |
| palladion-l4 | `sweep` | 2 | f646ab1e9 | `20261212-012806-hold-c1-recomp-10303` | 01:28:31 to 01:31:21 | none |
| palladion-l4 | `sweep` | 3 | f646ab1e9 | `20261212-013332-hold-c1-recomp-78061` | 01:33:55 to 01:36:44 | none |
| palladion-l4 | `w3d` | 1 | 167873d2d | `20261212-011331-hold-c1-recomp-66368` | 01:13:52 to 01:14:50 | none |
| palladion-l4 | `w3d` | 2 | f646ab1e9 | `20261212-012402-hold-c1-recomp-71568` | 01:24:29 to 01:25:29 | none |
| mini | `edit` | 1 | 286b61309 | `20261212-021058-hold-c1-recomp-mini-23260` | 02:12:35 to 02:12:58 | none |
| mini | `edit` | 2 | 286b61309 | `20261212-021258-hold-c1-recomp-mini-46884` | 02:14:37 to 02:14:59 | none |
| mini | `expr` | 1 | f646ab1e9 | `20261212-014655-hold-c1-recomp-mini-71324` | 01:48:31 to 01:49:01 | none |
| mini | `expr` | 2 | f646ab1e9 | `20261212-020326-hold-c1-recomp-mini-48542` | 02:05:03 to 02:05:33 | none |
| mini | `fixture` | 1 | f646ab1e9 | `20261212-014901-hold-c1-recomp-mini-92062` | 01:50:39 to 01:51:35 | none |
| mini | `fixture` | 2 | f646ab1e9 | `20261212-020534-hold-c1-recomp-mini-70425` | 02:07:12 to 02:08:09 | none |
| mini | `media` | 1 | f646ab1e9 | `20261212-014342-hold-c1-recomp-mini-29969` | 01:45:20 to 01:46:55 | none |
| mini | `media` | 2 | f646ab1e9 | `20261212-020015-hold-c1-recomp-mini-16501` | 02:01:51 to 02:03:26 | none |
| mini | `sweep` | 1 | f646ab1e9 | `20261212-015136-hold-c1-recomp-mini-21331` | 01:53:14 to 01:53:57 | none |
| mini | `sweep` | 2 | f646ab1e9 | `20261212-020809-hold-c1-recomp-mini-95212` | 02:09:46 to 02:10:29 | none |
| mini | `w3d` | 1 | f646ab1e9 | `20261212-013722-hold-c1-recomp-mini-40250` | 01:39:01 to 01:43:42 | none |
| mini | `w3d` | 2 | f646ab1e9 | `20261212-015357-hold-c1-recomp-mini-47676` | 01:55:33 to 02:00:14 | none |

The times and the stolen-tick rates in this table are read from the holds' logs, which are not in this directory;
only run 1's can be recomputed from the committed `marks.txt`.

What stands, by the rules above:

- **palladion-l4, `w3d` and `expr`:** two takes, every reported figure within 10% (the largest difference 3.7% and
  9.1%, taken against the smaller figure, here and below; `tables.py diff` prints them), no row void. The one wide row of `w3d`'s first take (4K, 3 in flight, 1.376) read 1.103 in the second. The kernel's
  edit rows are wide inside in both takes with medians within 10%, so the spread is their own (rule 5).
- **palladion-l4, `fixture` (the cost rows):** three takes; reported as the median of three with its range. The void
  rows are named in the table. In the rows without validation every void figure that `tables.py cost`
  prints lies inside the range of the takes that are not (but one hit-decode figure, by 0.004 ms; the hit
  breakdown's delivery figure, which it does not print, lies 1.7 ms below), so the stolen-time line, at one tick a second, is finer
  than these figures register; the rows with validation are for comparison only, and one of them is void in two of
  its three takes. It is kept as written for this record; a later
  reading against this baseline should set it where a row's figure first moves.
- **palladion-l4, `fixture`'s edit rows (takes 1 to 3):** taken with no bytecode on disk, so each run compiled the
  SDK; kept as what a gate job's Python pays (row medians of 0.76 to 1.06 s), not as the baseline.
- **palladion-l4, `edit`:** takes 4 and 5 are the baseline (the six rows within 6.1%), reported from take 5. Three to
  five of the six rows are over the stolen-time line in each take (up to 18 ticks a second over a 5-second row).
  Three rows are void in both baseline takes and are reported under rule 6 from the less disturbed one, with its
  rate: `foundation_seams`' curve edit and `expr_surface`'s ExprIR edit from take 4 (11.3 and 10.6 ticks a second),
  `vertex_form` from take 5 (1.4). No row is wide inside in both takes, so a wide one stands (rule 5). Takes 1 to 3
  differ from take 5 by up to 13.6%.
- **palladion-l4, `sweep`:** three takes, no row void, and no cell reproduces: a cell's cold-write cost moves
  between about 2.9 and 10.4 ms a frame from take to take, with validation on or off, and in each of the four tables
  (two scenes, validation off and on) the lowest cell is a different one in all three takes. The L4 does not rank the cache's defaults; the mini's cells agree within 6.5% between its takes and show the
  same trend in both.
- **mini, every set:** two takes, and every figure the plan reports within 10%: `w3d`'s ms a frame within 0.6%,
  the edit loop's median total 1.0%, the expression medians 5.3%, the `sweep`'s cold cells 6.5%, the four cost
  figures of `fixture` 6.9%, `media`'s end-to-end rate 8.0%. Fields the plan does not report differ more and are not
  claimed: the `sweep` files' own GPU-only figure 10.8% (the cost rows are reported from `fixture`), `media`'s CPU
  columns up to 16.6%, one delivery figure in the cost tool's hit breakdown 37%. The load at a row's start is below
  4.4 by the marks and below 6.2 by every figure in the committed files, under rule 4's 8, so none is void. The `fixture` takes there hold edit rows of the no-bytecode kind too (row medians of 0.53 to 0.70 s), kept the
  same way.

Run 6. On palladion-l4 the clip is byte for byte the one the owner accepted on 2026-12-09 (sha256 51fa21d8…,
594,370 bytes, 496 frames), though the package hash and the render epoch have moved since. On the mini the bytes
differ, as the encoder's setting has changed since (`K7.b`), and the decoded frames agree with the accepted clip's
at a PSNR of 59.9 dB or more in every frame (median 60.4) and an SSIM of 0.99983 or more. The clips and their
comparison are not committed.

Runs 5 and 7 are taken with the landing that closes `C1` and recorded in the plan.
