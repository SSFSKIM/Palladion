# The smoke study (P3, step 6)

What was tried for smoke and what came of it. The aim, the methods and the scenes: [the plan](../plans/2026-12-26-p3-smoke.md). Its code: `2026-12-26-smoke-study/src` (`smoke.py SCENE CELL SECONDS NAME`, on the cloth study's card wrapper).

## By moments (lattice Boltzmann with ten numbers a cell), first day, 2026-12-26

`lbm.slang`, dense, 32-bit floats, on an L4 shared with other jobs, so the seconds are upper bounds.

| | cells | steps a frame of 24 | card a second of film |
|---|---|---|---|
| chimney, cells of 7 cm | 8.5 M | 35 | 7.6 s |
| heap, 6.5 cm, up to 21 m/s | 11.6 M | 86 | 32 s |
| thread, 2.2 mm | 11.6 M | 111 | 49 s |

- **It rolls at the first try.** The chimney's column breaks into heads that turn over and grow on each other, with rags on the lee side; the hot ball climbs as a heap of heads and leaves a thin foot. No number was tuned, nothing was added to make it swirl. Nothing blew up, at a relaxation of nearly 2 and with speeds up to a third of a cell a step.
- **.7 to 1.2 billion cells a second.** Bandwidth would let some 2 through.
- **Nearly all of it is spent on still air.** In heap and thread under a tenth of the cells has anything in it or near it, so bricks that come and go are worth 5 to 10 times. Then steps by what is the fastest now and not the fastest ever awaited: the heap needs its 86 steps for one second of its life.
- Not seen yet: the thread (its run was cut off before anything rose), things in the way, what a finer grid for the stuff than for the flow brings, spin left in a closed ring.

## Flow maps beside it, the same day

`maps.slang`, `maps.py`: leapfrog flow maps (Sun et al. 2025) with four steps a map and a multigrid solve, by another hand on the same harness, dense. Not carried further.

| | cells | steps a frame | card a second of film | stuff at the end against what was sent |
|---|---|---|---|---|
| chimney, 7.1 cm | 8.3 M | 4 | 5.4 s | +24 % |
| heap, 7.3 cm | 8.3 M | 8 | 10 s | +43 % |
| thread, 2.5 mm | 7.6 M | 12 | 14 s | +144 % |

It makes a fine heap, but a chimney with evenly spaced ribs and a thread that stays straight below a tuft. 60 % of its time is the solve. What its author would change if it were taken up again: smoother mixing of speeds, Jacobians and forces summed along the way, stuff carried forward onto overlapping tents.

## What a closed ring keeps

A ring of 1 m, core .15 m, 5 m²/s, cells of 5 cm, no viscosity (`ring.py`, `ringlevels.py`):

| | spin squared after .5 / 1 / 2 s, of 346 (maps: 341) | energy after 2 s, of 17.9 | height after 2 s | stuff |
|---|---|---|---|---|
| moments in a box | 331 / 313 / 294 | 14.7 (its walls take some) | 1.87 m | −3 % |
| moments on bricks in levels | 326 / 322 / 311 | 17.5 | 2.28 m | +3 % |
| flow maps in a box | 307 / 282 / 248 | 15.5 | 2.26 m | +4 % |

A step twice as long (.24 cells) keeps the same, so steps are now set by .22.

## Bricks that come and go, in levels

`levels.slang`, `levels.py`. The finest level lies about the stuff, a brick of 8³ wider; each coarser one wraps the finer a brick wider, with cells and steps twice as long; there is no box. A level is whole also beneath the finer one, whose means are written into it, so new bricks take their flow from the level above and bricks that go leave nothing to do. What a fine brick lacks at its edge is mixed from the coarser level in space and time, the second moments' part that isn't the speed's own scaled by one half. Speeds pass between levels without a mark: the ring rises through them and keeps more than in the box. The step follows the present fastest speed. The stuff's cells may be half as long as the flow's (`fine=1`). Every number is the same on memory filled with NaN.

On the L4 beside other jobs, stuff's cells half the flow's:

| | stuff's cells | bricks of 8³ at the end, finest first | cell steps a frame | card a second of film, mean over the film |
|---|---|---|---|---|
| chimney, 2 s | 7 cm (flow 7) | 611, 323, 219, 151 | 10 M | .13 s (dense: 7.6) |
| chimney, 5 s | 3.5 cm (flow 7) | 8193, 2508, 981, 397, 206 | 38 M | 1.6 s |
| heap, 4 s | 5 cm (flow 10) | 10239, 2823, 997, 376, 180 | 42 M | 2.7 s |
| thread, 4 s | 1.5 mm (flow 3) | 6533, 2248, 920, 456, 268 | 70 M | 3.4 s |

No dispatch held the card longer than .22 ms, but the look's. Finer stuff on the same flow gives the chimney threads and rags that weren't there, for a small part of what a finer flow costs; the thread sends a closed ring ahead of itself, waves, and breaks into curls. What now costs most is the stuff's way (`carry`, 64 places a cell).

**The choice: moments, on bricks that come and go, in levels, with finer cells for the stuff.** It keeps the most spin, is the fastest by far, sums nothing over the whole, and needs no box.

## In the engine, 2026-12-26

`cpp/sim/src/gas`, `shaders/sim/{air,gas_scene,gas_flow,gas_stuff}.slang`, behind `sim::Plan` as the cloth is; `pld_sim_gas SCENE CELL SECONDS DIR` runs it alone and `looks.py` looks at its files. On the L4 beside other jobs, by the clock:

| | cells | seconds of L4 a second of film | its samples | bricks drawn at the end |
|---|---|---|---|---|
| chimney, 4 s | 3.5 cm | .86 | .13 | 3828, 2.2 MB a moment |
| a ball in the way, 4 s | 5 cm | .30 | .09 | 1724 |
| burst (.12 s at 14 m/s and 1300 K), 2.5 s | 5 cm | .97 | .12 | 3119 |

- **The same bits** in one go and in parts, on filled memory and with other things beside it (`gas_gpu_test.cpp`). Longest dispatches: flow 3.8 ms, carry 3.1, the others under 2.
- **`rough` = .05.** Long plumes at .03 and .08 look alike; .03 has a third more bricks. Where a run comes to more than 60 000 bricks it grows by a fifth at a time until there is room, and goes back.
- The burst climbs as a ring of heads over a thin foot, and the ball parts the plume, with nothing said for either. A long plume without gusts has very regular rolls; gusts break them.
