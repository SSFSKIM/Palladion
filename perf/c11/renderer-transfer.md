# Does the new renderer's lead carry over?

**Not measured yet. The method below is fixed first.** The new
renderer's authors have measured and optimized on four videos. A lead
on those four can come from the design, or from having looked at them.
Only other videos can tell the two apart.

## The two groups

`tools/env python3 -B -m perf.c11.renderer_transfer shots tuning` (or
`untouched`) lists them. Every development math and illustration
timeline is in one of the two, the native cut where there is one.

- **Tuned:** `linearity`, `recap`, `projectile`, `illustration`. Four
  source projects, 7,218 positions.
- **Untouched:** 17 timelines from 13 other source projects, 23,457
  positions. The renderer's four sessions say they have neither timed
  nor tuned the new renderer on them (2026-12-22). `vertex_form` and
  `thin_film` are used to time edits through *today's* daemon.

No 3D or mixed shot: the program used here renders 2D packages. No A1
anchor and no AMC 10.

## What is timed

[`encoded.py`](../../cpp/render/source/tests/encoded.py), unchanged:
each renderer draws the same package into its own closed HEVC file at
1920×1080 and 3840×2160, one shutter step, through its own NVENC sink.
Today's renderer skips a frame equal to the one before it but encodes
it again. The new one draws and encodes a held run once and writes
repeat pictures. A validated file of each comes first, and every
decoded picture is compared with today's.

Two clocks. `fps_with_session` includes opening and closing the
encoder, as for one file from a started program. `fps` leaves them out,
as for a program that keeps its encoder open. **Neither includes Python,
the package's build or the device's start**, so this is not the time
from script to file, and the script-to-file gain is smaller.

## The forecast

Made from the four tuned videos alone, in the same sitting, and written
with its digest before an untouched video is timed. Two rules, so that
the simple one can win:

- **One ratio:** each renderer costs its tuned total per position. This
  is what quoting one speedup amounts to.
- **Two costs:** seconds = positions × a + runs of equal frames × b,
  fitted per renderer and size for the least relative error, neither
  cost below zero.

`score` refuses another package, timeline or a changed forecast. It
reports, per size and clock:

- total time of today's renderer over the new one's, beside the same
  ratio on the tuned four. **This pair is the answer.**
- every video on which the new renderer is slower, and those where the
  paired blocks disagree (undecided).
- each rule's error in seconds and in speedup, with equal weight per
  source project, the videos whose winner it got wrong, and the seconds
  lost by following it.

Thirteen projects of one maker's lessons and the repository's examples
support no confidence interval for a studio.

## Before the device

```sh
tools/env cmake --build --preset release --target palladion palladiond pld-ir pld-source-2d pld-source-legacy
tools/env python3 -B -m perf.c11.renderer_transfer cover "$NEW_DIRECTORY" "$NEW_INPUTS"
```

`cover` renders every position of all 21 videos on lavapipe at 320×180
under validation, at two pool and window sizes. It records a refusal
by its text, and needs the same pictures at both sizes. It is a check
of correctness, not of speed.

## The sitting

One host, one boot, booked, both groups, four balanced blocks:

```sh
tools/measure --quiet-gpu python3 -u -B -m perf.c11.renderer_transfer sitting perf/c11/renderer-transfer/inputs.json "$O"
```

Each video is a part of its own, so the two renderers are compared
within minutes of each other, not across the whole sitting. Run the
same command again after a dropped connection: finished parts stay,
an unfinished one starts over, and another boot, size or number of
blocks is refused.
`forecast.json` is written after the four tuned parts and before the
first untouched one, and must come out the same on every restart.

A video that `encoded.py` rejects is listed under `failed` in every
score. It is never dropped from the count quietly, and a tuned video
that fails stops the sitting.
