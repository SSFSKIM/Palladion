# C12 N3 harness-wait: timed figures outside a take

The rule (e4, 2026-12-20): every timed figure the harness under `cpp/graph/check` prints or persists comes from an accepted take (`take.h`), with every check of its validity made inside the take's function. A figure may run outside a take only if the code that consumes it shows it never reaches anything printed or persisted. This ledger lists each such figure, and the consumer line that proves it. Paths are relative to `cpp/graph/check/`, at the commit that adds this file.

## Outside a take, proved by their consumers

| Figure | Where it is made | The consumer line that proves it |
|---|---|---|
| `Outcome::timed[].measured_ns`, a `timed` bracket's interval | `harness.cpp:534` | Its only reader is `check_test.cpp:162–171`, which reads `passes`, `estimated`, `label` and `estimate_ps` of each `TimedNode`, never `measured_ns`. No other code reads `Outcome::timed` (grep `\.timed\b` over `cpp/`: every other hit is `memory::Plan::timed`, a list of steps). |
| `Admitted::waited_ms`, an admission's wait | `frame_admit.h:403` | It has no reader: grep `\.waited_ms\b` over `cpp/` finds only its assignment at `frame_admit.h:403`. |
| `Outcome::gpu_ns`, `gpu_span_ns`, `record_ms`, made by every `execute` | `harness.cpp:557`, `:576`, `:486` | Printed only from an accepted take: `cost_runs.cpp:121–123` read the outcome the take at `cost_runs.cpp:103` accepted (its function, `:103–112`, rejects a failed sample and one whose segments were not all run and timed); the guard is `cost_runs.cpp:116–117` (`ASSERT_TRUE(taken.value)`, then `*taken.value`). The other readers are trace-test reads, which print nothing: `check_test.cpp:1177` (asserts `record_ms > 0`) and `check_test.cpp:1265–1266` (the synthetic completion intervals). No other code reads them (grep `\.gpu_ns\|\.gpu_span_ns\|\.record_ms` over `cpp/`). The publication rule covers the figures the harness prints or persists; a GoogleTest assertion that fails prints its operands as a red test, not a published figure. |
| `Pool::ms`, the thread pool's wall | `salt.cpp:328` | Checked inside the creation take's function at `cost.cpp:1007` (the function is `:1000–1009`); printed only from the accepted value, guarded at `cost.cpp:1010–1011` (`ASSERT_TRUE(pooled.value)`, then `*pooled.value`) and read at `:1012`. `graph_check.cpp`'s validated pool no longer prints its time. |

## A budget, not a timing

| Figure | Where | What it is |
|---|---|---|
| The calibrate-filter warm-up's `budget_used_ms` | `calibrate_filter.cpp:301`, printed and persisted at `:326` and `:340` | The wall time since the warm-up began, with every round's waits for room included. It bounds the loop (`:311`, `:318`). It is printed as the budget used and labelled "not a timing". No fit or verdict reads it. |

## Diagnostics: elapsed room-handling time, labelled, printed (e4's ruling, 2026-12-20)

These are durations of the harness's own room handling, not of work. `RoomWait::ms()` measures from the helper's construction, so it includes the retried call that succeeds after a wait, and an immediately refused growth with no rounds still reports its elapsed time. They stay printed, and both printed texts label them as elapsed room-handling time, a diagnostic, not work time.

| Figure | Where it is made | Its readers |
|---|---|---|
| The room waits' total, `RoomWaits::ms` | summed at `frame_admit.h:149` | `roomWaitsLine` (`frame_admit.h:95–103`, "ms of elapsed room-handling time in all (a diagnostic, not work time)"), printed by `printRoomWaits` (`graph_open.h:49`) from `RoomWaitsAtClose` (`graph_open.h:55`), which every device opened through `framePoolCase` (`graph_open.h:63`) or `PLD_GRAPH_OPEN` (`graph_open.h:84`) carries |
| A failed wait's duration | `RoomWait::ms()` in `RoomWait::failure` (`frame_admit.h:254–264`, "ms of elapsed room-handling time over N rounds, a diagnostic, not work time") | The error string of the call that failed. `failure` is called at `frame_admit.h:197`, `:198`, `:219`, `:239`, `:242` and `:319`, and the error reaches only a failure message (a take that gets it fails by name), never a figure |

