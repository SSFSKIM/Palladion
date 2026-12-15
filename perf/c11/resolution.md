# W-3D pressure does not scale with image area

Use measured queue occupancies at the output resolution to select stress
cases. A large image of a shot that exercises one path at thumbnail size
can miss that path entirely. Keep a separate deep transparency fixture.

Two validated Metal runs on the mini (Apple M2 Pro, macOS 27.0 build 26A428),
different sittings, **counts only**. W-3D movers without a screen overlay;
camera and cards held within each exposure. Compare the same 16 positions
195–210 × eight ordered shutter views. These positions were chosen for a
burst at 320, not held out, and are one scene. Do not compare warm retries:
the 4K test starts its history here, while the 320 run already had feedback.

| Accepted work over 128 matched views | 320×180 | 3840×2160 | Ratio |
|---|---:|---:|---:|
| Image area per view | 57,600 | 8,294,400 | 144× |
| Fragment nodes | 22,826,904 | 1,428,617,547 | 62.58× |
| Unresolved edge records | 1,083,808 | 14,604,403 | 13.48× |
| Pixels with 9–32 links | 905,923 | 53,094,811 | 58.61× |
| Pixels with 33–128 links | 30,639 | 148 | 0.00483× |
| Pixels with more than 128 links | 0 | 0 | undefined |

These are raw links, **not** unique transparent layers. The 33–128 bucket
was active on all 128 low-resolution views, but only 59 at 4K. Screen area
alone would predict 4.41 million tickets, rather than 148. This test cannot
tell which mix is typical. The ratios are not timings or byte multipliers.

[movers.jsonl](movers.jsonl) keeps the accepted reports, one pair per frame
(low then high, each eight views of nodes, edges, tail32, tail128, tail512,
tail4096). Each of four arms agreed on every count. Do not count those arms
as four more samples. Neither failed attempts nor abandoned suffixes are
in these numbers. The shader and producer trees and the W-3D generator
match between the two pins. The harnesses differ: 4K keeps the picture on
device, compares IDs and counts, and releases idle chunks between treatments.
320 also compares linear and packed color across arms. The earlier 4K job
at 6f5b97685 stopped at the frame pool limit and is **not** a complete run.

Recompute with `bench.py transfer` (see [README](README.md)); source
`mac/<job>/log.txt` within each gate run, SHA-256 before rejoining interleaved
delivery diagnostics:

- `20261215-030024-c12-advisor-stream-f83064e-20661`, n4-view3d-forecast:
  `99a6c108eb533f7979072182f33011152eaeba834e590673100ca3090e69697f`.
- `20261215-042600-c12-advisor-stream-12fd49f-32200`, n4-view3d-capacity:
  `e67c872fcf9348ba0324b3d47d37e2a3d3af209ada183f728b98868dfec46b41`.
