# Trial: 2D drawn straight into the output (child O of C12's N5)

What it would be worth to compute a 2D frame's tiles straight into the encoder's surface, instead of storing the overlay's
pixels and reading them back. The design is
[the N5 2D function design](../../../../../docs/doperpowers/specs/2026-12-22-c12-n5-2d-function-design.md), child `O`. The figure
that decides is **the output pass together with storing and reading back the overlay's pixels, as a share of a new frame's GPU
time**; the gate is about a tenth.

This branch is a measurement. Nothing on it is meant for `main`.

## Verdict: `O` is not built

- **The figure as worded is over a tenth in all four films**, which by itself would speak for `O`: the output pass with storing and
  reading back is 19 to 36 % of a new frame at 4K. But most of that is the output pass's own work, turning colours into the encoder's planes, and `O` would still do it.
- **What `O` can win is the time without the store and the read.** That is the better figure to decide by, and the arm
  `none+no_read` is its bound: about 6 % of a new frame in painted and illustration, nothing in linearity_native, and about 10 % in raindrop.
- **raindrop lies at the tenth and not under it**, and it stores its opaque tiles at twice the size they need (below). By the bytes,
  about half of its 10 % would come from the opaque form alone, without `O`. That part is reckoned and not measured.
- **Whole films agree as far as they go**: illustration gains at most about 6 %, painted nothing outside the spread from not storing, and
  linearity_native runs at the encoder's pace.

**The evidence is weak.** The pass times are one lap of each film's first 60 frames, on a card that other jobs used, at its own clocks.
raindrop's lap of `today` was disturbed, so its bound rests on one quiet lap of each arm; painted's laps differ among themselves by
more than what is measured. Neither has a whole film with reading left out. `none` may also drop packing that only the store needed, so
the bound is generous there; that a merged pass has a dispatch and a barrier less is not in it.

**What would reopen it:** a clean row of raindrop well over a tenth, once its opaque tiles are stored as opaque; or an encoder that no longer
sets the pace of films such as illustration, together with a new frame cheap enough that 6 % of it counts.

The six rows that would have firmed this up were cancelled on 28 December 2026, since they decided nothing for a landing: passes of the four
films on a card alone at held clocks, and the files of raindrop and painted. "Running a row again" says how each is run. Laying flat
tiles once ("stage 2"), other films and other sizes were not begun, on purpose; `flat_free` shows nothing for the first to win.

Base `68cb353532` (the 54th landing's branch). Each table names the program's commit.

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
pictures (from `e184000603` on), so that the encoder's work does not depend on what an arm draws.

## Running a row again

    cmake --build <build> --target pld-source-2d          # with this branch's shaders
    python3 cpp/render/source/tests/trial/films.py ...     # the packages (painted: painted.py)
    python3 cpp/render/source/tests/trial/rows.py BIN FILM.pldn 3840x2160 OUT --frames N [--only passes|files]

On an NVIDIA L4 that runs nothing else. `rows.py` holds the clocks for the passes itself (`perf/tools/hold_clocks.sh`), says so
when the machine does not let it, and records clocks and power beside every run. `counts.py` counts the tiles. Frames: linearity_native
2394 (1266 differ from the one before), illustration 360 (286), painted 600 (600), raindrop 1800 (1800). A pass run needs the program
of `HEAD`: before it, a list kept 64 timestamps, and a painted frame has more dispatches than that.

`results/` holds what the tables here rest on: `tiles.json`, a `files-*.json` a film, and `passes.tar.gz`, every pass run with each frame's
time. `pairs.py` prints the arms from that archive, frame by frame against today's run.

## Passes at 4K

Program of `HEAD`, an NVIDIA L4 (72 W) that other jobs used, its own clocks (a run's median 1,770 to 2,040 MHz, painted's
lowest 1,425; 32 to 72 W), the encoder's 10-bit form, the film's first 60 frames. ms of a new frame. "By frame" is the median of what each frame saves
against today's run of it, one lap, every dispatch by itself. "Quiet lap" is the lower of two laps without the graph's stamps.

| film | a new frame | output pass (share) | output, storing and reading (share) | `none+no_read` saves, by frame | quiet lap, today → `none+no_read` |
|---|---|---|---|---|---|
| painted | 3.27 | .46 (14 %) | .61 (19 %) | .20 (6 %) | 3.44 → 3.18, noise: `flat_free`, which changes nothing here, has 2.85 |
| illustration | 1.49 | .30 (20 %) | .33 (22 %) | .09 (6 %) | 1.28 → 1.20 (6 %) |
| raindrop | 2.64 (quiet lap; the lap by passes was disturbed) | .45 (17 %) | .56 (21 %) | disturbed | 2.64 → 2.38 (10 %) |
| linearity_native | .300 | .107 (36 %) | .107 (36 %) | .001 (0) | .322 → .330 (0) |

The third column takes the output pass, which reads, and adds what `none` saves. Means mislead here: painted's first frame makes the kept layers and takes
116 ms, which lifts the mean of 60 frames to 5.00 ms; and a few disturbed frames move the others.

What each part saves, ms by the better of the two measures:

| film | reading (`no_read`) | storing (`small` … `none`) | flat tiles (`flat_free`) |
|---|---|---|---|
| painted | disturbed; .06 in the output pass | .11 … .15 | 0 |
| illustration | .05 | .025 … .03 | 0 |
| raindrop | .16 | .09 … .11 | .01 |
| linearity_native | 0 | 0 | .006 |

The store stays live in `small`, which writes every pixel's words. In `none` the pixels are still computed, but the compiler may drop the packing of the
two words that the test does not look at.

**RGBA8 is another matter**: there the output pass takes 2.5 ms in every film, whatever is drawn, and leaving out the read changes nothing. Its
slot is host memory: the node writes `gpu::Memory::Readback` (`cpp/render/loop/src/outputs.cpp`), which the Vulkan backend allocates as host-visible,
coherent and cached (`VkBackend::bufferType`), on this card outside its own memory. 33 MB in 2.5 ms are 13 GB a second, a bus's rate. The encoder's surface is in
the card's memory and does not pay this.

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
at 4K. That is a small change of its own, and worth making without `O`.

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
