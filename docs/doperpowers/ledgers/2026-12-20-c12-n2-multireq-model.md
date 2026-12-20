# C12 N2 — the room model's call family

## Answer-level differential, historical controls

On palladion-eng1, the same new call model and differential in the core test, with no other change to each red tree.
The selected histories use public calls on the trace device; no production probes were added. Read 1's old header
has no Reserved stop, so only there the unused Reserved arm was compiled as Made. That test uses neither stop.

| RoomDifferential case | Red tree and reason | Red diagnostic | Green with only the fix's core.cpp diff applied |
|---|---|---|---|
| Read1Finding2 | ac2abfcd3, before c6820e65c (already fixed by f5f2d85ce) | read 1 #2 stale registration step 4 callback for growB: expected 100, got 0 (refused vs no callback) | c6820e65c: [ OK ] RoomDifferential.Read1Finding2 |
| Read5A | 176eaf348, after 20ecc0fad introduced it and before 705268217 | read 5 A stream step 2 finish: expected Wait(Device), got Wait(Budget) | 705268217: [ OK ] RoomDifferential.Read5A |
| Read5B | f5f2d85ce, the pre-wave head, still routing a cut through the stall judgement | read 5 B stream step 4 finish: expected Wait(Bound), got AHolderEnds | 29b805ebd: [ OK ] RoomDifferential.Read5B |

The full differential at f5f2d85ce was green on Read1Finding2, Read5A and SecondRequest. Besides Read5B it caught:

| Finding | Red diagnostic | Fix |
|---|---|---|
| D14 | D14 cut then retry step 2 finish: expected Wait(Bound), got Never | 68fa9bd03 |
| Read 4 #2 | grow while told step 6 stream: expected Wait(Budget), got AHolderEnds | 58a8c8ca0 |
| Read 4 #3 | end during own call stream device step 2 finish: expected Never, got Wait(Device) | 20ecc0fad |

At 8c9fcaa5c: [ OK ] RoomDifferential.D14, Read5A, Read5B, Read1Finding2, GrowWhileTold, EndDuringOwnCall,
SecondRequest. [ PASSED ] 7 tests.

Replay excludes two makers sharing a global stop, holds without a named stop (including callback detachment and
backend free/ack batches), and abstract loans, aggregate readbacks, readmissions and creations whose size classes,
packing or retirement would change the history. These are limits of replay, not exclusions from the byte model.

## Model and production answers

| Case | Observed difference | Differential rule |
|---|---|---|
| D14 | The old byte model answered Never from a placement's saved need. Production at 8c9fcaa5c answered a runnable Bound ticket, then Never on retry. | Compare both answers. The model now judges finality only on retry. |
| Direct Y8 | Mutation 19 removed the cut's judgement. With two direct grows and no Frame tickets, no retry is owed and the circle goes silent. | Red: `Y8 direct grows: stalled group without exactly one report`. Production refused B at the child cut in both registration orders. |
| Alternating region sizes | Production and the unmutated model gave only the Normal refusal an immediate recovery call. Mutation 2 gave three extra calls; both model histories made three gated attempts. | Allowed: gpu.h, whenRoom, “a spurious one is allowed”. Same-size retry stays held, different size is an arrival. No second gated attempt by a contender between changes. |

A successful registration allows one early call on either side. No call is allowed before registration and exactly
one must have arrived by the first modeled room or report event. At 411e48194 with b000d2741 joined,
[ OK ] RoomDifferential.DirectGrowsAtChildCut and [ OK ] RoomDifferential.GatedRecoveries. Dropping the required
callback (driver mutation 76): `gated recoveries step 1 callback for registerA: expected 1, got 0 (missed required wake)`.
The inherited-obstacle case checks C's next placement too: an optional early call cannot hide EndThisFrame.

## Yield and report controls

At c98abb6f9, `inherited obstacle step 4 callback for registerC: expected 0, got 1`. With f12161b25 joined,
[ OK ] RoomDifferential.InheritedObstacle and [ OK ] RoomDifferential.InheritedCircle, 33 tests passed
(RoomDifferential and Yield). Removing just the call to WaitBook::parked in production turned the two-holder
case red: `two parked stream step 3 callback for registerB: expected 1, got 0`; restored:
[ OK ] RoomDifferential.TwoParkedYieldingHolders.

At model digest `762b65faa1f52a53` the gate sample was green: 8 units, 1,882 worlds, 62,784,136 states,
237,299,438 transitions. The call programs alone: 30 worlds, 5,492 history prefixes, 5,462 transitions,
1,552 complete schedules. New controls at that digest (the diagnostic for the named property, not necessarily
the first property to fail):

