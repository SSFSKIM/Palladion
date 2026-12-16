# One-frame edits with very different consequences

Count changes by **content and solved beat**, not by position alone.
These are CPU observations with the SDK, solver and evaluator of
`9cab1df93`. They are not renderer timings, observed cache hits, proof of
stream copy or measurements of visual differences.

## Insert and delete early

```sh
tools/env cmake --preset release
tools/env cmake --build --preset release --target pld-ir
tools/env python3 -B perf/c11/retime.py
```

The [fixture](retime.py) has four beats at 60 Hz: hold a marker for 30
positions, move it up for 60, across for 90 and fade for 60. Insert or
delete one position in the opening. Use the actual solved boundaries;
build and verify each package, then evaluate every snapshot in both
orders with self-check on. Pair only like shutter counts.

Three controls:

- **Local:** the moves and fade use time relative to their own beat.
  Moving the beat intact preserves its complete sequence.
- **Fixed cue:** constrain the end of the second move to three seconds.
  The solver shrinks or stretches it to 89 or 91 positions. The first
  move still shifts intact. The fade starts at its original position.
- **Scene clock:** as in local, but fill opacity also depends on absolute
  time. Moving a beat changes the marker's appearance. A cache keyed
  only by beat identity or local time would miss this change.

| Edit | Mismatches by index | Positions in unmatched beats | Distinct new keys |
|---|---:|---:|---:|
| Local +1 | 210 / 211 | 31 | 0 / 0 |
| Local −1 | 209 / 210 | 29 | 0 / 0 |
| Fixed cue +1 | 149 / 150 | 120 | 88 / 89 |
| Fixed cue −1 | 150 / 151 | 120 | 90 / 91 |
| Scene clock +1 | 210 / 211 | 241 | 210 / 211 |
| Scene clock −1 | 209 / 210 | 239 | 209 / 210 |

Pairs: **one / eight shutter steps**. Index misses count positions in
the edited output without an equal key at the same index in the original,
including an added tail but not charging a deleted tail. One sample can
still match the original start of a retimed move; the remaining shutter
samples distinguish its changed progression.

For a fixed render preset, epoch and encode preset, consider one candidate
chunk per beat. An exact ordered sequence present anywhere in the original
is reusable in this model. A changed sequence needs encoding even if all
its pictures already exist. The distinct new keys are the minimum fresh
picture evaluations under ideal retention and reuse. Real boundaries,
eviction and the cost of loading and storing pictures matter too.

This isolates the time behaviour behind the [Phase 1 incremental-render
fixtures](../../docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md).
The beats have fixed durations or a synthetic cue, not independently locked
speech. The full check still needs the new path's render keys, actual
encoded chunks, frame-cache work, continuous rebased timestamps, audio
and the assembled result.

## What the delivery pilot can exercise

Separately, the two existing [revision cases](revision.py) keep duration
fixed. With private build-only daemons, run both versions of each trusted
example through `scene.py --build --preset master-1080p --no-cache`, then
`pld-ir verify` and `pld-ir keys ... --steps 1` forward and with `--reverse`.
Original and edit share one daemon per scene. Both directions agreed for
all four packages. No sheet, device, rendering or encode required.

| Example | Positions | Original distinct / runs | Edited distinct / runs | Changed at index | Shared distinct | New distinct |
|---|---:|---:|---:|---:|---:|---:|
| vertex_form | 522 | 486 / 487 | 487 / 487 | 131 | 391 | 96 |
| expr_surface | 540 | 540 / 540 | 540 / 540 | 540 | 0 | 540 |

The rider's final target changes from −1.9 to −1.5, affecting positions
391–521 inclusive. The unchanged prefix gives the cache ample opportunity.
The original also visits one key nonconsecutively, so adjacent reuse
alone cannot achieve the distinct count. Changing the ripple coefficient
from 3.0 to 3.1 shares **no** frame keys. A favourable outcome for the
late edit cannot establish that writing every frame is economical for an
expression rewrite. Compare original plus revision wall times and real
readbacks, not just the second invocation or a hit fraction.
