# C12 N3 harness-wait: timed figures outside a take

The rule (e4, 2026-12-20): every timed figure the harness under `cpp/graph/check` prints or persists comes from an accepted take (`take.h`), with every check of its validity made inside the take's function. A figure may run outside a take only if the code that consumes it shows it never reaches anything printed or persisted. This ledger lists each such figure, and the consumer line that proves it. Paths are relative to `cpp/graph/check/`, at the commit that adds this file.

## Outside a take, proved by their consumers

| Figure | Where it is made | The consumer line that proves it |
|---|---|---|
| `Outcome::timed[].measured_ns`, a `timed` bracket's interval | `harness.cpp:534` | Its only reader is `check_test.cpp:162–171`, which reads `passes`, `estimated`, `label` and `estimate_ps` of each `TimedNode`, never `measured_ns`. No other code reads `Outcome::timed` (grep `\.timed\b` over `cpp/`: every other hit is `memory::Plan::timed`, a list of steps). |
| `Admitted::waited_ms`, an admission's wait | `frame_admit.h:401` | It has no reader: grep `\.waited_ms\b` over `cpp/` finds only its assignment at `frame_admit.h:401`. |
| `Outcome::gpu_ns`, `gpu_span_ns`, `record_ms`, made by every `execute` | `harness.cpp:557`, `:576`, `:486` | They are read only at `cost_runs.cpp:121–123`, inside the take at `cost_runs.cpp:103`, whose function rejects a sample whose segments were not all run and timed. No other code reads them (grep `\.gpu_ns\|\.gpu_span_ns\|\.record_ms` over `cpp/`). |
| `Pool::ms`, the thread pool's wall | `salt.cpp:328` | It is read only at `cost.cpp:1007` and `:1012`, inside the creation take at `cost.cpp:1000`. `graph_check.cpp`'s validated pool no longer prints its time. |

## A budget, not a timing

| Figure | Where | What it is |
|---|---|---|
| The calibrate-filter warm-up's `budget_used_ms` | `calibrate_filter.cpp:301`, printed and persisted at `:326` and `:340` | The wall time since the warm-up began, with every round's waits for room and retakes included. It bounds the loop (`:311`, `:318`). It is printed as the budget used and labelled "not a timing". No fit or verdict reads it. |

## Open: wait accounting (not an exemption; it needs a ruling)

| Figure | Where | Why it is neither taken nor provably unprinted |
|---|---|---|
| The room waits' durations | `frame_admit.h:147`, summed in `RoomWaits::ms` and printed by `roomWaitsLine` (`frame_admit.h:97`) through `graph_open.h:49`; also in a failed wait's message (`frame_admit.h:257`) | It is the duration of the waits themselves, the very thing a take voids, not a measurement of work, so a take cannot hold it. It is printed as the account of the waits a run met. |

## Moved into takes by this branch (for the record)

- **Creation and library walls, as creation takes** (`cost.cpp`, `take_creation`). These admit no frame, so their waits are 0, and they are never re-taken:
  - the `Pipelines::warm` walls of the class, cache and cold-cache arms, and the warm-again wall;
  - the pool wall;
  - the text-to-library and library-from-data walls (Apple only).
- **stampgaps executions:** `Arm::each` and `Arm::once` in `stamp_gaps.cpp`, the control probe's median included. Rows and submission feedback stay with each attempt. A discarded attempt's stamps still count in `stamp_seq`.
- **Timestamp arm, `run_arms.cpp`:** the per-dispatch and run executions, and the oracle. A lost stamp fails the attempt inside its take by the count rule (`unanswered_error`), so a wait cannot void it into a clean retake.
- **calibrate-filter:** every execution, the submission pairs, the filler walls and the cold point. salt's first run is a `ColdSample`.
