# What did incremental execution actually save?

Keep an optimized streamed **redraw** as the control for cross-position
retention. Don't disable resident assets, forecasts or sharing within
a frame to simulate it. A cold opening (no previous state) and a warm
redraw (state present, reuse disabled) answer different questions.

## Elapsed comparison

Use [the ordinary plan and report](README.md#adding-a-producer). For
example, a case that supports both schedules can name these fields:

```json
{
  "arms": ["production", "straight", "stored", "recycled", "stored-on", "recycled-on"],
  "extra_pairs": [
    ["straight", "stored"], ["stored", "recycled"],
    ["stored", "stored-on"], ["recycled", "recycled-on"],
    ["stored-on", "recycled-on"]
  ]
}
```

The last two arms enable cross-position reuse. The first arm is compared
with all others automatically. The additional pairs isolate streaming,
storage and incremental execution in **the same takes**, with no new jobs.
Only interpret a contrast as a single change when everything else matches.
Use separate plans for different sets of legal routes. A failed or missing
arm withholds the case. A fallback is not a measurement of the requested
route. Use `same-executable` only for real toggles of one binary.

Bind the input package, ordered edits and source positions, opening state
and asset identities in `case.input_sha256`. One case per trace, budget,
preset, shutter count, sample pattern, extent and consumer. Restore the
starting state before each take; don't reset between repeated edits inside
a take. Rotate and mirror all arms. Use the same number of repetitions
as arms to cover all starting slots in one binary. Keep original and edit
costs together for a two-file revision. Confirm parity independently,
including current IDs and overlay/backdrop correlation at every shutter
step and sample. Separate registered legacy differences from comparisons
between ports. Varying the sample pattern is a quality experiment, not
a same-quality speedup.

## Work attribution

`bench.py reuse REDRAW.json RETAINED.json` compares separate **untimed**
traces of the optimized streamed form. [The example records](test_reuse.py)
are synthetic. Map actual producer fields to the following, not the reverse:

- Each trace includes the full C11 `case` and records `host`, `boot`, `sitting`,
  `device`, `driver`, `commit`, `binary`, `validation`, `parity_ref`,
  `parity`, `success`, `storage` (stored or recycled), `incremental`
  (false then true), and ordered `positions`. Both traces must name the
  same nonempty sitting, even on the same boot. Keep `peak_bytes` as
  observed live high-water bytes by class over the take. Peaks can
  occur at different times: never sum them.
- For `cold-then-revise`, `case.frames` counts positions **per file**.
  Supply that many occurrences with `phase: "first"`, then the same
  number with `phase: "edit"`. Number `position` continuously from zero
  across both files; logical `source_position` can restart with the edit.
  Top-level work and retries cover both files. `phases.first` and
  `phases.edit` break them down separately; peaks are take-wide only.
  Other cases supply one sequence of `case.frames` positions.
- For each output occurrence keep zero-based `position`, logical
  `source_position`, `edit_id`, executed `schedule`, and a `work` object.
  On a whole-picture hit, record the selected storage policy as
  `schedule` even when execution bypasses it. Running a different
  schedule is a fallback, not a hit. A held key is not a position.
  Attribute work once to the attempt that actually performed it.
  Include discarded attempts in total work. The optional `retried`
  object holds its discarded subset in the same units: a useful prefix
  carried forward isn't discarded.
- When measured, record `retries`, `reserved_bytes` (peak frame charge)
  and `retained_bytes` (peak actually retained for reuse while serving
  this position, a subset of live bytes). The maximum of position peaks
  is only a take peak when the observations cover the entire take.
  Never relabel reservations as live memory.
- Use one unit per named counter. For example, `layer_samples` counts
  sample contributions; `shade_evaluations` counts fragment shading,
  not coverage times shading. Recorded input triangles are neither.
  Keep unavailable counters absent. A missing position's count makes
  the corresponding total unavailable. Net avoided work is control
  minus candidate, **including retries**; it can be negative.
- A sizing-policy switch, a tile hit count or a demand forecast is not
  an incremental on/off pair. The producer must identify actual routes
  and units. Keep the raw traces. Never infer a percent of elapsed time
  from work counts or add overlapping times. Compare delivery directly.
