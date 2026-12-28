# Trial: 2D drawn straight into the output (child O of C12's N5)

What it would be worth to compute a 2D frame's tiles straight into the encoder's surface, instead of storing the overlay's
pixels and reading them back. The design is
[the N5 2D function design](../../../../../docs/doperpowers/specs/2026-12-22-c12-n5-2d-function-design.md), child `O`. The figure
that decides is **the output pass together with storing and reading back the overlay's pixels, as a share of a new frame's GPU
time**; the gate is about a tenth.

This branch is a measurement. Nothing on it is meant for `main`.

## State

Base `68cb353532` (the 54th landing's branch). Each table names the program's commit.

| | |
|---|---|
| tile counts, 1080p and 4K | done |
| passes at 4K, four films | queued: 60 frames of each as a proof, then one job a film |
| whole films into a file at 4K | illustration done; raindrop queued, and painted again for its `no_read` arms; linearity_native has `real` alone, and needs no more (below) |
| flat tiles laid once ("stage 2"), other films or sizes | not begun, on purpose |

## The arms

Every arm draws with the same program; an environment switch picks other kernels.

| arm | what it leaves out | what its gain bounds |
|---|---|---|
| `no_read` | the output pass takes a value made up in place of the overlay's texels | reading back |
| `small` | every pixel is computed, packed and written, but into 4 MB, one tile over another | storing (a lower bound: the writes still go to the cache) |
| `none` | the store stands behind a test on two of the packed words that never holds | storing (an upper bound: the compiler may drop packing that only the store needed) |
| `small+no_read`, `none+no_read` | both | what child `O` could win at most |
| `flat_free` | the output pass does nothing for a tile of one value | laying flat tiles once |
| `real` | nothing: the file as it ships | |

The storing arms reach a step's own passes and the stack of the kept layers. Making a layer's own part is the same in all of them.

In the files, every arm but `real` gives the encoder the same sixteen pictures of the film's middle in turns, and codes as many
pictures, so that the encoder's work does not depend on what an arm draws.

## Running a row again

    cmake --build <build> --target pld-source-2d          # with this branch's shaders
    python3 cpp/render/source/tests/trial/films.py ...     # the packages (painted: painted.py)
    python3 cpp/render/source/tests/trial/rows.py BIN FILM.pldn 3840x2160 OUT --frames N [--only passes|files]

On an NVIDIA L4 that runs nothing else. `rows.py` holds the clocks for the passes itself (`perf/tools/hold_clocks.sh`), says so
when the machine does not let it, and records clocks and power beside every run. `counts.py` counts the tiles. Frames: linearity_native
2394 (1266 differ from the one before), illustration 360 (286), painted 600 (600), raindrop 1800 (1800). A pass run needs a program of
`HEAD`: before it, a list kept 64 timestamps, and a painted frame has more dispatches than that.

## Tiles of a new frame

Whole films, kept layers on, the encoder's 10-bit surface. A stored tile is 2048 B where every pixel is opaque and 4096 B
otherwise. Shares are median / p90 / most over the new frames; what is stored is read back once.

| film | size | empty % | one value % | stored, opaque % | stored, other % | stored MB a new frame (mean) |
|---|---|---|---|---|---|---|
| linearity_native | 1080p | 94.6 / 98.6 / 100 | 0 | 0 | 5.4 / 8.2 / 9.6 | 1.80 / 2.73 / 3.20 (1.57) |
| linearity_native | 4K | 96.8 / 99.3 / 100 | 0 | 0 | 3.2 / 4.8 / 5.6 | 4.23 / 6.34 / 7.41 (3.71) |
| recap_native | 1080p | 89.5 / 96.7 / 100 | 0 / .1 / .1 | 0 | 10.5 / 15.8 / 18.1 | 3.50 / 5.29 / 6.06 (3.30) |
| recap_native | 4K | 93.2 / 97.7 / 100 | 0 / .5 / .5 | 0 | 6.8 / 10.8 / 12.3 | 9.07 / 14.28 / 16.28 (8.73) |
| projectile_native | 1080p | 90.2 / 95.2 / 100 | 0 | 0 | 9.8 / 16.7 / 18.3 | 3.26 / 5.58 / 6.13 (3.47) |
| projectile_native | 4K | 94.2 / 97.1 / 100 | 0 / 0 / .1 | 0 | 5.8 / 9.9 / 10.9 | 7.70 / 13.09 / 14.48 (8.17) |
| illustration | 1080p | 43.5 / 45.5 / 45.8 | 8.2 / 8.6 / 9.0 | 0 | 48.3 / 49.4 / 50.1 | 16.14 / 16.49 / 16.74 (16.07) |
| illustration | 4K | 48.0 / 49.8 / 50.1 | 19.9 / 20.7 / 21.3 | 0 | 32.0 / 32.6 / 33.0 | 42.50 / 43.27 / 43.81 (42.27) |
| painted | 1080p | 0 | 0 | 100 | 0 | 16.71 always |
| painted | 4K | 0 | 0 | 100 | 0 | 66.36 always |
| raindrop | 1080p | 0 | 33.0 / 41.1 / 51.2 | 0 | 67.0 / 73.3 / 74.4 | 22.41 / 24.49 / 24.87 (22.16) |
| raindrop | 4K | 0 | 54.1 / 62.5 / 70.7 | 0 | 45.9 / 51.1 / 52.9 | 60.95 / 67.81 / 70.16 (60.22) |

life_star's and cats' shots are not here: life_star has layers in the world, which the program refuses, and in cats the counts did not
add up to a frame's tiles (another form reads them, or a view does).

A flat tile is already coded a 4x2 block at a time in the 10-bit form, so it is composed 32 times and not 256: laying it once can
win less than its share of the tiles suggests.

**raindrop's store is twice as large as it need be.** A step of solid colours alone never names a tile opaque, so its opaque tiles
are stored in 16 bytes a pixel and not 8. Naming them would save about half of the 60 MB written and of the 60 MB read a new frame
at 4K. That is a small change of its own, whatever becomes of `O`.

## Whole films at 4K

Six laps, the arms in turns; median (range). "ms" is a new frame's.

**illustration** — program of `be22b2e575`, an NVIDIA L4 (72 W), clocks not held, 286 pictures coded in every arm:

| arm | frames/s | ms | MHz | W | encoder % |
|---|---|---|---|---|---|
| real | 489.4 (486.9–494.1) | 2.572 | 1980 | 44 | 99 |
| today | 483.3 (478.5–486.9) | 2.605 | 1894 | 43 | 99 |
| no_read | 507.6 (503.3–512.8) | 2.480 | 1980 | 41 | 99 |
| flat_free | 481.0 (473.8–485.7) | 2.617 | 2018 | 41 | 99 |
| small | 485.5 (472.5–487.6) | 2.593 | 2006 | 41 | 99 |
| small+no_read | 509.4 (506.1–511.9) | 2.471 | 2010 | 40 | 70 |
| none+no_read | 514.1 (494.4–520.0) | 2.449 | 2025 | 40 | 98 |

Both together are at most about 6 % of the film. The encoder stands near its limit, so the film cannot show all the card saves.

**linearity_native — the table of the first run is void** (program of `be22b2e575`, `palladion-l4-spot2`). Its arms changed which
pictures counted as equal to the one before, so they coded 1178, 873 and 162 pictures. Only `real` stands: 941.0 (940.4–941.4) frames/s,
2.009 ms, 2040 MHz, 53 W, the card 32 % busy and the encoder 99 %: there the encoder sets the pace. The card has two thirds of its time to spare, so
no arm can change this film's rate.

**painted** — program of `be22b2e575`, an NVIDIA L4 (72 W), clocks not held, the card 100 % busy and power-capped throughout. The three
`no_read` arms of this run are **void**: they coded 5 pictures, and the others 600.

| arm | frames/s | ms | MHz | W | encoder % |
|---|---|---|---|---|---|
| real | 232.5 (226.3–236.0) | 4.300 | 1335 | 71 | 73 |
| today | 235.0 (224.5–236.2) | 4.255 | 1335 | 71 | 74 |
| flat_free | 233.0 (225.0–236.7) | 4.292 | 1342 | 72 | 73 |
| small | 237.0 (234.5–242.2) | 4.220 | 1380 | 70 | 73 |