| Mutation | World | Red as |
|---|---|---|
| 62 | D14 | placement cut answered Never from a saved charge |
| 63 | T63 | A has no path to a wake or its frame's end |
| 64 | two parked stream | stall report counts an unparked yielding holder |
| 65 | two parked stream | two registered holders asleep without a stall report |
| 66 | mixed park stream | youngest overall displaced a parked yielding frame |
| 67 | park with growth | second victim before the reported frame ended |
| 68 | two parked stream | reported holder lost EndThisFrame |
| 69 | stale park | stale ticket parked a new refusal |
| 70 | lone impossible pass | a served fresh make failed to clear the pass lineage |
| 71 | inherited obstacle | second victim before the reported frame ended |
| 72 | two parked stream | stalled group without exactly one report |
| 73 | T73 | expected exactly one report or an all-deficit deferral |
| 74 | T74 | silent or multiple reports in a remainder after an end: arrive(A) arrive(B) arrive(C) ends-own(A) grow(B) |
| 75 | inherited circle | stalled group without exactly one report |

Seeded three-owner probe (sample, seeds 1–12 × 250): 2,569 worlds closed, 590,131,337 states,
2,558,638,032 transitions. Skipped 431 (419 beyond three million states, 12 beyond the slots);
at most 42 skipped in a unit.

## First closure and stamp (before direct Y8 and alternating sizes)

At `762b65faa1f52a53`, 184 green markers: 170 single-request classes (17 individual programs and
153 unordered pairs), one `calls.done` for all 30 call programs, one `named.done` covering 142 runs with
red forms, and 12 probe markers. The stamp's first line totals classes, calls and probe; named runs are
separate (48,324,575 transitions). The stamp step accepted those markers.

```text
fnv1a64 762b65faa1f52a53 classes 170 worlds 51055 states 2933329466 transitions 11960180721 perclass 17e774d40d89418b
named: 142 worlds (fourth and their red forms), 12683065 states
probe: seeds 1-12, 250 worlds each: 2569 run, 431 skipped (419 past 3000000 states, 12 past the slots), 14.4% skipped; smaller probes (over a third skipped): none
calls worlds 30 states 5492 transitions 5462 quiescent 1552 sleepers 0 publications 0 largest 545 entries 0 cpu 0.0
```

## Earlier mutations, rerun at the first digest

