# Which revision will cost more to deliver?

**Frame count and key runs put these two movies in opposite order.**
Worked lasts 60 seconds; Gears lasts 53.53. But Gears has 1,389 runs
of identical adjacent frame keys against 925 in Worked, even after the
[release pauses](README.md) are restored. Each shot is from the same
unfiltered chapter draw. Neither has delivery measurements here.

## What we learned from the two prior deliveries

Use the [Noto Serif repeats](../../screen30/noto/README.md), not the
original 60 Hz lessons. Predict one from the other in both directions.
All four prices per shot use the same order: redraw original, redraw
edit, write-cache original, write-cache edit. Take the arithmetic mean
of each file clock across its four takes. For a target file:

- **Positions:** scale that mean by target/source positions.
- **Runs:** instead scale by the ratio of the corresponding CPU key
  runs, counting the first frame. A return after an interruption is
  another run even if the key is already in the cache.
- **Staged:** scale only the measured client encode call by that run
  ratio. Add the source wall time outside that call unchanged. This
  leaves 1.43–1.72 s fixed per file here. The call includes rendering,
  delivery and synchronization, not just compression. Neither part is
  literally proportional or fixed.

Two-file relative error (redraw / write-cache), signed:

| Target from the other source | Positions | Runs | Staged |
|---|---:|---:|---:|
| Recap | +124.0% / +116.3% | +21.6% / +17.4% | +29.7% / +22.8% |
| Moving listener | −55.4% / −53.8% | −17.7% / −14.8% | −25.1% / −19.9% |

Mean absolute relative errors **87.35%, 17.87%, 24.37%** respectively.
This is retrospective: we already knew those times. Only two sources,
and two arms of the same shots. None of the models prices partial
reuse or different amounts of geometry per changing picture. Isolating
one real clock did not improve this particular prediction.

## Prospective test

[CPU inputs](inputs.json) built at `bb505f890`, Linux x86-64, schema 34.
Both whole shots plus a same-length revision each: slow the gear train,
or clarify the step-one label. The latter affects positions 361–733,
sharing 737 distinct keys and adding 123. Both use the native clock,
not a change of clock applied during measurement.

[Forecast](forecast.json) fixed before validation. For each file, use
the equal-weight mean of the two source predictions. Add original and
edit within policy. Seconds, redraw / write-cache:

| Target | Positions | Runs | Staged |
|---|---:|---:|---:|
| Gears | 19.79 / 28.54 | 21.71 / 31.46 | 20.02 / 29.77 |
| Worked | 22.19 / 31.98 | 14.46 / 20.95 | 14.38 / 20.87 |

The primary score is mean absolute relative error of **both files
through close**, equal weight per shot and policy. Report the four
errors and both orderings; do not pool an incomplete campaign. Keep
the individual prices and regret separate. All three predict redraw
for both pairs, so merely getting the winning policy right cannot
distinguish them. Do not rank across unmatched boots or binaries.

Use separate validated 1080p30 L4 sittings, one step, hardware HEVC,
four mirrored takes per arm, verification outside the timed clock, per
the [revision protocol](../../README.md#one-paired-revision). Match
the frozen packages and confirm quiet use before collection. Different
builds and boots from training are part of the transfer risk. A miss
is not a regression attribution. A new SDK that changes packages needs
a new preregistration, not a relaxed scorer.

```sh
tools/env python3 -B -m perf.c11.suite --edits gears worked
tools/env python3 -B -m perf.c11.panel.transfer
tools/env python3 -B -m perf.c11.panel.transfer "$COLLECTED_SITTING"
tools/env python3 -B -m perf.c11.panel.transfer "$GEARS" "$WORKED"
```

The last form requires two distinct validation/timing pairs and
matching boot, binary, driver and device. `shorter` lists the observed
lower two-file mean for redraw, then write-cache, null on an exact
tie. This describes the observations, not a significance test.
