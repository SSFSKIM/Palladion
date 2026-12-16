# Spatial reuse across closed FFV1 parts

A private CPU-only screen of the spatial arm at `752c8def5`. It answers
how much input a slice atlas would need, **not** codec cost, timing,
or end-to-end correctness. These are the three package pairs still
available from the delivery experiments, not an independent sample.
No change to the C11 lossless plan or the prior Worker comparison.

### Reproduction

Use the release `pq-description` build from [the Worker replay](worker_rows.md)
and the frozen packages from [description_inputs.tsv](description_inputs.tsv).
On the assigned CPU host inside tools/env set `video` to the directory
with those verified package pairs and matching C11 NAME.keys.gz files.
Use a fresh output directory `out`. Each run uses one 4 MiB book
including the short excerpt, not the state at 612 in the long replay.

```sh
p=perf/c11/pq_incremental
exe=build/release/bin/pq-description
export PQ_SLICE_CELLS=1
"$exe" 1080 commands 612 18 "$video"/physics{,-edit}.pldn > "$out/window.csv"
for s in physics illustration recap; do
  "$exe" 1080 commands 0 0 "$video/$s.pldn" "$video/$s-edit.pldn" > "$out/$s.csv" || exit 1
done
python3 -I "$p/slice_survey.py" "$out" "$video"
```

Retain the ordinary route tag. On a changed hold the conservative
estimate charges the whole image. The second arm runs the witness at
that position against its own original, even if the previous edit
position was identical. Only verified same-position hits and empty
witnesses give empty masks. Keep all dirty cells including clears.
Count refusals in full. The comparison still builds and checks the
actual packed programs, with the old worker only for the controls.

### What would actually enter the encoder?

Keep one slice source from each keyframe through its part. `part`
is the sum of the touched-slice union per part times its length.
`run` uses one atlas for a maximal run of consecutive nonempty parts.
The two charged columns substitute dense input if its 64-pixel-wide
strip would exceed 16,384 high. `split` avoids turning fitting parts
dense: break a run at keyframes to minimize encoder starts, then raw
input. `starts` includes contiguous fallback spans. Last parts retain
their true length. See [all counts](slice_survey.tsv); totals are
sums, excluding the short diagnostic excerpt. `dense` is the affected
parts, not the entire `timeline`. Units are slice-positions within a
grid; compare grids by their fractions, not their absolute counts.

**Recommendation: compare a small number of restarts with one
atlas per span, keeping the stock dense control.** At 10×10 and
six frames per part, 1,793 of 2,909 positions need an encoded part.
The equivalent full raw input is 179,300 slice-positions. With a
verified footprint on every changed hold the payload is:

| Input grouping | Starts across three edits | Raw slice-positions |
|---|---:|---:|
| One layout per affected span | 3 | 65,090 |
| Best four-start partition | 4 | 50,924 |
| Best six-start partition | 6 | 43,586 |
| Best twelve-start partition | 12 | 37,958 |
| One layout per affected part | 299 | 33,146 |

These are offline minima for each given start budget; optimizing
across shots presumes all the masks known. A different layout means
a fresh encoder in this model. Even the 33,146 case still pads to
**179,300** inside stock ffmpeg. The original 18-position excerpt
predicted 324/1,800 with one atlas, much more local than the 65,090
/179,300 across the three complete edits. In physics the 6×6 run
needs 19 slices where only 18 fit; splitting into two spans avoids
936 dense fallbacks. The four-quadrant control loses every untouched
slice in the physics excerpt. No setting chosen by a time measurement.

**Do not infer zero damage from a hold.** Widening all changed holds
to full-screen gives 172,730/179,300 for a single layout per span.
Rerunning the witness for the 442 changed holds cost 1,384,746 row
probes and 5,610,592 gathered bytes. In this subset every one also
repeated its own predecessor's *original* colour identity. Carrying
only the previous damage set when **both** original and edited keys
repeat produced exactly the same cell IDs as the rechecks. This
could avoid all 442 probes of the witness, not the render or encoder
input. An unproved position stays dense if no such certificate exists.
The key mismatch case is included in the synthetic checks.

Both package hashes and ordered IR key streams were checked per
shot. Non-hold tiles, clears, probes, gathered bytes and segments
matched the earlier consumer totals. The separately seeded excerpt
matched both ordered description digests, all 18 counts (10,016
cells, 443 clears), and 312/318 replacements at cuts 6/12 versus
324 for the span. The complete-shot screen does not render the
widened atlases or time any path. Charge proof, full re-expansion
where used, second describe, compact readback, encoder starts,
padding, compressed I/O, workspace, remux and both cold and edit
publication separately in a real comparison.
