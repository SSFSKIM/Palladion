# Does a short 60 Hz result predict a longer 30 Hz revision?

This is a **development stress test** of two intentionally simple forecasts,
not an independent production holdout. [Inputs](inputs.json) are an untimed
Linux CPU check of every original and revision at `ff98fed29`:
4,425 positions per version across the four [targeted shots](../confidence.md).
[Forecast](forecast.json) was frozen before the first validation on
2026-12-16 (SHA-256 `ec5c0d69eb615b03045621a894c2f5cb542768432dd2e32c2c61e6eb712f4d8e`).
Only recap and physics were initially booked. No averaging over missing
shots. Keep device, timing boundary, codec, one-step setting and 1080p
master preset fixed. The 60 Hz and 30 Hz clips retain their own authored
cadences, different content and different lengths. This cannot identify
an effect of frame rate.

```sh
tools/env python3 -B -m perf.c11.transfer30
tools/env python3 -B -m perf.c11.transfer30 "$COLLECTED_SITTING"
```

The first command reproduces the predictions; the second takes the
directory from one accepted `revision-collect`, **not** a pending set
of timings or a component benchmark. The decision is redraw (cache off)
vs reading and writing the disk cache on both invocations. Four takes
per policy, each a cold daemon and empty frame cache for the original
then the edit, clocked through file close. Quality is measured separately.

- **Length:** scale the four vertex_form file times by the ratio of
  requested positions. An equal-cost-per-position baseline should fail
  where startup or spacing of expensive pictures differs.
- **Family and work counts:** transfer from vertex_form for recap,
  Cross-pollination for physics. No analogues for 3D or mixed work.
  Scale redraw by consecutive key runs (including the first position).
  Charge each distinct original at the cached original's time divided
  by distinct originals. Price each shared hit by subtracting that
  price for each new edit key from the exemplar's cached edit time,
  then dividing the remainder by observed prior hits. Assume every
  shared distinct key hits once. No independent startup term. CPU keys
  are a predictor, not measurements of cache behavior. The inferred
  prices bundle overlapping work; they do not isolate I/O costs.

Use mirrored estimates of actual original, edit and **both together**,
the last reduced from per-take sums. Signed error is (predicted − actual)
divided by actual. Mean absolute relative error weights the two policies
equally within each endpoint. Regret charges the measured excess time of
the forecast's choice. If mirrored differences span zero, leave the winner
and regret unknown. These intervals show the observed spread, not a
confidence interval.
