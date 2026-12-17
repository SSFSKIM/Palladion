# Repeating two deliveries after a Text change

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