## GPU sitting watch (stated limits: no CPU test reaches these)

The trace device's timestamps always increase, so only a GPU sitting can show the following. A wait for room is no longer on this list: `AWaitForRoomFailsATimedExecutionOnlyWithoutValidation` (`check_test.cpp`) makes the oracle and a chain wait on the trace device, against a full frame pool.

- **The oracle with validation on** (`GraphCheck.Runs`). Its intervals are not judged, so the count rule is off (`run_arms.cpp`, `required`), and unanswered dispatches are reported as "not timed". This is by design, not a regression.
- **A zero on a work bracket.** A work bracket's zero-length reading is a named error (`take.h`, `BracketKind::Work`), and an empty bracket's zero is accepted. The trace device never answers two equal stamps, so a misclassified call site would show only on hardware that does.

## Build: pld_loop_engine

pld_loop_engine fails identically at base 8c9fcaa5c. The branch sits on #455's GPU API, and main's loop is not ported to it until the pair (#588) lands; it is not this branch's change.

The compared errors are the same files, lines and messages at base 8c9fcaa5c and at head b399a565f (eng1, 2026-12-20). Since b399a565f the branch changes nothing under `cpp/render` or `cpp/gpu`, and nothing under `cpp/render/loop` since 8c9fcaa5c. All are in `cpp/render/loop/src/engine.cpp`:

- `:489:55`, `:489:106`, `:491:41`, `:491:92` and `:968:83`: no member named `roomEpoch` in `palladion::gpu::Budget`;
- `:490:14`: no viable conversion from `Reclaimed` to `const bool`;
- `:815:22`: no member named `never` in `palladion::gpu::Admission`;
- `:822:29`: no member named `roomEpoch` in `palladion::gpu::Admission`;
- `:933:43`: no member named `roomEpoch` in `palladion::gpu::ResidentRange`;
- `:968:47`: no member named `roomEpoch` in `palladion::gpu::Staged`.

## No retakes (closes the open item)

`take()` runs a sample once. A sample whose frames waited for room fails its arm by name, but only on a device that runs without validation (`harness.h`, `timed_waits`): under validation no time is judged and a wait changes no result, so the run passes and the room-waits line tells of the wait. Before, it was voided and taken again, at most three times, and a check that failed in the voided attempt could be hidden behind a clean retake (logged on #2: https://github.com/SSFSKIM/Palladion/issues/2#issuecomment-7897240994).

The rule was to decide on data: how often a take voids, from the room-wait diagnostics.

| Machine | Job, at `0d4f33411` | Devices opened | Room waits | Voided takes |
|---|---|---|---|---|
| L4 | `graph-cost`, run 1 | 41 | 0 | 0 |
| L4 | `graph-cost`, run 2 | 41 | 0 | 0 |
| mini | `graph-cost` | not measured | not measured | not measured |

So the decision rests on the L4 alone. On the mini no run got into the machine's queue, and none is waited for: if a sample there waits for room, this rule fails its arm by name, so the mini's first timed run shows it.

Two samples have no figure when they waited, and fail nothing, because both are only reported: salt's cold first run (`ColdSample`) and calibrate-filter's cold point (its line says "refused" and why). A failed warm-up round of calibrate-filter now fails the arm, and no point is measured: with no retake, one wait there would leave the sweep on a device that was not warmed.

## Moved into takes by this branch (for the record)

- **Creation and library walls, as creation takes** (`cost.cpp`, `take_creation`). These admit no frame, so their waits are 0:
  - the `Pipelines::warm` walls of the class, cache and cold-cache arms, and the warm-again wall;
  - the pool wall;
  - the text-to-library and library-from-data walls (Apple only).
- **stampgaps executions:** `Arm::each` and `Arm::once` in `stamp_gaps.cpp`, the control probe's median included.
- **Timestamp arm, `run_arms.cpp`:** the per-dispatch and run executions, and the oracle. A lost stamp fails the attempt inside its take by the count rule (`unanswered_error`).
- **calibrate-filter:** every execution, the submission pairs, the filler walls and the cold point. salt's first run is a `ColdSample`.
