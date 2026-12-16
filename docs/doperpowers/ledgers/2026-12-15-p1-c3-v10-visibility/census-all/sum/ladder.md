# The cumulative lift ladder (a run of the mirror, not an SDK build)

Scenes with a record and no error: 4,157 [5,582]. Every rung counts the scenes that pass every mirrored refusal still on: an upper bound on SDK builds (lowering refusals, engine rejections and typeset errors are not mirrored).

TIME_VARYING_READ:construct reads that fire, by kind (a record match on the read's site): a 1516, b 3792; scenes: a only 28 [31]; b only 667 [867]; both 344 [472]. (b) reads split: b1r 3228, b1u 465, b2 99 (b1r: inside an always_redraw's creation call; b1u: inside another updater's construct-time first call; b2: every other).

| rung | switched off (cumulative) | exact | manim |
|---|---|---|---|
| 0 | nothing (as run) | 792 [1,031] | 783 [1,017] |
| 1 | MANIM_IDIOM:always-redraw | 979 [1,286] | 944 [1,238] |
| 1' | rung 1 + TIME_VARYING_READ:construct where every read is (b1) of an always_redraw | 1,110 [1,439] | 1,062 [1,373] |
| 2a | + TIME_VARYING_READ:construct, (a) only | 979 [1,286] | 944 [1,238] |
| 2ab1 | rung 1 + TIME_VARYING_READ:construct where every read is (a) or (b1) | 1,177 [1,532] | 1,124 [1,461] |
| 2 | + TIME_VARYING_READ:construct, (a)+(b) | 1,188 [1,544] | 1,135 [1,473] |
| 3 | + MANIM_IDIOM:state (run and shape) | 1,415 [1,849] | 1,345 [1,753] |
| 4 | + bake:live-copy | 1,415 [1,849] | 1,345 [1,753] |
| 4a | rung 4 with TIME_VARYING_READ:construct (a) only | 1,152 [1,520] | 1,109 [1,460] |
| 4ab1 | rung 4 with TIME_VARYING_READ:construct lifted for (a)+(b1) only | 1,402 [1,834] | 1,332 [1,738] |

Next refusals at rung 4, default: MANIM_IDIOM:transforms 511; MANIM_IDIOM:scene (shape) 478; BAKE_ANIMATED_READ 401; admission:clause-2 276; MANIM_IDIOM:hooks (shape) 241. At rung 4a: TIME_VARYING_READ:construct 740; MANIM_IDIOM:scene (shape) 478; MANIM_IDIOM:transforms 465; MANIM_IDIOM:hooks (shape) 241; BAKE_ANIMATED_READ 207.

Next refusals at rung 4, manim: MANIM_IDIOM:transforms 511; MANIM_IDIOM:scene (shape) 478; BAKE_ANIMATED_READ 401; admission:clause-2 276; MANIM_IDIOM:hooks (shape) 241. At rung 4a: TIME_VARYING_READ:construct 740; MANIM_IDIOM:scene (shape) 478; MANIM_IDIOM:transforms 465; MANIM_IDIOM:hooks (shape) 241; BAKE_ANIMATED_READ 207.
