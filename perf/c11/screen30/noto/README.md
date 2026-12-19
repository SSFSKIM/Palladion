# Repeating two deliveries after a Text change

**Timing the previous version of the same shot was much more useful
than extrapolating from a short example.** Mean absolute relative error
for the two files together was 2.55% using the previous versions, 30.77%
using length and 140.36% using family and work counts. This is a result
for **two known shots** with unchanged key reuse patterns. It gives no
estimate of error on a new project.

The SDK now uses Noto Serif by default (#444). The physics and recap
ports had enlarged the previous face by 12% and 9%, respectively;
physics also squeezed the closing rules horizontally. Those adjustments
are gone. In CPU snapshots the physics label measures 393.91 px against
390 px of reference ink and the first rule is 56.25 px tall against 57.
The five recap ring centres are within 0.42 px vertically; the 22 width
and height ratios for its title and row text range from 0.970 to 1.055.
These are geometry checks against recorded observations, not a new
comparison to the source movie.

## What is frozen

[CPU inputs](inputs.json) at `46aa5f7f4` (Linux x86-64, schema 32)
cover every [library](../../library/README.md) original and its edit.
Builds use the two locked narration blobs where required. All 46
packages were built and verified, not committed. The ordered key digests
are from `pld-ir keys --steps 1`, not device render keys or picture
hashes. A schema change requires a fresh build, not a reader for old
packages. Reproduce the catalog at that pin with:

```sh
tools/env python3 -B -m perf.c11.suite --edits
tools/env python3 -B -m perf.c11.parts --build "$NEW_GZIP_PATH"
```

Compared with the [earlier Linux census](../../picture-pairs-linux.jsonl),
21 of 23 original ordered key digests changed. Only illustration and
cube_shell matched. This spans SDK, fixture and typesetting changes,
not just the default face. Even camera_pixels (no Text) changed.
Of the ten originals with Text nodes, only physics, recap, expr_surface
and foundation_seams changed staged source hashes. For vertex_form,
circle_area, unit_circle, experiment, mvt and standing_wave the sources
alone would not reveal the change.

For the 16 development 2D pairs, the independently rebuilt
[parts archive](../../part-keys.json.gz) agrees with the catalog
on all 32 ordered key digests. Against the [earlier archive](../../part-keys-ff98fed29.json.gz)
both digests changed on 15 shots (all but illustration), yet **all**
within-shot equality labels stayed identical across 21,407 positions
per version. The same 11,326 changed positions do not justify copying
the old route decisions: the pixels to patch may have changed. The
[conditioned studies](../../parts.md) read only the earlier keys
authenticated by the corresponding producer archives.

## Predictions before measurement

Only **recap and physics** enter this [forecast](forecast.json).
Commit `6037bc1c7` fixed it before validation on 2026-12-17.
Replay the published [length and family models](../README.md) with
the same 60 Hz training data and the new CPU inputs. Also predict
each original and edit by its own prior measured time on the same
policy, adding the two predictions for the pair. This last model has
seen the earlier versions. It tests repeatability across builds, not
prediction on unseen content. No refitting after the first validation.
Both original and edit packages changed on both shots, but none of
the length or work model's inputs (runs, distinct, shared or new keys)
changed, so their predictions are unchanged.

| Original + edit, seconds (redraw / write-cache) | Length | Family and work | Previous version |
|---|---:|---:|---:|
| Recap | 10.99 / 20.30 | 6.35 / 11.69 | 11.08 / 16.01 |
| Physics | 8.48 / 15.66 | 73.37 / 81.99 | 19.69 / 28.04 |

The primary endpoint is original plus one revision through file close.
Use the same eight mirrored takes, separate verification probe, native
1920×1080 at 30 Hz, one shutter step and hardware HEVC. Score signed
relative error per policy and absolute error with equal weights for
shots and policies. Keep unresolved differences and failed sittings
visible. Even on the same host alias the build, boot and other code
can differ across bookings. This is not an isolated cost of the font.
The repeats add **zero** independent scenes to the [coverage](../../confidence.md).

```sh
tools/env python3 -B -m perf.c11.transfer30 --noto
tools/env python3 -B -m perf.c11.transfer30 --noto "$COLLECTED_SITTING"
```

Without `--noto` the command still reads the original four-shot
campaign. Neither accepts the other campaign's inputs. Run the tests
in `test_screen30.py` for offline replay of published scores and quality.

## Measurement boundaries

The [recap](recap.json) and [physics](physics.json) records belong to
separate validation/timing pairs on `palladion-l4-spot2`. The gate pins
descend from `dfb60bc41` and change only the invocation in
`ci/jobs.d/c11.toml`. Validation is on for the check, off for timing.
Within a take a fresh private daemon and empty frame cache deliver
the original, then the same daemon delivers the edit. OS and driver
caches may be warm. Each policy runs four times in rotated, mirrored
order. Time the original, edit and their **within-take sum** through
file close. Take the median of the two mirrored means. The range of
the two cache-minus-redraw differences is descriptive, not a confidence
interval. The additional verified original is outside those eight takes.

- Recap, `29cba1f9a`: check `20261217-115300-c11-spot2-29cba1f-19852`;
  timing `20261217-121216-c11-spot2-29cba1f-62387`.
- Physics, `68ccfa6ba`: check `20261217-121620-c11-spot2-68ccfa6-67951`;
  timing `20261217-122228-c11-spot2-68ccfa6-75089`.

The operator confirmed exclusive use for the sequence. Both pairs
passed on one boot with the same daemon binary and driver. The timing
brackets showed zero stolen ticks and no other device clients. All four
jobs ran once. Both strict reports had eight takes and no gaps. The
compact records preserve the run IDs and observation hashes, not the
private gate logs needed to reassess isolation.

## Results, 2026-12-17

| Shot, policy | Original (s) | Edit (s) | Both (s) | Delivered positions/s | Extra cache seconds, mirrored blocks |
|---|---:|---:|---:|---:|---:|
| Recap, redraw | 5.684 | 5.264 | 10.948 | 262.9 | — |
| Recap, write-cache | 8.376 | 7.794 | 16.169 | 178.0 | 5.154–5.288 |
| Physics, redraw | 9.667 | 9.250 | 18.918 | 117.4 | — |
| Physics, write-cache | 13.881 | 13.093 | 26.974 | 82.3 | 8.020–8.093 |

Throughput divides every committed position, including holds, by
total elapsed time for both files across all four takes of the policy.
It is not a GPU draw rate. In the separate uncached original probes,
file close took 5.662 s and 9.650 s respectively; **through verification**
the same probes took 34.677 s and 39.342 s. One observation each, not
a tail estimate. Neither endpoint includes audio assembly.

Signed error is (forecast − measured) / measured. Use the unrounded
times in the two records.

| Both files | Length | Family and work | Previous version |
|---|---:|---:|---:|
| Recap, redraw | +0.4% | −42.0% | +1.2% |
| Recap, write-cache | +25.6% | −27.7% | −1.0% |
| Physics, redraw | −55.2% | +287.8% | +4.1% |
| Physics, write-cache | −41.9% | +204.0% | +3.9% |

Previous-version mean absolute relative error was 2.36% on originals
and 2.75% on edits. All three models chose redraw for every endpoint
on both shots, with zero measured regret. Always redrawing did as well.
Length again predicted the wrong order of the shots. Prior times are
a useful baseline for rechecking a known workload, not a reason to
reuse old picture or quality evidence.

## What a cache hit counts

The [ordered CPU keys](../../part-keys.json.gz) distinguish first uses,
adjacent holds and returns after intervening frames. Collapse adjacent
equal labels, keeping the start position of each run. For the edit,
count runs with a key in the original separately, **including** any
later returns to that same key.

| Shot, version | First uses absent from prior file | Runs with prior-file keys | Other non-adjacent returns | Adjacent holds |
|---|---:|---:|---:|---:|
| Recap, original | 756 | 0 | 20 | 663 |
| Recap, edit | 306 | 450 | 20 | 663 |
| Physics, original | 1,041 | 0 | 62 | 7 |
| Physics, edit | 925 | 178 | 0 | 7 |

All 62 physics returns are 24 positions apart. The edit's 178 runs
with prior keys therefore represent just **116 distinct** opportunities
to hit on first use. Recap instead revisits 20 keys in reverse order
at distances 2, 4, …, 40 in each version. Even with no eviction,
a key seen earlier in the same file need not be available yet:
[`render_frames`](../../../../cpp/render/delegate/src/delegate.cpp)
looks up a key before freeing a render slot, and sends a picture to
the background cache writer only after delivery. With three frames
in flight, position 1,016 can ask for 1,014 while it is still pending.
The compact file counters do not identify individual missed lookups.

The observed source and readback counts matched the earlier campaign.
All 450 recap and 116 physics prior keys hit on first use, but writing
the cache still required 758 + 308 readbacks (8.84 GB) on recap and
1,041 + 925 (16.31 GB) on physics. Recap hit only 18 of the 20 local
returns in each file. Redraw had no cache readbacks. Writing and reading
the cache cost **47.7%** and **42.6%** extra respectively.

The blocking encode call averaged 7.663 → 12.891 s on recap and
15.922 → 23.987 s on physics, summing original and edit per take
(redraw → write-cache). Its increase nearly accounts for the whole
elapsed difference. It includes rendering, cache work and delivery;
it is not a hardware codec timer. Do not add the nested daemon times.
The media path reported zero CPU frame bytes in both policies, while
the Vulkan host visibility barrier counts rose from zero to match
the cache readback counts. Those counters do not measure time waiting.

## Codec quality and where to look in motion

The [recap](recap.frames.json.gz) and [physics](physics.frames.json.gz)
series compare the decoded files with **their own staged NV12**,
not the previous builds or the reference movies. Count the overlap of
successive K4 windows once and retain the temporal difference across it.
All 70 recap and 54 physics windows passed. Every timed file and
each verification probe matched its validation file byte for byte.
Compared to the previous campaign, both the staged and decoded NV12
hashes changed on **all four** versions.

| Version | Pooled PSNR, Y/U/V (dB) | Peak error, Y/U/V (codes) | Temporal residual RMS, Y (codes) |
|---|---:|---:|---:|
| Recap, original | 56.19 / 57.58 / 58.34 | 24 / 14 / 18 | 0.1447 |
| Recap, edit | 56.16 / 57.55 / 58.31 | 24 / 14 / 18 | 0.1451 |
| Physics, original | 52.95 / 59.00 / 59.66 | 35 / 16 / 12 | 0.7287 |
| Physics, edit | 52.95 / 58.94 / 59.61 | 35 / 16 / 15 | 0.7283 |

The earlier [recap](../README.md#did-the-files-change) raised a question:
are the biggest changes during holds near two-second boundaries?
The [NVENC sink](../../../../cpp/media/src/nvenc_sink.cpp) requests a
two-second group of pictures and IDR period by default. At 30 Hz, take
all zero-based positions `i` where `quality.source_held` is true, so any
decoded change is codec drift. Sum `quality.residual_delta_rms[0]²`
over those with `i % 60 == 0`, then divide by the sum over **all** holds.
This measures the share of squared luma change, not the fraction of
pictures that change or a perceptual score.

- Recap: 664 of 673 holds changed decoded luma in each version. Just
  nine holds on nominal boundaries account for **61.4% / 61.7%** of
  squared change (original / edit). Median RMS luma change on the
  original was 0.3472 codes there and 0.0038 elsewhere. The largest
  occurred at position 1,140 in both files (0.6829 / 0.6862 codes).
- Physics: all seven holds changed decoded luma in each version. The
  only hold on a boundary, position 600, accounts for **81.8% / 82.2%**
  (0.8181 / 0.8240 codes RMS).

Include holds spanning nominal keyframe boundaries in motion review,
alongside ordinary holds. The pattern is not proof of actual frame type,
a causal comparison of encoder settings or evidence of visible flicker.
