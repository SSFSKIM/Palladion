# A six-frame reset does not require a process per part

Replay 16 entirely 2D **development** originals and their same-length
edits, one shutter step. The input is ordered CPU frame keys, not
pictures or GPU times. No 3D, mixed, A1 or independent holdout projects.
Keep positions in authored order. Each file begins at zero; include
the final short part. Six frames are 100 ms at 60 Hz but 200 ms at 30 Hz.

```sh
tools/env python3 -B -m perf.c11.parts --cut 6 --height 1080 --mib 256
# Optional regeneration on Linux with the library release tools + locked audio:
tools/env python3 -B -m perf.c11.parts --build "$NEW_GZIP_PATH"
```

[Archive](part-keys.json.gz) from Linux x86-64 at `ff98fed29`. Each
label identifies one key within that shot, shared across the original
and revision. The archive also keeps SHA-256s of the two ordered key
streams and the edit input. Compare decompressed JSON, not gzip headers.
The original keys match [the overlay census](picture_pairs.md) at every
position. The simulated flask differs between platforms: Linux has 903
changed positions and 616 shared distinct keys versus 878 and 641 in
the arm64 library table.

## Re-encoding work

Assume independent, closed lossless parts. One changed key makes the
whole part an encoder input. Unchanged parts can be copied. The original
still needs 21,407 positions through the pipe. A revision may keep a
previous picture only if the preceding position went through this pipe
and has the same key. That saves drawing, not encoder input.

| Frames per part | Dirty / total parts | Dirty spans | Revision positions piped | Unchanged among them |
|---:|---:|---:|---:|---:|
| 1 | 11,326 / 21,407 | 20 | 11,326 | 0 |
| 6 | 1,902 / 3,573 | 17 | 11,390 | 64 |
| 12 | 961 / 1,790 | 17 | 11,480 | 154 |
| 30 | 389 / 719 | 17 | 11,541 | 215 |
| 60 | 204 / 363 | 17 | 11,895 | 569 |
| 120 | 109 / 185 | 17 | 12,375 | 1,049 |

A span is a maximal group of consecutive dirty parts in one shot. At
six frames per part the upper opportunity is 17 encoder launches rather
than 1,902 **if** independent resets can share a process. Increasing
part size to 120 would not reduce that count here. This panel favors
contiguous changes; a scattered edit could look very different.
For Cross-pollination the replay agrees with the actual FFV1 study at
`09ec82681`: changes at 181–269 require 180–269 through the pipe,
90 positions (279,936,000 NV12 bytes at 1080p), one span. Only that
case has this calibration; remuxing, codec cost and compressed size
are not modeled here.

## Getting an old picture is not free

The key-only control requests an old picture for **every** non-hold
in a dirty part: either a copy of an unchanged neighbor or a starting
point for a possible patch. It does not establish patch eligibility.
Assume one complete old-part decode on any missing request in a part,
not one decode per miss. `position` retains a raw prefix; `distinct`
retains the first distinct original keys and permits reuse at any
matching original position. Both use tight NV12 payloads only; neither
models the tile-sharing history or charges its index. No eviction
during the original or admission during the revision.

At six frames, 3,011 of 11,390 re-piped positions are adjacent holds.
Without retention, those requests would need 8,612 old positions
in 52 separate decode spans. At 256 MiB **per shot**, 86 pictures fit
at 1080p (21 at 4K). The raw prefix needs 8,294 old positions at 1080p,
the distinct prefix 8,144; at 4K, 8,546 and 8,534. The picture count
for an individual part never exceeds its length.

`bridge(history, max_gap=N)` merges decode spans by reading through
gaps up to N pictures within that shot. Without retention, bridging
gaps of at most 30 positions costs 162 extra pictures to remove ten
decoder starts; bridging all gaps needs 10,970 positions in 16 spans.
This is a trade-off in work, not a recommendation about elapsed time.

## Condition on the actual producer decisions

`tools/env python3 -B -m perf.c11.parts --conditioned --mib 0` uses
[the observed decisions](part-routes.json.gz) of `c33f1adb8`, 4 MiB
of support metadata per shot, at 1920×1080 only. Source CSV gzip SHA-256
`0744f0a613db8c02254efbfd09f0c0fa53f30047a9e4b0dfc8f24a29da31b6e5`.
Matched each changed position's two raw keys and the complete set of
positions against the original and revision streams before reducing to
[position, route, dirty cells]. A cell replaces 64×4 pixels including
clears: 384 bytes in NV12, 8,100 cells per full frame. Do not scale the
admission mask to another resolution.

For six-frame cuts **without retained pictures**, 11,390 positions go
to the encoder. Of these, 3,011 repeat an adjacent staged picture; 1,229
need a fresh render; 7,092 request a local patch; three changed keys need
an old picture but no patch. The remaining 55 are unchanged neighbors
that need the old picture too. No reported hold here lost its predecessor
to a skipped part; the control charges a full fresh frame if that happens.
This models a producer decision with checked old pictures available on
demand; it does not validate the patched pixels on all 16 timelines.

