# Does a cache pay for an edit with no new pictures to draw?

A deliberately favorable test for the cache. The [native alternate
cut](../../examples/circle_area/unroll.py) anchors the circle opening
to an existing narration word. The only revision is `--late`: the cue
moves from “Unroll” to “thin”. This is one short development sequence
from an existing project, not another independent origin. Locked
speech sets the timing; **the encoded files are silent**.

## Before the hardware comparison

The [CPU build](cue.json) records both verified packages on Linux at
schema 34, identical on `00dfd10e4` and the updated `f5aa20fed` authoring
tree. Each is 331 positions
at 30 Hz. The solved opening moves from [70, 124) to [92, 146).
Including the endpoint, all 55 poses have the same ordered one-step
keys. Positions 71–145 change at the same index; no distinct key is
new. Both versions have 104 distinct keys in 104 runs. CPU keys do
not establish device cache hits.

```sh
# Requires the existing circle-area blob from ci/blobs/k9.json. No synthesis.
tools/env python3 -B -m perf.c11.cue
tools/env python3 -B perf/c11/bench.py revision-spec palladion-l4-spot2 unroll \
    master-1080p --verified-original
```

In both booked jobs use `pilot.py --workload unroll --preset master-1080p
--height 1080` with the existing `ci/blobs/k9.json` manifest. Append
`--decode-quality` to `c11-revision-check` only. The timed job runs
under `tools/measure --quiet-gpu` after that check passes.

Test on one NVIDIA L4 at 1920×1080, one step, hardware HEVC. Start each
take with an empty private frame cache and a fresh private daemon;
keep them for the edit. Rotate and reverse all three arms, six takes
each. No filesystem or driver cold-start claim.

| Arm | Original | Edit |
|---|---|---|
| redraw | cache off | cache off |
| seed-redraw | populate the cache | ignore the cache |
| seed-read | populate the cache | read only |

Primary comparison: **redraw vs seed-read**, original plus edit through
both file closes, summed within each take before pairing. Predict redraw
will win: every prior key may hit, but storing 104 full RGBA frames
(862,617,600 bytes of cache readback at 1080p) and then reading from
the disk cache (possibly served from memory) need not be cheaper
than drawing this simple scene. This is a
directional prediction, not a time estimate. Charge the excess cost of
the predicted arm in seconds if the mirrored differences resolve a
winner; otherwise report an unresolved choice. Keep the three paired
differences visible. Do not use only the edit to declare a winner.

Secondary comparison: seed-redraw vs seed-read **on the edit**, after
both paid to populate. Also compare the original with and without
cache writes. An earlier [Metal diagnostic](https://github.com/SSFSKIM/Palladion/pull/575)
measured warm encoder jobs, not complete file time, and informed the
choice of case. It is not a matched control on this machine.

Require both frozen Linux package hashes and check the moved sequence,
changed positions and key counts on the device in every arm. Require
observed first-use hits on every distinct revision key and
zero renders in the read-only edit. Keep a failure of that premise
visible; do not score a partial-hit sitting as this experiment.
The existing write-cache comparison deliberately requires observed
writes on both calls. With no new draws the second call cannot
demonstrate writes by its readbacks, so it does not enter this plan.
No other workload changes policy.

As in the [revision pilot](README.md#one-paired-revision), check the
same packages, ordered device keys and decoded output for each version
across arms. Keep per-file identities, stage counters, decoded quality
against each version's staged NV12 and one separate original through
verification. Report a refused run, not its best prefix. No timing from
the check or CPU build belongs in the result.
