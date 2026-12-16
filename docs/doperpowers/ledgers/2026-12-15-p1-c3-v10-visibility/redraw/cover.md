# Cover over P1's refusal classes at b60c79f4b: mirror, not an SDK build

For k = 1..10, the k classes whose lifting (switching off, every other class on) frees the most of the core scenes refused with all classes on. Counts are distinct scenes [files]. Three searches: greedy (best marginal gain, ties broken by how many refused scenes lose a terminal class), beam (width 64, the same score), and exhaustive for k <= 3. A class's basis (run, shape match) is its P1 row's.

## Clock: default; classes lifted whole

Refused with every class on: 431 [556]. Candidates: 29 classes (terminal on some refused scene's path, plus admission clause 2).

| k | greedy frees | greedy set | beam frees | beam set | exhaustive frees |
|---|---|---|---|---|---|
| 1 | 12 [13] | MANIM_IDIOM:always-redraw | 12 [13] | MANIM_IDIOM:always-redraw | 12 [13] |
| 2 | 19 [25] | MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms | 19 [25] | MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms | 19 [25] |
| 3 | 26 [32] | MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms, BAKE_ANIMATED_READ | 26 [32] | BAKE_ANIMATED_READ, MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms | 26 [32] |
| 4 | 32 [39] | MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms, BAKE_ANIMATED_READ, admission:clause-2 | 33 [37] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, MANIM_IDIOM:always-redraw, admission:clause-2 | - |
| 5 | 42 [51] | MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms, BAKE_ANIMATED_READ, admission:clause-2, TIME_VARYING_READ:construct | 58 [71] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, MANIM_IDIOM:always-redraw, TIME_VARYING_READ:construct, admission:clause-2 | - |
| 6 | 69 [89] | MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms, BAKE_ANIMATED_READ, admission:clause-2, TIME_VARYING_READ:construct, BAKE_MAKES_MOBJECT | 69 [89] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms, TIME_VARYING_READ:construct, admission:clause-2 | - |
| 7 | 78 [100] | MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms, BAKE_ANIMATED_READ, admission:clause-2, TIME_VARYING_READ:construct, BAKE_MAKES_MOBJECT, MANIM_IDIOM:state (shape) | 78 [100] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, MANIM_IDIOM:always-redraw, MANIM_IDIOM:state (shape), MANIM_IDIOM:transforms, TIME_VARYING_READ:construct, admission:clause-2 | - |
| 8 | 86 [108] | MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms, BAKE_ANIMATED_READ, admission:clause-2, TIME_VARYING_READ:construct, BAKE_MAKES_MOBJECT, MANIM_IDIOM:state (shape), MANIM_IDIOM:points | 92 [114] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, MANIM_IDIOM:always-redraw, TIME_VARYING_READ:construct, admission:clause-2, bake:hold, bake:live-copy, bake:two-writers | - |
| 9 | 92 [118] | MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms, BAKE_ANIMATED_READ, admission:clause-2, TIME_VARYING_READ:construct, BAKE_MAKES_MOBJECT, MANIM_IDIOM:state (shape), MANIM_IDIOM:points, BASE_EDIT_AFTER_TIMELINE | 151 [184] | BAKE_ANIMATED_READ, BAKE_LIVE_OBJECT_WRITE, BAKE_MAKES_MOBJECT, MANIM_IDIOM:always-redraw, TIME_VARYING_READ:construct, admission:clause-2, bake:hold, bake:live-copy, bake:two-writers | - |
| 10 | 96 [123] | MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms, BAKE_ANIMATED_READ, admission:clause-2, TIME_VARYING_READ:construct, BAKE_MAKES_MOBJECT, MANIM_IDIOM:state (shape), MANIM_IDIOM:points, BASE_EDIT_AFTER_TIMELINE, MANIM_IDIOM:scene (shape) | 194 [238] | BAKE_ANIMATED_READ, BAKE_LIVE_OBJECT_WRITE, BAKE_MAKES_MOBJECT, MANIM_IDIOM:always-redraw, MANIM_IDIOM:state (shape), TIME_VARYING_READ:construct, admission:clause-2, bake:hold, bake:live-copy, bake:two-writers | - |

Bases: `BAKE_ANIMATED_READ` run, `BAKE_LIVE_OBJECT_WRITE` run, `BAKE_MAKES_MOBJECT` run, `BASE_EDIT_AFTER_TIMELINE` run, `MANIM_IDIOM:always-redraw` run, `MANIM_IDIOM:points` run, `MANIM_IDIOM:scene (shape)` shape, `MANIM_IDIOM:state (shape)` shape, `MANIM_IDIOM:transforms` run, `TIME_VARYING_READ:construct` run, `admission:clause-2` run, `bake:hold` run, `bake:live-copy` run, `bake:two-writers` run

## Clock: default; always_redraw lifted only on scenes whose every site is T (a traced lowering)

Refused with every class on: 431 [556]. Candidates: 29 classes (terminal on some refused scene's path, plus admission clause 2).

| k | greedy frees | greedy set | beam frees | beam set | exhaustive frees |
|---|---|---|---|---|---|
| 1 | 2 [2] | BAKE_ANIMATED_READ | 2 [2] | BAKE_ANIMATED_READ | 2 [2] |
| 2 | 6 [6] | BAKE_ANIMATED_READ, admission:clause-2 | 6 [6] | BAKE_ANIMATED_READ, admission:clause-2 | 6 [6] |
| 3 | 10 [10] | BAKE_ANIMATED_READ, admission:clause-2, BAKE_MAKES_MOBJECT | 10 [10] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, admission:clause-2 | 10 [10] |
| 4 | 18 [24] | BAKE_ANIMATED_READ, admission:clause-2, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct | 18 [24] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct, admission:clause-2 | - |
| 5 | 31 [37] | BAKE_ANIMATED_READ, admission:clause-2, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct, always-redraw, traced (all-T scenes only) | 31 [37] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct, admission:clause-2, always-redraw, traced (all-T scenes only) | - |
| 6 | 36 [44] | BAKE_ANIMATED_READ, admission:clause-2, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct, always-redraw, traced (all-T scenes only), MANIM_IDIOM:transforms | 36 [44] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, MANIM_IDIOM:transforms, TIME_VARYING_READ:construct, admission:clause-2, always-redraw, traced (all-T scenes only) | - |
| 7 | 42 [50] | BAKE_ANIMATED_READ, admission:clause-2, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct, always-redraw, traced (all-T scenes only), MANIM_IDIOM:transforms, MANIM_IDIOM:points | 42 [50] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, MANIM_IDIOM:points, MANIM_IDIOM:transforms, TIME_VARYING_READ:construct, admission:clause-2, always-redraw, traced (all-T scenes only) | - |
| 8 | 47 [55] | BAKE_ANIMATED_READ, admission:clause-2, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct, always-redraw, traced (all-T scenes only), MANIM_IDIOM:transforms, MANIM_IDIOM:points, MANIM_IDIOM:state (shape) | 50 [64] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct, admission:clause-2, always-redraw, traced (all-T scenes only), bake:hold, bake:live-copy, bake:two-writers | - |
| 9 | 50 [60] | BAKE_ANIMATED_READ, admission:clause-2, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct, always-redraw, traced (all-T scenes only), MANIM_IDIOM:transforms, MANIM_IDIOM:points, MANIM_IDIOM:state (shape), BASE_EDIT_AFTER_TIMELINE | 72 [90] | BAKE_ANIMATED_READ, BAKE_LIVE_OBJECT_WRITE, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct, admission:clause-2, always-redraw, traced (all-T scenes only), bake:hold, bake:live-copy, bake:two-writers | - |
| 10 | 53 [63] | BAKE_ANIMATED_READ, admission:clause-2, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct, always-redraw, traced (all-T scenes only), MANIM_IDIOM:transforms, MANIM_IDIOM:points, MANIM_IDIOM:state (shape), BASE_EDIT_AFTER_TIMELINE, MANIM_IDIOM:updaters (shape) | 95 [117] | BAKE_ANIMATED_READ, BAKE_LIVE_OBJECT_WRITE, BAKE_MAKES_MOBJECT, MANIM_IDIOM:state (shape), TIME_VARYING_READ:construct, admission:clause-2, always-redraw, traced (all-T scenes only), bake:hold, bake:live-copy, bake:two-writers | - |

Bases: `BAKE_ANIMATED_READ` run, `BAKE_LIVE_OBJECT_WRITE` run, `BAKE_MAKES_MOBJECT` run, `BASE_EDIT_AFTER_TIMELINE` run, `MANIM_IDIOM:points` run, `MANIM_IDIOM:state (shape)` shape, `MANIM_IDIOM:transforms` run, `MANIM_IDIOM:updaters (shape)` shape, `TIME_VARYING_READ:construct` run, `admission:clause-2` run, `always-redraw, traced (all-T scenes only)` None, `bake:hold` run, `bake:live-copy` run, `bake:two-writers` run

## Clock: manim; classes lifted whole

Refused with every class on: 431 [556]. Candidates: 30 classes (terminal on some refused scene's path, plus admission clause 2).

| k | greedy frees | greedy set | beam frees | beam set | exhaustive frees |
|---|---|---|---|---|---|
| 1 | 12 [13] | MANIM_IDIOM:always-redraw | 12 [13] | MANIM_IDIOM:always-redraw | 12 [13] |
| 2 | 19 [25] | MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms | 19 [25] | MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms | 19 [25] |
| 3 | 26 [32] | MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms, BAKE_ANIMATED_READ | 26 [32] | BAKE_ANIMATED_READ, MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms | 26 [32] |
| 4 | 32 [39] | MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms, BAKE_ANIMATED_READ, admission:clause-2 | 33 [37] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, MANIM_IDIOM:always-redraw, admission:clause-2 | - |
| 5 | 42 [51] | MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms, BAKE_ANIMATED_READ, admission:clause-2, TIME_VARYING_READ:construct | 58 [71] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, MANIM_IDIOM:always-redraw, TIME_VARYING_READ:construct, admission:clause-2 | - |
| 6 | 69 [89] | MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms, BAKE_ANIMATED_READ, admission:clause-2, TIME_VARYING_READ:construct, BAKE_MAKES_MOBJECT | 69 [89] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms, TIME_VARYING_READ:construct, admission:clause-2 | - |
| 7 | 78 [100] | MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms, BAKE_ANIMATED_READ, admission:clause-2, TIME_VARYING_READ:construct, BAKE_MAKES_MOBJECT, MANIM_IDIOM:state (shape) | 78 [100] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, MANIM_IDIOM:always-redraw, MANIM_IDIOM:state (shape), MANIM_IDIOM:transforms, TIME_VARYING_READ:construct, admission:clause-2 | - |
| 8 | 86 [108] | MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms, BAKE_ANIMATED_READ, admission:clause-2, TIME_VARYING_READ:construct, BAKE_MAKES_MOBJECT, MANIM_IDIOM:state (shape), MANIM_IDIOM:points | 92 [114] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, MANIM_IDIOM:always-redraw, TIME_VARYING_READ:construct, admission:clause-2, bake:hold, bake:live-copy, bake:two-writers | - |
| 9 | 92 [118] | MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms, BAKE_ANIMATED_READ, admission:clause-2, TIME_VARYING_READ:construct, BAKE_MAKES_MOBJECT, MANIM_IDIOM:state (shape), MANIM_IDIOM:points, BASE_EDIT_AFTER_TIMELINE | 151 [184] | BAKE_ANIMATED_READ, BAKE_LIVE_OBJECT_WRITE, BAKE_MAKES_MOBJECT, MANIM_IDIOM:always-redraw, TIME_VARYING_READ:construct, admission:clause-2, bake:hold, bake:live-copy, bake:two-writers | - |
| 10 | 96 [123] | MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms, BAKE_ANIMATED_READ, admission:clause-2, TIME_VARYING_READ:construct, BAKE_MAKES_MOBJECT, MANIM_IDIOM:state (shape), MANIM_IDIOM:points, BASE_EDIT_AFTER_TIMELINE, MANIM_IDIOM:scene (shape) | 194 [238] | BAKE_ANIMATED_READ, BAKE_LIVE_OBJECT_WRITE, BAKE_MAKES_MOBJECT, MANIM_IDIOM:always-redraw, MANIM_IDIOM:state (shape), TIME_VARYING_READ:construct, admission:clause-2, bake:hold, bake:live-copy, bake:two-writers | - |

Bases: `BAKE_ANIMATED_READ` run, `BAKE_LIVE_OBJECT_WRITE` run, `BAKE_MAKES_MOBJECT` run, `BASE_EDIT_AFTER_TIMELINE` run, `MANIM_IDIOM:always-redraw` run, `MANIM_IDIOM:points` run, `MANIM_IDIOM:scene (shape)` shape, `MANIM_IDIOM:state (shape)` shape, `MANIM_IDIOM:transforms` run, `TIME_VARYING_READ:construct` run, `admission:clause-2` run, `bake:hold` run, `bake:live-copy` run, `bake:two-writers` run

## Clock: manim; always_redraw lifted only on scenes whose every site is T (a traced lowering)

Refused with every class on: 431 [556]. Candidates: 30 classes (terminal on some refused scene's path, plus admission clause 2).

| k | greedy frees | greedy set | beam frees | beam set | exhaustive frees |
|---|---|---|---|---|---|
| 1 | 2 [2] | BAKE_ANIMATED_READ | 2 [2] | BAKE_ANIMATED_READ | 2 [2] |
| 2 | 6 [6] | BAKE_ANIMATED_READ, admission:clause-2 | 6 [6] | BAKE_ANIMATED_READ, admission:clause-2 | 6 [6] |
| 3 | 10 [10] | BAKE_ANIMATED_READ, admission:clause-2, BAKE_MAKES_MOBJECT | 10 [10] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, admission:clause-2 | 10 [10] |
| 4 | 18 [24] | BAKE_ANIMATED_READ, admission:clause-2, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct | 18 [24] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct, admission:clause-2 | - |
| 5 | 31 [37] | BAKE_ANIMATED_READ, admission:clause-2, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct, always-redraw, traced (all-T scenes only) | 31 [37] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct, admission:clause-2, always-redraw, traced (all-T scenes only) | - |
| 6 | 36 [44] | BAKE_ANIMATED_READ, admission:clause-2, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct, always-redraw, traced (all-T scenes only), MANIM_IDIOM:transforms | 36 [44] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, MANIM_IDIOM:transforms, TIME_VARYING_READ:construct, admission:clause-2, always-redraw, traced (all-T scenes only) | - |
| 7 | 42 [50] | BAKE_ANIMATED_READ, admission:clause-2, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct, always-redraw, traced (all-T scenes only), MANIM_IDIOM:transforms, MANIM_IDIOM:points | 42 [50] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, MANIM_IDIOM:points, MANIM_IDIOM:transforms, TIME_VARYING_READ:construct, admission:clause-2, always-redraw, traced (all-T scenes only) | - |
| 8 | 47 [55] | BAKE_ANIMATED_READ, admission:clause-2, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct, always-redraw, traced (all-T scenes only), MANIM_IDIOM:transforms, MANIM_IDIOM:points, MANIM_IDIOM:state (shape) | 50 [64] | BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct, admission:clause-2, always-redraw, traced (all-T scenes only), bake:hold, bake:live-copy, bake:two-writers | - |
| 9 | 50 [60] | BAKE_ANIMATED_READ, admission:clause-2, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct, always-redraw, traced (all-T scenes only), MANIM_IDIOM:transforms, MANIM_IDIOM:points, MANIM_IDIOM:state (shape), BASE_EDIT_AFTER_TIMELINE | 72 [90] | BAKE_ANIMATED_READ, BAKE_LIVE_OBJECT_WRITE, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct, admission:clause-2, always-redraw, traced (all-T scenes only), bake:hold, bake:live-copy, bake:two-writers | - |
| 10 | 53 [63] | BAKE_ANIMATED_READ, admission:clause-2, BAKE_MAKES_MOBJECT, TIME_VARYING_READ:construct, always-redraw, traced (all-T scenes only), MANIM_IDIOM:transforms, MANIM_IDIOM:points, MANIM_IDIOM:state (shape), BASE_EDIT_AFTER_TIMELINE, MANIM_IDIOM:updaters (shape) | 95 [117] | BAKE_ANIMATED_READ, BAKE_LIVE_OBJECT_WRITE, BAKE_MAKES_MOBJECT, MANIM_IDIOM:state (shape), TIME_VARYING_READ:construct, admission:clause-2, always-redraw, traced (all-T scenes only), bake:hold, bake:live-copy, bake:two-writers | - |

Bases: `BAKE_ANIMATED_READ` run, `BAKE_LIVE_OBJECT_WRITE` run, `BAKE_MAKES_MOBJECT` run, `BASE_EDIT_AFTER_TIMELINE` run, `MANIM_IDIOM:points` run, `MANIM_IDIOM:state (shape)` shape, `MANIM_IDIOM:transforms` run, `MANIM_IDIOM:updaters (shape)` shape, `TIME_VARYING_READ:construct` run, `admission:clause-2` run, `always-redraw, traced (all-T scenes only)` None, `bake:hold` run, `bake:live-copy` run, `bake:two-writers` run

The best sets (k <= 3, exhaustive): default/classes: k=1 MANIM_IDIOM:always-redraw | k=2 MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms | k=3 BAKE_ANIMATED_READ, MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms; default/traced: k=1 BAKE_ANIMATED_READ | k=2 BAKE_ANIMATED_READ, admission:clause-2 | k=3 BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, admission:clause-2; manim/classes: k=1 MANIM_IDIOM:always-redraw | k=2 MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms | k=3 BAKE_ANIMATED_READ, MANIM_IDIOM:always-redraw, MANIM_IDIOM:transforms; manim/traced: k=1 BAKE_ANIMATED_READ | k=2 BAKE_ANIMATED_READ, admission:clause-2 | k=3 BAKE_ANIMATED_READ, BAKE_MAKES_MOBJECT, admission:clause-2