| Revision-only payload | Bytes |
|---|---:|
| Fresh readback control (8,379 nonholds) | 26,062,041,600 |
| Readback with accepted patches and fresh fallbacks | 4,946,066,304 |
| Old lossless pictures decoded (7,544 positions) | 23,464,857,600 |
| Sent to the encoder on either path | 35,427,456,000 |

Do not add the columns as if bytes on different paths had the same cost.
Physics and standing_wave account for 81.7% of the remaining readback.
The 256 MiB distinct-key prefix reduces old-source decode to 7,148
positions; a raw position prefix yields 7,280. The cold original is
required on every path; these totals do not price storage, digest checks,
re-expansion or original encoding.

**Fewer pictures but more decoder starts.** Skipping old parts containing
only holds and fresh work leaves 95 decoder spans, versus 52 before
accounting for refusals. A one-part bridge drops that to 57 for 228
additional pictures. Physics alone explains 36 of those 38 eliminated
starts (708 decoded frames in 38 spans → 924 in two). Recap needs 360 in
four, Flight 90 in one. Keep the encoder and decoder schedules separate.

## Which old parts are worth opening?

More accepted patches can mean **more old pictures to decode**. Under
the same 4 MiB limit, [ordered support plus full-selection packing](part-routes-f48b0849e.json.gz)
at `f48b0849e` reduces modeled NV12 readback from 4.946 to 1.905 GB
(decimal), but raises whole-part decode from 7,544 to 8,462 pictures
(1,258 to 1,411 parts). These are unconditional requests at six-frame
cuts, not times. Same 11,326 changed positions and exact pairs of keys;
source gzip SHA-256
`befb577c691976849a192cb0e119921bfd16ad0c2fae8cca2dc0bdc232973816`.
Throughout this study the `f48b0849e` label means the **combined** arm:
`PQ_SUPPORT_BYTES=4194304 PQ_PACK_FULL=1`, counted with `--full-prep`
(see `4021729e7`). The second option is off by default. It accounts
for 680 of the 8,127 local results; those still need full preparation.
On the deliberately refusal-heavy physics 612–629 interval, the mask
matches a separate RGBA8 FFV1 probe (`6d13f4688`) **without** that
override: 10,016 cells × 1,024 bytes, not the 384-byte NV12 cell used
here. That probe does not validate the extra admissions.

```sh
tools/env python3 -B -m perf.c11.part_prices --producer f48b0849e --price 1/2 --startup 6 --reset 1
# Compare --producer c33f1adb8, or vary --cut, --price, --startup, --reset.
```

With no raw retention, choosing a part buys its actual avoided readback
(including unchanged neighbors, excluding staged holds) at the cost of
decoding every old position in that part. Otherwise draw fresh. The
model charges decoded pictures at `price` times one dense readback,
plus `startup` pictures per decoder process and `reset` pictures per
part opened. Each shot starts independently. Output `*_cost` is measured
in **readback-byte equivalents**; the other counts are physical units.

- **Myopic:** decide each part alone, charging a start unless continuing.
- **Spans:** optimize globally over contiguous runs, including the option
  to pay through gaps. One process per run.
- **Selected:** one process per nonempty shot with an explicit ordered
  list of compatible independent parts. Only profitable parts are opened,
  and only if together they pay for startup. Feasibility on small FFV1
  samples: `97ee94074`. A logical span is not a mandatory process launch.

| Price / startup / reset | Myopic | Spans | Selected | Selected positions / opens / starts |
|---|---:|---:|---:|---:|
| ¼ / 6 / 1 | 37.85% | 37.74% | 36.90% | 8,342 / 1,391 / 15 |
| ½ / 6 / 1 | 100% | 67.47% | 65.77% | 8,120 / 1,354 / 15 |
| ½ / 30 / 1 | 100% | 73.73% | 67.92% | 8,120 / 1,354 / 15 |
| ¾ / 30 / 1 | 100% | 96.34% | 95.36% | 5,544 / 924 / 7 |
| ¾ / 30 / 2 | 100% | 100% | 100% | 0 / 0 / 0 |

Percent of the 26,062,041,600-byte fresh control at six-frame cuts,
`f48b0849e`. At the last price, even saving **every** readback cannot
repay a six-picture decode plus two-picture reset: ¾ × (6 + 2) = 6.
At 30-frame cuts, selected falls to 23.876 GB equivalent at those prices,
but sends 11,541 positions to the encoder instead of 11,390.

**Measure reset cost separately from launch and decode.** These are
hypothetical prices, not calibrated weights. Even the myopic control
knows the current part's admissions. Neither optimum is a runtime
predictor. Missing costs include discovery, old snapshot regeneration,
rendering, storage, patch application, re-encoding and overlap. No claim
about elapsed time or a best cut length follows from the table.
