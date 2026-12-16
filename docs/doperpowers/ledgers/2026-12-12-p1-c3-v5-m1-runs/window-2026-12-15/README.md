# Window of 2026-12-15: (d)'s per-call rows (V5's run, recorded by V10 for C3)

A timed run on palladion-cpu with the host to itself, 05:02:01Z to 05:09:52Z, at one-minute load 0.03 at the start.
A single `tools/measure` wrapped the whole matrix. Each row is a fresh process running `bake.record` twice on
`spin20_10s_60` (12,020 author calls), once cold and once warm, at nice 10. Rows are interleaved over 5 rounds across
three trees, each with its own pld-ir:
- (d)'s head 83f29fe28;
- 472b10bdc (B alone);
- bebba4d43 (the base).

Medians of the 5 rounds, in µs per author call:

| tree | cold | warm |
|---|---|---|
| 83f29fe28 | 456 | 451 |
| 472b10bdc | 1505 | 1499 |
| bebba4d43 | 1935 | 1940 |

All 15 rows record the same samples hash, fd5c5aa3297f1616.

- `percall.sh` (fd40790af819be44): the start. It starts only below load 4, and its own watch stops the run after 20
  minutes.
- `matrix.sh` (c0f8f26fad53043f) and `measure_w.py` (27b974b694fb66ec): the matrix and the row.
- `spin20_10s_60.py` (8f715a5160b52e18): the scene, from c3/v5-updater-bake 0de4a0d65.
- `matrix.log` (052c31b753c37444): the log. The host's home directory is written as `~/` in its tree lines.
- `start` (758418bbe5c98228): the start and end lines.
