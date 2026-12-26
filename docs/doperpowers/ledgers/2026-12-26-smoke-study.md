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