First failing named world and property per mutation. Together with 62–75 above: 69 red; the same six
exceptions as #455 were green (not caught). None is new. Their status in
[#455's body](https://github.com/SSFSKIM/Palladion/pull/455), under “Mutations 1–61”:

> - 2: redundant, absorbed by the lineage;
> - 8 and 48: retired;
> - 19: redundant by argument (below);
> - 47: redundant by argument (below). It is green under the probe too;
> - 56: green by construction, held by `Budget.AnOlderGrowthIsServedBeforeYoungerOnesThatArriveAfterItAndWouldFit`.

| Mutations | World | Red as |
|---|---|---|
| 1 | cap-1 speculative never | cycle |
| 3 | cap-1 speculative never | never |
| 4 | M5 the commit's sample | strand |
| 5 | M2 permanent cut | terminal |
| 6 | placement: extra credit refused before its claim | strand |
| 7 | placement: a local deficit and the recording's own unwind | cycle |
| 9, 11 | B1 | strand |
| 10 | S12 a blocked loan holds the device | never |
| 12 | G1 back to Normal under a gated call | never |
| 13 | G2 a placement waits on its own frame | terminal |
| 14, 15, 29, 41 | T73 deferred grow must report | terminal |
| 16 | E16b a resize publishes beside a frame on credit | terminal |
| 17 | E17s a speculative free's completion closes a stall after a hold's drop | terminal |
| 18 | T74 end at deferral leaves two | terminal |
| 20, 30, 33, 34, 35 | S1 two frames wait on the device each other holds | cycle |
| 21, 28 | S4 self-block, a block in the loan | terminal |
| 22 | S3' the loan circle, blocks in the loans | never |
| 23 | S8 device, growth and credit | never |
| 24 | Y4 a circle on a child's limit beside a loop under its sibling | never |
| 25, 50 | S1 two frames wait on the device each other holds | never |
| 26 | placement: extra credit refused before its claim | never |
| 27 | placement: the readback top-up | never |
| 31 | N4 a record-time refusal alone | cycle |
| 32 | Z1 two resizes, the first refused | terminal |
| 36 | S2 two frames wait on credit each other holds | never |
| 37 | cap-1 speculative never | gate |
| 38 | B2 | never |
| 39 | R1 a record-time refusal gates the device | strand |
| 40 | B3' a claim handed back idle, then trimmed, a creation the loser | strand |
| 42 | S1 two frames wait on the device each other holds | terminal |
| 43 | E43 a retry before the release it waits on is acknowledged, an admission | never |
| 44 | T73 deferred grow must report | never |
| 45 | L3 a lineage presented across a different shape | never |
| 46 | M5 the commit's sample | never |
| 49 | Y2 a circle on the root's credit beside another root's loop | terminal |
| 51 | Y4 a circle on a child's limit beside a loop under its sibling | terminal |
| 52 | Y5 two frames each waiting alone under its own child | never |
| 53 | Y1 the crossing circle, the device and the root's credit | terminal |
| 54 | cap-1 speculative never | terminal |
| 55 | I2 two frames at the pool's bound beside an idle chunk too small to cover it | terminal |
| 57 | Y6 a growth circle across a child's limit and its root's | terminal |
| 58 | P1 an unclaimed gated make behind a growth refused by a cut | strand |
| 59 | O2 a placement whose credit fits held behind a growth under their child | terminal |
| 60 | T74 end at deferral leaves two | never |
| 61 | E17 a speculative free's completion closes the stall | never |


## Model-only head cb91fe5ae

184 green markers (170 byte classes, all 32 call programs in one marker, all named runs in one marker,
12 probe units). Direct grows make 19 red; 2 remains green for the reason above. The stamp step wrote:

```text
fnv1a64 93a683d329734c31 classes 170 worlds 51057 states 2933329493 transitions 11960180746 perclass eb937eef4bd250e2
named: 142 worlds (fourth and their red forms), 12683065 states
probe: seeds 1-12, 250 worlds each: 2569 run, 431 skipped (419 past 3000000 states, 12 past the slots), 14.4% skipped; smaller probes (over a third skipped): none
calls worlds 32 states 5519 transitions 5487 quiescent 1555 sleepers 0 publications 0 largest 545 entries 0 cpu 0.0
```

## Closed-obstacle holder set, 363d04bae

Mutation 77: in the final closure's link loop, mark the requester instead of each holder of the closed scope.
The old observer is absent. Neither model reads the returned bit. With the mutation, both the independent
call model and the production traces rejected the report:

| Test | Red diagnostic |
|---|---|
| RoomDifferential.InheritedCircle | inherited circle step 4 stream: expected Wait(Growth), got EndThisFrame |
| RoomDifferential.InheritedObstacle | inherited obstacle step 6 stream: expected Wait(Growth), got EndThisFrame |
| Yield.AnInheritedObstacleDoesNotMakeAnOutsideFrameAVictim | the same stall picked a second victim outside its closed child |
| Yield.AnOutsideParkedFrameLeavesTheHoldersOwnReportIntact | C was told to end |

Restored: all 17 Yield traces and all 18 differential cases passed, including the empty frame, fallback
exclusion, both orders of direct growth registration, the gated recovery comparison and byte-family replay.

Stamp step at 363d04bae: all 184 markers green (170 byte classes + one for 32 call programs + one named +
12 probe units). The per-class counts digest is unchanged from cb91fe5ae.

```text
fnv1a64 80a29d19a8d303b7 classes 170 worlds 51057 states 2933329493 transitions 11960180746 perclass eb937eef4bd250e2
named: 142 worlds (fourth and their red forms), 12683065 states
probe: seeds 1-12, 250 worlds each: 2569 run, 431 skipped (419 past 3000000 states, 12 past the slots), 14.4% skipped; smaller probes (over a third skipped): none
calls worlds 32 states 5519 transitions 5487 quiescent 1555 sleepers 0 publications 0 largest 545 entries 0 cpu 0.0
```

Core 407 passed (the two opt-in CPU scheduling death tests skipped; model run separately, stamp guard excluded
pending the stamp). Lifecycle 73 passed, proof set 60 passed. Mutation 76 still red:
`gated recoveries step 1 callback for registerA: expected 1, got 0 (missed required wake)`.

All 75 numbered model controls reran at this digest. For 1–61 the only change to the first table was 19:
`calls: Y8 direct grows: stalled group without exactly one report`. The controls 62–75 stayed red, including
the ticket and closure checks as distinguished above. With driver 76 and holder-set 77 the count was
72 red out of 77. The five exceptions were 2 (observable optional calls only), 8 and 48 (retired), 47
(redundant by argument) and 56 (held by trace).
