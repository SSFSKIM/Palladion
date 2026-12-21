# Does a cache pay for an edit with no new pictures to draw?

**Redraw won even after the original had already paid for cache writes.**
In every read-only edit all 104 distinct keys hit and no new frame
was drawn. Reading still cost an extra 232–323 ms through edit file
close. The hit rate alone cannot choose the delivery route.

A deliberately favorable test for the cache. The [native alternate
cut](../../examples/circle_area/unroll.py) anchors the circle opening
to an existing narration word. The only revision is `--late`: the cue
moves from “Unroll” to “thin”. This is one short development sequence
from an existing project, not another independent origin. Locked
speech sets the timing; **the encoded files are silent**.

## Result, 2026-12-21

[Receipt](cue-run/receipt.json) and [score](cue-run/score.json).
One exclusive sitting on the replacement `palladion-l4-spot2`,
one boot for validation and timing. All 18 takes retained and
strictly collected. Same inputs, device key sequences and decoded
outputs across arms for each version; even the container hashes
matched. Each file has 227 adjacent source holds. At every one the
HEVC decode changed at least one sample from the previous position.

| Route, original → edit | Typical pair, s | Six pairs, s | Positions/s |
|---|---:|---:|---:|
| Redraw → redraw | 3.077 | 18.416 | 215.68 |
| Write → redraw | 3.424 | 20.547 | 193.31 |
| Write → read | 3.691 | 22.154 | 179.29 |

Typical = median of three mirrored means. Rate = 3,972 positions /
elapsed across all six pairs, including startup and holds. It is not
the number of distinct pictures divided by an isolated device time.

| Difference in ms, candidate minus control | Rotation 1 | Rotation 2 | Rotation 3 |
|---|---:|---:|---:|
| Write vs redraw on original | +308 | +423 | +357 |
| Same write in the two seeded arms | −14 | −36 | +24 |
| Redraw edit after write vs after redraw | −14 | +2 | −11 |
| Read vs redraw on edit after write | +323 | +232 | +273 |
| Both files: write then read vs redraw twice | +603 | +621 | +644 |

The two same-policy controls did not resolve a direction. The two
changed operations did. The median paired excess was 621 ms for both
closes (zero regret for the frozen redraw prediction). On the edit
alone, after seeding, typical times were 1.303 s to redraw vs 1.576 s
to read. Writing the original required 862,617,600 readback bytes;
the edit required none. These measurements don't identify transfer,
decode or other cache work as the sole cost. They do not price memory
reuse inside an already running renderer.

The separate original-only probe took 1.762 s through close and
8.402 s through verification, from the same start. All 16 validation
windows passed against staged NV12, minimum plane PSNR 56.74 dB and
maximum sample difference 24 codes across both files
([per-position data](cue-run/frames.json.gz)). Not an audio, whole-clip
quality or device-only speed claim.

A separate [software reconstruction control](cue-run/reconstruction.md)
found changes in decoded samples up to eleven frames **before** the
first edited source position. The L4 record cannot determine whether
that also happened in its prefix.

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

## Scoring the booked comparison

Only after strict collection at `1859df3dd` and the offline revision
archive join, run:

```sh
tools/env python3 -B -m perf.c11.cue_score "$ARCHIVE/receipt.json"
```

For each rotation average the two mirrored times per arm. Report the
three differences (second arm minus first, in rotation order). A tie
or mixed signs leaves the choice and regret unresolved. Otherwise
charge redraw the positive part of the median paired excess over
seed-read. This need not equal the difference of the two arms'
individual medians. Use all six takes, even a stall, for the aggregate
elapsed time and delivered rate.

The secondary differences explain the primary one without adding
unrelated clocks. In each rotation, seed-read minus redraw through
both closes equals:

- `write_first`: seed-redraw minus redraw on the original;
- plus `same_write`: seed-read minus seed-redraw on that same write
  operation (a control for variation);
- plus `redraw_after_write`: seed-redraw minus redraw on the edit
  (same edit policy but different preceding work);
- plus `read_edit`: seed-read minus seed-redraw on the edit.

Do not add the four medians. The control and the preceding work can
matter even when the two edit invocations have identical flags.
