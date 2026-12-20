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

## Plan — after form 2 lands and the Yield gate closes

Have needplan::stallGroups return each group's holders under its closed obstacles. Production can then retire the
Rules::adjust observer. The model must keep deriving eligibility independently from its own state, never from
that output, so the differential can detect a wrong holder set.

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
