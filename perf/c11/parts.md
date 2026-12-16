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
