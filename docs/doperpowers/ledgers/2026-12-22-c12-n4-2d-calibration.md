# C12 N4: the overlay's calibration sitting on Apple, kept and not adopted

The boundary form of today's 2D resolve (`engine.overlay2d`, two passes, one a tile list) was priced on the mini on 2026-12-22. The measurement is good and both rows fit, and neither is in the production table.

**Ruling (coordinator, 2026-12-22): not pursued further.** `N5` replaces this node's coverage work, so Calibrated rows would serve a node with a short life. The table keeps its provisional ceiling and `apple_tile` keeps the fused form. One condition reopens it: this node is still the one the Mac renders 2D with when `N7` cuts over. What remains then is the chain verdict (a timed, guarded job at the head carrying the rows, which needs a separate chain-verdict writer in `N3`'s check library), moving the bound walk off the serial path, and the default form.

## The run

`20261222-012630-c12-n4-2d-mini2-9fb7881-53849`, job `n4-2d-resit`, head `9fb78818d`, Metal on the mini.

- **The sitting.** 189 points in two passes (74 simple, 115 complex), 45 s. Preflight 50 of 50 within 20 µs of a 10,667 ns floor; gpu-quiet clear before and after; no swapouts.
- **The passes agree under the band, and only under it.** 0 of 189 points disagree at the band of 6,458 ns, the sitting's own preflight spread. By the earlier bar, 10% alone, 13 would have, which refuses a sitting. The largest gap among the 13 is 4.25 µs; no point over 60 µs differs by more than 6%.
- **The slow mode is still there.** 21 of the 50 preflight executions, and 39% of the samples at small points, sit more than 3 µs above the fastest (27 of 50 and 42% on 2026-12-21). Each point enters the fit at its slower pass, so the prices carry it.
- **The cover, same job and head.** 18 scenes, 700 frames, validated: nine identity arms with 0 words differing (node; finest and straddling cuts; boundary with its two cuts; widths 8, 16, 32); three negative controls, each failing its own comparison only.

The sealed points are `cpp/render/overlay2d/calibration/overlay2d.{simple,complex}.<run id>.points.txt`. `pld-overlay2d-refit <simple> <complex>` reproduces both rows and exits 6 ("chain verdict owed"). palladion-eng1's refit was byte-identical to the mini's.

## The rows

Fitted prices before the 10% headroom. The second figure refits the 2026-12-21 points (run `20261221-061807-…-40604`) the same way.

| term | simple | 12-21 | complex | 12-21 |
|---|---|---|---|---|
| fixed, a dispatch | 6.79 µs | 6.86 µs | 10.70 µs | 9.88 µs |
| unit, a group | 37.5 ns | 38.1 ns | 278 ns | 274 ns |
| data words | 8.2 ps | 28.8 ps | 128.6 ps | 124.7 ps |
| bound blends | | | 44.5 ps | 45.0 ps |
| bound cuts | | | 766 ps | 739 ps |
| deepest thread's commands | 4.38 µs | 4.32 µs | 207 ns | 191 ns |
| deepest thread's data words | not in the row | | 2.21 µs | 2.47 µs |

- **Both rows took their fallback.** The full simple row priced the deepest thread's data words at zero, and the full complex row priced `fixed` and the bound cuts at zero.
- **The simple fallback costs nothing over the full row here:** the dropped term was priced at zero, so the other prices are identical. The 16 points that carry the term are charged 1.10 to 2.71 times their measured time, 1.25 summed.
- **Charge over measured time, all points:** simple 1.49 summed, median 1.55, largest 7.4 (48 solid layers over 64 groups, one dispatch); complex 1.81 summed, median 1.87, largest 6.0 (48 opaque stripe layers over 64 groups, one dispatch), 22 of 115 over 3. No point is under-charged (least 1.10, the headroom).
- **Commands.** Beside the depth terms, the simple list prices total commands at 74 ps each (84 ps on 2026-12-19), about 10 µs at the largest swept chunk; the complex list prices them at zero. The published rows leave the term out, by the ruling of 2026-12-16, and still cover every point.
- **B** is 2,792 ns for the simple row and 2,833 ns for the complex. `kOverlay2dBracketNs` holds one figure; adoption takes the smaller, which subtracts less.

## Fused against boundary on Apple

Interleaved in the same sitting, 3 rounds of 7. Report only.

| frame | fused | boundary | boundary over fused | by round |
|---|---|---|---|---|
| simple tiles only, 64 groups | 35.7 µs | 22.3 µs | 0.62 | 0.53–0.68 |
| complex tiles only, 64 groups | 385.8 µs | 418.3 µs | 1.08 | 1.07–1.10 |
| mixed, 640x360 | 458.7 µs | 394.1 µs | 0.86 | 0.86 |
| mixed, 5440x3084 | 32.81 ms | 27.06 ms | 0.83 | 0.82–0.83 |
| mixed, 5440x3088 | 35.09 ms | 27.15 ms | 0.77 | 0.77 |

The fused entry runs simple tiles at the complex body's occupancy. Boundary took less time on the simple-only frame and the three mixed ones, and more on the complex-only one. Where the two cross was not measured; the nearest frames on either side are 41% complex groups (mixed, 640x360: boundary 14% less) and 100% (boundary 8% more). On a third NVIDIA L4 (2026-12-17) the same frames read 0.936, 1.015, 1.016 and 0.918–0.919 (both 5440-wide frames), so there the small mixed frame does not favour boundary.

## Why the rows price no commands term

The sitting of 2026-12-16 (run `20261216-214946-c12-n4-2d-mini2-64b321c-18707`, the fused form, one chunk a point; median less the empty bracket) measured the same content at width 8 and width 64. Within a pair only the command count differs, by eight times:

| shape | groups | commands w8 / w64 | w8 | w64 |
|---|---|---|---|---|
| tiled.solid.n8 | 256 | 16,384 / 2,048 | 47,250 ns | 63,666 ns |
| tiled.solid.n32 | 256 | 65,536 / 8,192 | 135,584 ns | 162,084 ns |
| tiled.stripes.n8 | 256 | 16,384 / 2,048 | 168,041 ns | 239,125 ns |
| tiled.stripes.n32 | 128 | 32,768 / 4,096 | 290,958 ns | 397,459 ns |
| tiled.crossing_full.n8 | 64 | 4,096 / 512 | 183,125 ns | 209,792 ns |
| tiled.crossing_full.n32 | 32 | 8,192 / 1,024 | 475,875 ns | 430,250 ns |
| mixed.mixed.n8, 640x360 | 900 | 57,600 / 7,200 | 315,416 ns | 461,667 ns |
| mixed.mixed.n32, 640x360 | 900 | 230,400 / 28,800 | 1,091,250 ns | 1,559,667 ns |

Seven of eight run faster at eight times the commands, so time follows each thread's depth and not the command count. The fused fit priced the term at zero beside the depth terms, and a refit without it left every other coefficient unchanged. Swept range: 1 to 230,400 commands a chunk; the supported scenes' frames carried 0 to 9,918 at 640x360.
