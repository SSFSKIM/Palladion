# The whole table of [the count ladder](../2026-12-24-count-ladder.md)

As `ladder.py --table` prints it, taken on 2026-12-24 on an NVIDIA L4. All times are milliseconds unless a head says otherwise. "describe" and "make" are one thread alone; "both, in the loop", "write", "record" and "threads in all" are the sum of the threads' time for one frame; "a frame" is the loop's pace without an encoder, and "described before" the same with every frame described beforehand; "the plan" is the second description of every frame; "the video" is the whole command by the number of its frames, 120.

Milliseconds a frame adds to a video at 1080p: the video's plan and the loop's drawing. The budget is 1.7 ms sharp and 3.3 with a film's blur. The last four columns are microseconds of one processor, or of the GPU, for one thing more.

| kind |  |  | within the budget up to | twice its smallest at | what limits it there | describe | make | record | GPU |
|---|---|---|---|---|---|---|---|---|---|
| shapes | moving | sharp | 3,500 | 340 | describing, 1.5 of 1.8 ms at 4,096 | 0.72 | 0.0066 | 0.084 | 0.075 |
| shapes | still | sharp | 4,096 or more | 1,000 | the GPU, 0.74 of 0.92 ms at 4,096 | 0 | 0 | 0.092 | 0.077 |
| letters | moving | sharp | 3,600 | 570 | describing, 1.6 of 1.8 ms at 4,096 | 0.82 | 0.008 | 0.081 | 0.076 |
| letters | still | sharp | 4,096 or more | 1,300 | the GPU, 0.55 of 0.59 ms at 4,096 | 0 | 0 | 0.18 | 0.069 |
| curves | moving | sharp | over at 4 | 10 | describing, 4.2 of 4.5 ms at 4 | 1,241 | 0.11 | 11 | 6.1 |
| curves | still | sharp | 170 | 37 | the loop's own work, 2 of 2.2 ms at 256 | 0.0061 | 0 | 45 | 5.4 |
| cards | moving | sharp | 10 | 150 | the GPU, 1.5 of 1.8 ms at 16 | 11 | 9.5 | 0.37 | 2.6 |
| cards | moving | blur | over at 4 | 270 | the GPU, 4.3 of 4.3 ms at 4 | 34 | 71 | 22 | 5.6 |
| cards | still | sharp | 14 | 220 | the GPU, 1.6 of 1.7 ms at 16 | 7.8 | 9.6 | 0.47 | 2.7 |
| cards | still | blur | over at 4 | 320 | the GPU, 3.6 of 3.6 ms at 4 | 8 | 63 | 23 | 5.5 |
| films | moving | sharp | over at 4 | 2,048 or more | the GPU, 2.4 of 2.4 ms at 4 | 0.72 | 0.24 | 0.19 | 0.3 |
| films | moving | blur | over at 4 | 2,048 or more | the GPU, 8.5 of 8.5 ms at 4 | 4.3 | 10 | 0.013 | 0.52 |
| films | still | sharp | over at 4 | 2,048 or more | the GPU, 2.4 of 2.5 ms at 4 | 0 | 0.2 | 0.61 | 0.3 |
| films | still | blur | over at 4 | 2,048 or more | the GPU, 6.2 of 6.3 ms at 4 | 0 | 1.6 | 0.4 | 0.65 |
| films_deep | moving | sharp | over at 1 | 3 | the GPU, 2.3 of 2.4 ms at 1 | 0.75 | 0.033 | -148 | 1,568 |
| films_deep | moving | blur | over at 1 | 4 or more | the GPU, 7.7 of 8 ms at 1 | -2.7 | -21 | 517 | 2,390 |
| films_deep | still | sharp | over at 1 | 2 | the GPU, 2.3 of 2.4 ms at 1 | 0.34 | -0.075 | -174 | 1,600 |
| films_deep | still | blur | over at 1 | 3 | the GPU, 5.8 of 5.8 ms at 1 | -0.2 | -2.8 | -364 | 2,389 |
| surfaces | moving | sharp | 930 | 150 | describing, 2.6 of 2.9 ms at 2,048 | 3 | 1.9 | 0.5 | 0.16 |
| surfaces | moving | blur | 320 | 170 | describing, 9.9 of 10 ms at 2,048 | 18 | 4.3 | 2.6 | 1.3 |
| surfaces | still | sharp | 2,048 or more | 660 | describing, 1.1 of 1.4 ms at 2,048 | 0.014 | 1.7 | -0.46 | 0.17 |
| surfaces | still | blur | 2,048 or more | 310 | the GPU, 2 of 2.7 ms at 2,048 | 0.017 | 3.5 | 1.3 | 0.54 |
| suns | moving | sharp | 8; not drawn at 16 | 8 or more | the GPU, 0.49 of 0.56 ms at 8 | 0.8 | -0.17 | 4.8 | 17 |
| suns | moving | blur | 8; not drawn at 16 | 8 or more | the GPU, 0.82 of 0.87 ms at 8 | 4.6 | 1 | 7.3 | 19 |
| suns | still | sharp | 8; not drawn at 16 | 8 or more | the GPU, 0.49 of 0.56 ms at 8 | 0.47 | 0.77 | 8.2 | 15 |
| suns | still | blur | 8; not drawn at 16 | 8 or more | the GPU, 1.2 of 1.3 ms at 8 | 0.85 | -0.55 | -22 | 39 |
| labels | moving | sharp | 256 or more | 25 | the GPU, 0.44 of 0.54 ms at 256 | 0.59 | 0.041 | 0.67 | 0.32 |
| labels | moving | blur | 19 | 10 | the loop's own work, 4.9 of 5 ms at 32 | 4.2 | 0.11 | 4.2 | 3.2 |
| labels | still | sharp | 256 or more | 256 or more | the GPU, 0.26 of 0.31 ms at 256 | 0 | 0 | 0.026 | 0.0094 |
| labels | still | blur | 256 or more | 30 | the GPU, 0.6 of 0.64 ms at 256 | 0 | 0 | 0.16 | 0.0089 |
| objects | moving | sharp | 1,500 | 4,900 | describing, 1.8 of 2.3 ms at 4,000 | 2 | 0.27 | 0.27 | -0.0081 |
| objects | moving | blur | over at 1,000 | 2,900 | the GPU, 3.9 of 4.5 ms at 1,000 | 7.8 | 11 | 0.91 | 0.025 |
| objects | still | sharp | 7,900 | 16,000 or more | the GPU, 1.3 of 2.1 ms at 16,000 | 0 | 0.21 | 0.33 | 0.01 |
| objects | still | blur | 1,000 | 16,000 or more | the GPU, 3.4 of 3.5 ms at 4,000 | 0 | 1.8 | 1.2 | 0 |

What an author waits for before there is a package. The last three columns are for one thing more.

| kind |  | the script takes 1 s at | at the most | script, ms | build, ms | package, kB |
|---|---|---|---|---|---|---|
| shapes | moving | 960 | 3.3 s at 4,096 | 0.74 | 0.033 | 1.3 |
| shapes | still | 1,100 | 2.8 s at 4,096 | 0.61 | 0.017 | 0.92 |
| letters | moving | 2,700 | 1.3 s at 4,096 | 0.24 | 0.028 | 1.4 |
| letters | still | 4,096 or more | 0.34 s at 4,096 | 0.011 | 0 | 0.71 |
| curves | moving | 256 or more | 0.42 s at 256 | 0.83 | 0.042 | 1.4 |
| curves | still | over at 4 | 28 s at 256 | 108 | 0.035 | 1.1 |
| cards | moving | 31 | 17 s at 1,024 | 16 | 0.23 | 4.3 |
| cards | still | 29 | 16 s at 1,024 | 16 | 0.22 | 3.9 |
| films | moving | 2,048 or more | 0.53 s at 2,048 | 0.13 | 0.015 | 0.8 |
| films | still | 2,048 or more | 0.49 s at 2,048 | 0.1 | 0.01 | 0.53 |
| films_deep | moving | 64 or more | 0.32 s at 64 | -0.065 | 0.27 | 0 |
| films_deep | still | 64 or more | 0.35 s at 64 | -1.9 | -0.027 | 0 |
| surfaces | moving | 2,048 or more | 0.46 s at 2,048 | 0.1 | 0.028 | 1.1 |
| surfaces | still | 2,048 or more | 0.46 s at 2,048 | 0.078 | 0.045 | 1 |
| suns | moving | 16 or more | 0.38 s at 16 | 13 | 0.037 | 0.95 |
| suns | still | 16 or more | 0.32 s at 16 | 5.9 | 0 | 0.39 |
| labels | moving | 256 or more | 0.73 s at 256 | 1.6 | 0.11 | 4.9 |
| labels | still | 256 or more | 0.68 s at 256 | 1.9 | 0.11 | 4.9 |
| objects | moving | 7,200 | 1.9 s at 16,000 | 0.11 | 0.056 | 1.3 |
| objects | still | 16,000 or more | 0.83 s at 16,000 | 0.035 | 0.019 | 0.48 |

### shapes

Confetti: circles, squares, triangles and stars.

| count |  | script, s | build, s | package, MB | open, ms | picture covered |
|---|---|---|---|---|---|---|
| 64 | moving | 0.3 | 0 | 0.086 | 3.2 | 32% |
| 256 | moving | 0.5 | 0.0088 | 0.34 | 3.5 | 36% |
| 1,024 | moving | 1 | 0.03 | 1.4 | 13 | 41% |
| 4,096 | moving | 3.3 | 0.13 | 5.4 | 58 | 50% |
| 64 | still | 0.3 | 0 | 0.062 | 0.87 | 29% |
| 256 | still | 0.44 | 0.0055 | 0.24 | 2.3 | 35% |
| 1,024 | still | 0.89 | 0.018 | 0.94 | 7.9 | 41% |
| 4,096 | still | 2.8 | 0.071 | 3.8 | 33 | 50% |

| count |  |  | describe | make | both, in the loop | write | record | threads in all | GPU | a frame | described before | the plan | the video | the largest passes |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 64 | moving | sharp | 0.036 | 0.0091 | 0.17 | 0.039 | 0.2 | 1.1 | 0.26 | 0.22 | 0.26 | 0.022 | 1.8 | `engine.overlay2d.coverage2d.tiles` 39%, `engine.out.surface.loop.fused.linear` 29% |
| 256 | moving | sharp | 0.14 | 0.012 | 0.37 | 0.044 | 0.12 | 1.4 | 0.35 | 0.35 | 0.35 | 0.078 | 2 | `engine.overlay2d.coverage2d.tiles` 53%, `engine.out.surface.loop.fused.linear` 26% |
| 1,024 | moving | sharp | 0.66 | 0.022 | 1.3 | 0.1 | 0.13 | 3.2 | 0.5 | 0.51 | 0.51 | 0.23 | 2.5 | `engine.overlay2d.coverage2d.tiles` 63%, `engine.out.surface.loop.fused.linear` 21% |
| 4,096 | moving | sharp | 2.9 | 0.042 | 7.4 | 0.36 | 0.13 | 13 | 0.74 | 0.94 | 0.66 | 0.89 | 4.6 | `engine.overlay2d.coverage2d.tiles` 65%, `engine.out.surface.loop.fused.linear` 18% |
| 64 | still | sharp | 0.0057 | 0.008 | 0.065 | 0.037 | 0.13 | 0.83 | 0.25 | 0.26 | 0.26 | 0.033 | 2.5 | `engine.overlay2d.coverage2d.tiles` 38%, `engine.out.surface.loop.fused.linear` 30% |
| 256 | still | sharp | 0.007 | 0.0088 | 0.072 | 0.04 | 0.11 | 1 | 0.34 | 0.35 | 0.35 | 0.039 | 2.6 | `engine.overlay2d.coverage2d.tiles` 53%, `engine.out.surface.loop.fused.linear` 26% |
| 1,024 | still | sharp | 0.0089 | 0.011 | 0.085 | 0.099 | 0.11 | 1.8 | 0.51 | 0.51 | 0.51 | 0.064 | 2.8 | `engine.overlay2d.coverage2d.tiles` 63%, `engine.out.surface.loop.fused.linear` 21% |
| 4,096 | still | sharp | 0.0077 | 0.016 | 0.11 | 0.37 | 0.12 | 5.6 | 0.74 | 0.75 | 0.75 | 0.17 | 3.2 | `engine.overlay2d.coverage2d.tiles` 65%, `engine.out.surface.loop.fused.linear` 18% |

### letters

A page of prose, whose lines are drawn whole where they stand; moving, each letter bobs on a wave through them.

| count |  | script, s | build, s | package, MB | open, ms | picture covered |
|---|---|---|---|---|---|---|
| 64 | moving | 0.29 | 0 | 0.12 | 1.2 | 8% |
| 256 | moving | 0.38 | 0.032 | 0.42 | 3.3 | 10% |
| 1,024 | moving | 0.54 | 0.028 | 1.3 | 12 | 14% |
| 4,096 | moving | 1.3 | 0.11 | 5.5 | 50 | 22% |
| 64 | still | 0.27 | 0 | 0.061 | 0.48 | 8% |
| 256 | still | 0.28 | 0 | 0.22 | 0.61 | 10% |
| 1,024 | still | 0.31 | 0 | 0.55 | 1.1 | 14% |
| 4,096 | still | 0.34 | 0.012 | 2.7 | 3.3 | 22% |

| count |  |  | describe | make | both, in the loop | write | record | threads in all | GPU | a frame | described before | the plan | the video | the largest passes |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 64 | moving | sharp | 0.037 | 0.0089 | 0.16 | 0.038 | 0.23 | 1.1 | 0.21 | 0.19 | 0.19 | 0.039 | 1.8 | `engine.overlay2d.coverage2d.tiles` 40%, `engine.out.surface.loop.fused.linear` 22% |
| 256 | moving | sharp | 0.15 | 0.013 | 0.41 | 0.043 | 0.2 | 1.6 | 0.24 | 0.22 | 0.25 | 0.074 | 1.8 | `engine.overlay2d.coverage2d.tiles` 47%, `engine.out.surface.loop.fused.linear` 23% |
| 1,024 | moving | sharp | 0.77 | 0.022 | 1.6 | 0.042 | 0.23 | 3.4 | 0.33 | 0.34 | 0.34 | 0.26 | 2.1 | `engine.overlay2d.coverage2d.tiles` 49%, `engine.out.surface.loop.fused.linear` 20% |
| 4,096 | moving | sharp | 3.3 | 0.046 | 7.8 | 0.068 | 0.45 | 12 | 0.57 | 0.85 | 0.62 | 0.96 | 3.5 | `engine.overlay2d.coverage2d.tiles` 47%, `engine.out.surface.loop.fused.linear` 16% |
| 64 | still | sharp | 0.0054 | 0.008 | 0.071 | 0.049 | 0.18 | 0.93 | 0.2 | 0.18 | 0.19 | 0.032 | 2.5 | `engine.overlay2d.coverage2d.tiles` 39%, `engine.out.surface.loop.fused.linear` 21% |
| 256 | still | sharp | 0.0053 | 0.008 | 0.071 | 0.055 | 0.2 | 1 | 0.26 | 0.25 | 0.26 | 0.034 | 2.7 | `engine.overlay2d.coverage2d.tiles` 45%, `engine.out.surface.loop.fused.linear` 20% |
| 1,024 | still | sharp | 0.0056 | 0.008 | 0.071 | 0.1 | 0.23 | 1.2 | 0.34 | 0.35 | 0.34 | 0.035 | 2.6 | `engine.overlay2d.coverage2d.tiles` 48%, `engine.out.surface.loop.fused.linear` 19% |
| 4,096 | still | sharp | 0.0057 | 0.008 | 0.073 | 0.7 | 0.18 | 2.3 | 0.55 | 0.55 | 0.56 | 0.04 | 2.9 | `engine.overlay2d.coverage2d.tiles` 47%, `engine.out.surface.loop.fused.linear` 16% |

### curves

Ridge lines, one behind another: each a formula of its own, which moving changes in every picture.

| count |  | script, s | build, s | package, MB | open, ms | picture covered |
|---|---|---|---|---|---|---|
| 4 | moving | 0.41 | 0 | 0.0073 | 15 | 9% |
| 16 | moving | 0.26 | 0 | 0.025 | 41 | 17% |
| 64 | moving | 0.27 | 0 | 0.093 | 100 | 30% |
| 256 | moving | 0.42 | 0.012 | 0.37 | – | – |
| 4 | still | 1.3 | 0 | 0.0078 | 15 | 9% |
| 16 | still | 1.9 | 0 | 0.021 | 41 | 17% |
| 64 | still | 7.1 | 0 | 0.075 | 100 | 30% |
| 256 | still | 28 | 0.011 | 0.29 | 387 | 68% |

| count |  |  | describe | make | both, in the loop | write | record | threads in all | GPU | a frame | described before | the plan | the video | the largest passes |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 4 | moving | sharp | 14 | 0.035 | 23 | 0.1 | 0.28 | 27 | 0.3 | 2 | 0.37 | 2.5 | 5.1 | `engine.overlay2d.coverage2d.tiles` 39%, `engine.out.surface.loop.fused.linear` 24% |
| 16 | moving | sharp | 41 | 0.053 | 63 | 0.27 | 0.21 | 72 | 0.43 | 5.4 | 0.86 | 6.4 | 13 | `engine.overlay2d.coverage2d.tiles` 46%, `engine.out.surface.loop.fused.linear` 19% |
| 64 | moving | sharp | 101 | 0.058 | 158 | 0.77 | 0.24 | 179 | 0.73 | 13 | 1.9 | 13 | 29 | `engine.overlay2d.coverage2d.tiles` 51%, `engine.out.surface.loop.fused.linear` 13% |
| 4 | still | sharp | 0.0053 | 0.008 | 0.071 | 0.13 | 0.17 | 1.6 | 0.3 | 0.31 | 0.28 | 0.033 | 2.6 | `engine.overlay2d.coverage2d.tiles` 39%, `engine.out.surface.loop.fused.linear` 24% |
| 16 | still | sharp | 0.0054 | 0.008 | 0.07 | 0.39 | 0.19 | 2.8 | 0.46 | 0.47 | 0.41 | 0.038 | 2.8 | `engine.overlay2d.coverage2d.tiles` 46%, `engine.out.surface.loop.fused.linear` 19% |
| 64 | still | sharp | 0.0058 | 0.008 | 0.088 | 1.6 | 0.19 | 6.2 | 0.74 | 0.75 | 0.76 | 0.061 | 3 | `engine.overlay2d.coverage2d.tiles` 53%, `engine.out.surface.loop.fused.linear` 13% |
| 256 | still | sharp | 0.007 | 0.0085 | 0.13 | 10 | 0.37 | 37 | 1.8 | 2.1 | 3 | 0.12 | 6.3 | `engine.overlay2d.coverage2d.count` 64%, `engine.overlay2d.coverage2d.tiles` 15% |

### cards

Drawn cards that hang in a hall: each a plate with a translucent glow, a small chart and a word: seven shapes and four letters.

| count |  | script, s | build, s | package, MB | open, ms | picture covered |
|---|---|---|---|---|---|---|
| 4 | moving | 0.52 | 0 | 0.038 | 0.92 | 34% |
| 16 | moving | 0.67 | 0.0053 | 0.13 | 2 | 40% |
| 64 | moving | 1.5 | 0.016 | 0.49 | 6.2 | 42% |
| 256 | moving | 4.4 | 0.056 | 1.4 | 24 | 45% |
| 1,024 | moving | 17 | 0.23 | 4.7 | 102 | 51% |
| 4 | still | 0.39 | 0 | 0.19 | 1.3 | 36% |
| 16 | still | 0.71 | 0 | 0.27 | 1.9 | 39% |
| 64 | still | 1.5 | 0.014 | 0.62 | 5.6 | 42% |
| 256 | still | 4.3 | 0.051 | 1.5 | 21 | 45% |
| 1,024 | still | 16 | 0.22 | 4.5 | 91 | 51% |

| count |  |  | describe | make | both, in the loop | write | record | threads in all | GPU | a frame | described before | the plan | the video | the largest passes |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 4 | moving | sharp | 0.026 | 0.053 | 0.2 | 0.54 | 1.7 | 2.2 | 1.3 | 1.3 | 1.3 | 0.035 | 3.1 | `engine.view3d.build` 43%, `engine.view3d.tail[4]` 22% |
| 16 | moving | sharp | 0.095 | 0.18 | 0.51 | 0.1 | 0.62 | 1.6 | 1.5 | 1.8 | 1.6 | 0.056 | 5.4 | `engine.view3d.build` 51%, `engine.view3d.tail[4]` 17% |
| 64 | moving | sharp | 0.42 | 0.73 | 1.6 | 0.11 | 0.25 | 2.7 | 1.9 | 2 | 2 | 0.11 | 4 | `engine.view3d.build` 57%, `engine.view3d.tail[4]` 16% |
| 256 | moving | sharp | 2 | 2.7 | 6.5 | 0.22 | 0.37 | 7.9 | 2.6 | 2.7 | 2.7 | 0.47 | 5.9 | `engine.view3d.build` 64%, `engine.view3d.tail[4]` 12% |
| 1,024 | moving | sharp | 11 | 9.9 | 28 | 0.54 | 0.33 | 31 | 4.6 | 4.6 | 4.6 | 1.6 | 8.8 | `engine.view3d.build` 80%, `engine.view3d.tail[4]` 7% |
| 4 | moving | blur | 0.07 | 0.3 | 0.63 | 0.62 | 1.5 | 3.2 | 4.3 | 4.3 | 4.2 | 0.04 | 36 | `engine.shutter.shutter.picture` 27%, `engine.shutter.shutter.glass.build1` 13% |
| 16 | moving | blur | 0.28 | 1.2 | 2 | 0.35 | 0.65 | 4 | 5.2 | 5.2 | 5.2 | 0.046 | 8.1 | `engine.shutter.shutter.picture` 27%, `engine.shutter.shutter.glass.build1` 15% |
| 64 | moving | blur | 1.2 | 4.5 | 7.7 | 1.3 | 0.56 | 11 | 6 | 6 | 6 | 0.16 | 8.6 | `engine.shutter.shutter.picture` 24%, `engine.shutter.shutter.glass.build0` 19% |
| 256 | moving | blur | 6.9 | 19 | 34 | 5.7 | 1.4 | 42 | 7.5 | 7.5 | 7.5 | 0.76 | 12 | `engine.shutter.shutter.glass.build0` 22%, `engine.shutter.shutter.glass.build1` 22% |
| 1,024 | moving | blur | 33 | 73 | 171 | 23 | 1.3 | 197 | 12 | 14 | 12 | 4 | 23 | `engine.shutter.shutter.glass.build0` 31%, `engine.shutter.shutter.glass.build1` 31% |
| 4 | still | sharp | 0.025 | 0.082 | 0.19 | 0.03 | 0.22 | 1 | 1.3 | 1.4 | 1.4 | 0.037 | 4.4 | `engine.view3d.build` 41%, `engine.view3d.tail[4]` 21% |
| 16 | still | sharp | 0.079 | 0.22 | 0.47 | 0.06 | 0.22 | 1.4 | 1.6 | 1.6 | 1.7 | 0.049 | 4.8 | `engine.view3d.build` 48%, `engine.view3d.tail[4]` 19% |
| 64 | still | sharp | 0.3 | 0.76 | 1.5 | 0.11 | 0.24 | 2.6 | 1.9 | 2 | 2 | 0.099 | 5 | `engine.view3d.build` 55%, `engine.view3d.tail[4]` 16% |
| 256 | still | sharp | 1.2 | 2.6 | 5.7 | 0.23 | 0.27 | 7.1 | 2.6 | 2.7 | 2.7 | 0.26 | 5.8 | `engine.view3d.build` 64%, `engine.view3d.tail[4]` 12% |
| 1,024 | still | sharp | 7.2 | 10 | 22 | 0.56 | 0.3 | 24 | 4.7 | 4.7 | 4.7 | 0.95 | 8.7 | `engine.view3d.build` 80%, `engine.view3d.tail[4]` 7% |
| 4 | still | blur | 0.036 | 0.31 | 0.51 | 0.14 | 0.64 | 2.3 | 3.6 | 3.6 | 3.6 | 0.015 | 6 | `engine.shutter.shutter.glass.build1` 17%, `engine.shutter.shutter.glass.build0` 16% |
| 16 | still | blur | 0.11 | 1.1 | 1.6 | 0.36 | 0.69 | 3.7 | 4.1 | 4.2 | 4.2 | 0.022 | 6.5 | `engine.shutter.shutter.glass.build1` 21%, `engine.shutter.shutter.glass.build0` 20% |
| 64 | still | blur | 0.35 | 4 | 5.7 | 1.3 | 0.54 | 8.8 | 4.8 | 4.8 | 4.8 | 0.051 | 7.2 | `engine.shutter.shutter.glass.build1` 22%, `engine.shutter.shutter.glass.build0` 22% |
| 256 | still | blur | 1.7 | 16 | 23 | 5.7 | 0.66 | 30 | 6.3 | 6.4 | 6.3 | 0.16 | 9.1 | `engine.shutter.shutter.glass.build0` 28%, `engine.shutter.shutter.glass.build1` 27% |
| 1,024 | still | blur | 7.9 | 64 | 116 | 23 | 0.78 | 142 | 10 | 11 | 10 | 0.74 | 16 | `engine.shutter.shutter.glass.build0` 36%, `engine.shutter.shutter.glass.build1` 36% |

### films

See-through films, two over one another at a point whatever their count.

| count |  | script, s | build, s | package, MB | open, ms | picture covered |
|---|---|---|---|---|---|---|
| 4 | moving | 0.37 | 0 | 0.0097 | 0.58 | 94% |
| 32 | moving | 0.26 | 0 | 0.032 | 1.3 | 97% |
| 256 | moving | 0.31 | 0.031 | 0.21 | 4.1 | 99% |
| 2,048 | moving | 0.53 | 0.059 | 1.6 | 30 | 100% |
| 4 | still | 0.41 | 0.016 | 0.16 | 0.63 | 95% |
| 32 | still | 0.26 | 0 | 0.17 | 0.85 | 97% |
| 256 | still | 0.3 | 0.021 | 0.29 | 2.7 | 99% |
| 2,048 | still | 0.49 | 0.04 | 1.2 | 19 | 100% |

| count |  |  | describe | make | both, in the loop | write | record | threads in all | GPU | a frame | described before | the plan | the video | the largest passes |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 4 | moving | sharp | 0.0093 | 0.016 | 0.094 | 0.034 | 0.22 | 0.99 | 2.4 | 2.4 | 2.4 | 0.039 | 4.4 | `engine.view3d.build` 48%, `engine.view3d.resolve` 16% |
| 32 | moving | sharp | 0.025 | 0.022 | 0.15 | 0.42 | 1.4 | 1.9 | 3 | 3 | 3.1 | 0.052 | 5.1 | `engine.view3d.build` 54%, `engine.view3d.resolve` 12% |
| 256 | moving | sharp | 0.16 | 0.077 | 0.41 | 0.062 | 0.3 | 1.4 | 3.4 | 3.5 | 3.5 | 0.07 | 5.3 | `engine.view3d.build` 54%, `engine.view3d.resolve` 11% |
| 2,048 | moving | sharp | 1.5 | 0.51 | 2.7 | 0.092 | 0.61 | 4.2 | 4 | 4 | 4 | 0.44 | 6.6 | `engine.view3d.build` 54%, `engine.view3d.resolve` 10% |
| 4 | moving | blur | 0.025 | 0.062 | 0.22 | 0.16 | 0.64 | 2.1 | 8.5 | 8.5 | 8.7 | 0.017 | 11 | `engine.shutter.shutter.picture` 32%, `engine.shutter.shutter.glass.build1` 14% |
| 32 | moving | blur | 0.1 | 0.35 | 0.83 | 0.71 | 2.4 | 3.9 | 9.7 | 9.8 | 9.9 | 0.025 | 12 | `engine.shutter.shutter.picture` 26%, `engine.shutter.shutter.glass.build0` 18% |
| 256 | moving | blur | 0.77 | 2.7 | 4.9 | 0.2 | 1.7 | 7.7 | 10 | 10 | 10 | 0.11 | 13 | `engine.shutter.shutter.picture` 23%, `engine.shutter.shutter.glass.build1` 20% |
| 2,048 | moving | blur | 8.5 | 21 | 42 | 0.39 | 1.5 | 46 | 11 | 11 | 11 | 1.1 | 16 | `engine.shutter.shutter.picture` 22%, `engine.shutter.shutter.glass.build0` 21% |
| 4 | still | sharp | 0.0075 | 0.039 | 0.085 | 0.03 | 0.24 | 0.99 | 2.4 | 2.4 | 2.4 | 0.035 | 5.3 | `engine.view3d.build` 46%, `engine.view3d.resolve` 17% |
| 32 | still | sharp | 0.0088 | 0.045 | 0.094 | 0.038 | 0.25 | 1 | 3.2 | 3.3 | 3.3 | 0.036 | 5.9 | `engine.view3d.build` 53%, `engine.view3d.resolve` 12% |
| 256 | still | sharp | 0.014 | 0.09 | 0.18 | 0.051 | 0.25 | 1.1 | 3.4 | 3.4 | 3.5 | 0.044 | 6.6 | `engine.view3d.build` 53%, `engine.view3d.resolve` 11% |
| 2,048 | still | sharp | 0.014 | 0.45 | 0.67 | 0.2 | 1.2 | 2.3 | 4 | 4 | 4 | 0.091 | 7 | `engine.view3d.build` 53%, `engine.view3d.resolve` 10% |
| 4 | still | blur | 0.015 | 0.061 | 0.15 | 0.15 | 0.73 | 2 | 6.2 | 6.3 | 6.3 | 0.012 | 8.4 | `engine.shutter.shutter.glass.build1` 19%, `engine.shutter.shutter.glass.build0` 19% |
| 32 | still | blur | 0.016 | 0.1 | 0.24 | 0.17 | 1.1 | 2.3 | 8 | 8.1 | 8.2 | 0.056 | 11 | `engine.shutter.shutter.glass.build1` 24%, `engine.shutter.shutter.glass.build0` 24% |
| 256 | still | blur | 0.026 | 0.47 | 0.83 | 0.081 | 0.94 | 2.9 | 8.3 | 8.3 | 8.3 | 0.016 | 11 | `engine.shutter.shutter.glass.build0` 23%, `engine.shutter.shutter.glass.build1` 23% |
| 2,048 | still | blur | 0.03 | 3.3 | 5.5 | 0.34 | 1.4 | 8.5 | 9.4 | 9.5 | 9.5 | 0.016 | 11 | `engine.shutter.shutter.glass.build0` 25%, `engine.shutter.shutter.glass.build1` 25% |

### films_deep

512 films, of which n lie over one another at a point.

| count |  | script, s | build, s | package, MB | open, ms | picture covered |
|---|---|---|---|---|---|---|
| 1 | moving | 0.38 | 0.037 | 0.42 | 7.5 | 98% |
| 4 | moving | 0.54 | 0.018 | 0.42 | 8.1 | 100% |
| 16 | moving | 0.33 | 0.041 | 0.42 | 7.4 | 100% |
| 64 | moving | 0.32 | 0.053 | 0.42 | – | – |
| 1 | still | 0.36 | 0.034 | 0.43 | 5.1 | 98% |
| 4 | still | 0.48 | 0.012 | 0.43 | 5.2 | 100% |
| 16 | still | 0.44 | 0.012 | 0.43 | 5.1 | 100% |
| 64 | still | 0.35 | 0.011 | 0.43 | – | – |

| count |  |  | describe | make | both, in the loop | write | record | threads in all | GPU | a frame | described before | the plan | the video | the largest passes |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 1 | moving | sharp | 0.34 | 0.14 | 0.73 | 0.071 | 0.4 | 1.8 | 2.3 | 2.3 | 2.3 | 0.12 | 4.4 | `engine.view3d.build` 43%, `engine.view3d.resolve` 16% |
| 4 | moving | sharp | 0.34 | 0.14 | 0.78 | 0.38 | 2 | 2.9 | 5.6 | 5.7 | 5.7 | 0.11 | 7.6 | `engine.view3d.build` 61%, `engine.view3d.tail[4]` 7% |
| 16 | moving | sharp | 0.35 | 0.14 | 0.96 | 0.063 | 0.5 | 2.7 | 24 | 24 | 24 | 0.11 | 23 | `engine.view3d.build` 52%, `engine.view3d.resolve` 7% |
| 1 | moving | blur | 1.7 | 5.3 | 9.5 | 0.14 | 0.87 | 12 | 7.7 | 7.7 | 7.8 | 0.25 | 10 | `engine.shutter.shutter.picture` 31%, `engine.shutter.shutter.glass.build1` 14% |
| 4 | moving | blur | 1.7 | 5.3 | 10 | 0.43 | 2.1 | 13 | 15 | 15 | 15 | 0.24 | 18 | `engine.shutter.shutter.glass.build0` 25%, `engine.shutter.shutter.glass.build1` 25% |
| 1 | still | sharp | 0.013 | 0.15 | 0.23 | 0.73 | 1.2 | 1.5 | 2.3 | 2.4 | 2.4 | 0.049 | 6.4 | `engine.view3d.build` 44%, `engine.view3d.resolve` 16% |
| 4 | still | sharp | 0.013 | 0.15 | 0.27 | 0.4 | 2.3 | 2.6 | 5.8 | 5.8 | 5.8 | 0.048 | 8.7 | `engine.view3d.build` 62%, `engine.view3d.tail[4]` 7% |
| 16 | still | sharp | 0.017 | 0.14 | 0.3 | 0.087 | 0.53 | 2 | 25 | 25 | 25 | 0.05 | 27 | `engine.view3d.build` 51%, `engine.view3d.resolve` 7% |
| 1 | still | blur | 0.026 | 0.91 | 1.3 | 1 | 2.3 | 4.5 | 5.8 | 5.8 | 5.8 | 0.014 | 7.6 | `engine.shutter.shutter.glass.build1` 18%, `engine.shutter.shutter.glass.build0` 18% |
| 4 | still | blur | 0.026 | 0.9 | 1.4 | 0.25 | 2 | 4.8 | 13 | 13 | 13 | 0.012 | 15 | `engine.shutter.shutter.glass.build0` 29%, `engine.shutter.shutter.glass.build1` 28% |

### surfaces

Sails: small sheets, each given by a formula of its own; moving, the formula has the time in it.

| count |  | script, s | build, s | package, MB | open, ms | picture covered |
|---|---|---|---|---|---|---|
| 4 | moving | 0.3 | 0 | 0.011 | 0.6 | 50% |
| 32 | moving | 0.26 | 0 | 0.042 | 1.5 | 53% |
| 256 | moving | 0.28 | 0.044 | 0.29 | 8.4 | 49% |
| 2,048 | moving | 0.46 | 0.094 | 2.3 | 65 | 54% |
| 4 | still | 0.3 | 0 | 0.16 | 0.77 | 50% |
| 32 | still | 0.26 | 0 | 0.19 | 1.5 | 52% |
| 256 | still | 0.32 | 0.01 | 0.42 | 8.2 | 49% |
| 2,048 | still | 0.46 | 0.091 | 2.3 | 61 | 54% |

| count |  |  | describe | make | both, in the loop | write | record | threads in all | GPU | a frame | described before | the plan | the video | the largest passes |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 4 | moving | sharp | 0.016 | 0.018 | 0.1 | 0.048 | 2.4 | 1.1 | 0.32 | 0.26 | 0.34 | 0.034 | 2 | `engine.out.surface.view3d.raster.linear` 84%, `engine.out.surface.opaque` 12% |
| 32 | moving | sharp | 0.081 | 0.059 | 0.28 | 0.049 | 0.33 | 1 | 0.39 | 0.32 | 0.4 | 0.055 | 2 | `engine.out.surface.view3d.raster.linear` 81%, `engine.out.surface.opaque` 16% |
| 256 | moving | sharp | 0.73 | 0.4 | 1.5 | 0.28 | 0.87 | 3 | 0.48 | 0.48 | 0.4 | 0.2 | 2.3 | `engine.out.surface.view3d.raster.linear` 77%, `engine.out.surface.opaque` 20% |
| 2,048 | moving | sharp | 6.1 | 3.8 | 14 | 0.98 | 1.1 | 18 | 0.76 | 1.3 | 0.76 | 1.5 | 4.1 | `engine.out.surface.view3d.raster.linear` 62%, `engine.out.surface.opaque` 27% |
| 4 | moving | blur | 0.075 | 0.03 | 0.22 | 1.1 | 2.7 | 2.9 | 1.2 | 1.3 | 1 | 0.021 | 3.4 | `engine.shutter.shutter.picture` 19%, `engine.shutter.shutter.motion1` 12% |
| 32 | moving | blur | 0.54 | 0.13 | 0.94 | 0.29 | 1.1 | 2.9 | 1.5 | 1.6 | 1.6 | 0.083 | 3.6 | `engine.shutter.shutter.picture` 16%, `engine.shutter.shutter.motion1` 12% |
| 256 | moving | blur | 4.2 | 0.9 | 6.9 | 0.58 | 1.9 | 9.9 | 2.1 | 2.2 | 2.2 | 0.72 | 4.9 | `engine.shutter.shutter.motion1` 12%, `engine.shutter.shutter.motion0` 12% |
| 2,048 | moving | blur | 37 | 8.7 | 66 | 1.1 | 6.1 | 76 | 4.4 | 5.6 | 4.8 | 4.8 | 13 | `engine.expr_surface.expr.fixup` 10%, `engine.shutter.shutter.motion0` 9% |
| 4 | still | sharp | 0.0077 | 0.044 | 0.085 | 0.028 | 0.14 | 0.67 | 0.31 | 0.32 | 0.32 | 0.11 | 1.2 | `engine.out.surface.view3d.raster.linear` 86%, `engine.out.surface.opaque` 13% |
| 32 | still | sharp | 0.0099 | 0.077 | 0.14 | 0.029 | 0.17 | 0.75 | 0.38 | 0.37 | 0.4 | 0.047 | 1.3 | `engine.out.surface.view3d.raster.linear` 82%, `engine.out.surface.opaque` 16% |
| 256 | still | sharp | 0.019 | 0.36 | 0.63 | 0.12 | 2.6 | 1.9 | 0.46 | 0.44 | 0.38 | 0.11 | 1.5 | `engine.out.surface.view3d.raster.linear` 78%, `engine.out.surface.opaque` 21% |
| 2,048 | still | sharp | 0.044 | 3.4 | 4.6 | 0.46 | 1.4 | 7 | 0.77 | 0.72 | 0.68 | 0.73 | 2.6 | `engine.out.surface.view3d.raster.linear` 66%, `engine.out.surface.opaque` 29% |
| 4 | still | blur | 0.015 | 0.064 | 0.15 | 0.52 | 0.83 | 1.5 | 0.72 | 0.6 | 0.61 | 0.016 | 2.4 | `engine.shutter.shutter.motion1` 17%, `engine.shutter.shutter.view1` 16% |
| 32 | still | blur | 0.018 | 0.14 | 0.26 | 0.092 | 0.36 | 1.3 | 0.82 | 0.87 | 0.8 | 0.03 | 2.6 | `engine.out.surface.linear` 17%, `engine.shutter.shutter.view1` 17% |
| 256 | still | blur | 0.032 | 0.8 | 1.2 | 0.62 | 2.1 | 3 | 1 | 1.1 | 0.89 | 0.076 | 2.9 | `engine.out.surface.linear` 18%, `engine.shutter.shutter.view1` 18% |
| 2,048 | still | blur | 0.062 | 7 | 9.9 | 1.1 | 3.9 | 14 | 2 | 2.1 | 2.1 | 0.58 | 4.6 | `engine.shutter.shutter.view0` 20%, `engine.shutter.shutter.view1` 20% |

### suns

n lamps far away, each from a side and in a colour of its own, over one hall; together as bright as one.

| count |  | script, s | build, s | package, MB | open, ms | picture covered |
|---|---|---|---|---|---|---|
| 1 | moving | 0.35 | 0.014 | 0.99 | 1.8 | 59% |
| 2 | moving | 0.42 | 0.0056 | 0.99 | 1.7 | 59% |
| 4 | moving | 0.4 | 0 | 0.99 | 1.7 | 59% |
| 8 | moving | 0.27 | 0 | 0.99 | 1.8 | 59% |
| 16 | moving | 0.38 | 0 | 1 | – | – |
| 1 | still | 0.35 | 0.014 | 1.1 | 1.9 | 59% |
| 2 | still | 0.3 | 0.0068 | 1.1 | 1.9 | 59% |
| 4 | still | 0.28 | 0 | 1.1 | 1.8 | 59% |
| 8 | still | 0.27 | 0 | 1.1 | 1.9 | 59% |
| 16 | still | 0.32 | 0 | 1.1 | – | – |

| count |  |  | describe | make | both, in the loop | write | record | threads in all | GPU | a frame | described before | the plan | the video | the largest passes |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 1 | moving | sharp | 0.0095 | 0.17 | 0.075 | 0.099 | 0.25 | 0.68 | 0.38 | 0.39 | 0.4 | 0.14 | 2.2 | `engine.out.surface.view3d.raster.linear` 74%, `engine.out.surface.opaque` 25% |
| 2 | moving | sharp | 0.01 | 0.18 | 0.077 | 0.037 | 0.14 | 0.62 | 0.39 | 0.41 | 0.43 | 0.037 | 2 | `engine.out.surface.view3d.raster.linear` 74%, `engine.out.surface.opaque` 25% |
| 4 | moving | sharp | 0.011 | 0.17 | 0.078 | 0.038 | 0.17 | 0.61 | 0.43 | 0.44 | 0.46 | 0.036 | 2 | `engine.out.surface.view3d.raster.linear` 77%, `engine.out.surface.opaque` 23% |
| 8 | moving | sharp | 0.014 | 0.17 | 0.084 | 0.05 | 0.18 | 0.64 | 0.49 | 0.52 | 0.52 | 0.039 | 2 | `engine.out.surface.view3d.raster.linear` 79%, `engine.out.surface.opaque` 21% |
| 16 | moving | sharp | not drawn: frame: frame preparation failed: tier1.lamps: more than 8 lamps | – | – | – | – | – | – | – | – | – | – | – |
| 1 | moving | blur | 0.02 | 0.21 | 0.16 | 0.062 | 0.77 | 1 | 0.69 | 0.59 | 0.76 | 0.014 | 2.4 | `engine.view3d.resolve` 34%, `engine.composite.compose.0` 33% |
| 2 | moving | blur | 0.025 | 0.21 | 0.16 | 0.086 | 0.26 | 0.92 | 0.73 | 0.72 | 0.77 | 0.015 | 2.3 | `engine.view3d.resolve` 35%, `engine.composite.compose.0` 32% |
| 4 | moving | blur | 0.034 | 0.21 | 0.17 | 0.063 | 0.24 | 0.87 | 0.74 | 0.79 | 0.8 | 0.016 | 2.4 | `engine.view3d.resolve` 38%, `engine.composite.compose.0` 31% |
| 8 | moving | blur | 0.053 | 0.21 | 0.2 | 0.078 | 0.25 | 0.93 | 0.82 | 0.85 | 0.88 | 0.022 | 2.4 | `engine.view3d.resolve` 43%, `engine.composite.compose.0` 28% |
| 16 | moving | blur | not drawn: frame: frame preparation failed: tier1.lamps: more than 8 lamps | – | – | – | – | – | – | – | – | – | – | – |
| 1 | still | sharp | 0.012 | 0.2 | 0.093 | 0.047 | 0.24 | 0.69 | 0.38 | 0.32 | 0.41 | 0.038 | 1.3 | `engine.out.surface.view3d.raster.linear` 74%, `engine.out.surface.opaque` 25% |
| 2 | still | sharp | 0.012 | 0.19 | 0.086 | 0.06 | 0.17 | 0.66 | 0.4 | 0.41 | 0.43 | 0.04 | 1.3 | `engine.out.surface.view3d.raster.linear` 75%, `engine.out.surface.opaque` 25% |
| 4 | still | sharp | 0.013 | 0.2 | 0.09 | 0.033 | 0.15 | 0.67 | 0.43 | 0.45 | 0.45 | 0.04 | 1.3 | `engine.out.surface.view3d.raster.linear` 76%, `engine.out.surface.opaque` 23% |
| 8 | still | sharp | 0.015 | 0.2 | 0.089 | 0.048 | 0.17 | 0.64 | 0.49 | 0.52 | 0.54 | 0.04 | 1.4 | `engine.out.surface.view3d.raster.linear` 79%, `engine.out.surface.opaque` 21% |
| 16 | still | sharp | not drawn: frame: frame preparation failed: tier1.lamps: more than 8 lamps | – | – | – | – | – | – | – | – | – | – | – |
| 1 | still | blur | 0.02 | 0.25 | 0.19 | 0.12 | 0.44 | 1.2 | 0.93 | 1 | 0.97 | 0.016 | 2.5 | `engine.shutter.shutter.view1` 19%, `engine.shutter.shutter.view0` 16% |
| 2 | still | blur | 0.021 | 0.25 | 0.19 | 0.11 | 0.66 | 1.3 | 0.93 | 0.89 | 1 | 0.018 | 2.5 | `engine.shutter.shutter.view1` 19%, `engine.shutter.shutter.view0` 16% |
| 4 | still | blur | 0.023 | 0.25 | 0.19 | 0.22 | 0.37 | 1.2 | 1 | 1.1 | 1.1 | 0.015 | 2.5 | `engine.shutter.shutter.view1` 20%, `engine.shutter.shutter.view0` 19% |
| 8 | still | blur | 0.026 | 0.25 | 0.19 | 0.13 | 0.37 | 1.1 | 1.2 | 1.3 | 1.3 | 0.015 | 2.6 | `engine.shutter.shutter.view1` 24%, `engine.shutter.shutter.view0` 23% |
| 16 | still | blur | not drawn: frame: frame preparation failed: tier1.lamps: more than 8 lamps | – | – | – | – | – | – | – | – | – | – | – |

### panels

n bright panels under the ceiling of one hall, as a room has its lamps; together as bright as one.

| count |  | script, s | build, s | package, MB | open, ms | picture covered |
|---|---|---|---|---|---|---|
| 1 | moving | not built: error NOT_DRAWN_YET: node 26 (Light "panel0") is a Rectangle light, which is not drawn yet; a Directional and an Environment are | – | – | – | – |
| 1 | still | not built: error NOT_DRAWN_YET: node 26 (Light "panel0") is a Rectangle light, which is not drawn yet; a Directional and an Environment are | – | – | – | – |

| count |  |  | describe | make | both, in the loop | write | record | threads in all | GPU | a frame | described before | the plan | the video | the largest passes |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|

### labels

A globe with the names of n places, which stay beside them as the camera goes round.

| count |  | script, s | build, s | package, MB | open, ms | picture covered |
|---|---|---|---|---|---|---|
| 4 | moving | 0.27 | 0 | 0.18 | 0.76 | 23% |
| 16 | moving | 0.33 | 0 | 0.23 | 1.1 | 23% |
| 32 | moving | 0.38 | 0.037 | 0.31 | 3.7 | 23% |
| 64 | moving | 0.43 | 0.0093 | 0.48 | 2.4 | 23% |
| 256 | moving | 0.73 | 0.03 | 1.4 | 12 | 23% |
| 4 | still | 0.27 | 0 | 0.18 | 0.74 | 23% |
| 16 | still | 0.28 | 0 | 0.23 | 1.1 | 23% |
| 32 | still | 0.35 | 0.036 | 0.31 | 1.5 | 23% |
| 64 | still | 0.32 | 0.0085 | 0.48 | 2.4 | 23% |
| 256 | still | 0.68 | 0.03 | 1.4 | 7.5 | 23% |

| count |  |  | describe | make | both, in the loop | write | record | threads in all | GPU | a frame | described before | the plan | the video | the largest passes |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 4 | moving | sharp | 0.011 | 0.037 | 0.092 | 0.17 | 0.5 | 2.5 | 0.26 | 0.3 | 0.32 | 0.036 | 2.1 | `engine.out.surface.view3d.raster.linear` 82%, `engine.out.surface.opaque` 16% |
| 16 | moving | sharp | 0.018 | 0.04 | 0.12 | 0.049 | 0.17 | 6.4 | 0.25 | 0.5 | 0.46 | 0.041 | 2.2 | `engine.out.surface.view3d.raster.linear` 82%, `engine.out.surface.opaque` 15% |
| 32 | moving | sharp | 0.024 | 0.038 | 0.13 | 0.08 | 0.29 | 9.2 | 0.25 | 0.71 | 0.69 | 0.041 | 2.2 | `engine.out.surface.view3d.raster.linear` 78%, `engine.out.surface.opaque` 18% |
| 64 | moving | sharp | 0.042 | 0.04 | 0.18 | 0.058 | 0.24 | 1.3 | 0.38 | 0.37 | 0.38 | 0.059 | 2.2 | `engine.out.surface.view3d.raster.linear` 57%, `engine.overlay2d.coverage2d.tiles` 14% |
| 256 | moving | sharp | 0.15 | 0.048 | 0.41 | 0.17 | 0.26 | 2 | 0.44 | 0.43 | 0.55 | 0.11 | 2.4 | `engine.out.surface.view3d.raster.linear` 47%, `engine.overlay2d.coverage2d.tiles` 16% |
| 4 | moving | blur | 0.048 | 0.07 | 0.25 | 0.67 | 1.6 | 14 | 0.87 | 0.98 | 1.1 | 0.019 | 3.2 | `engine.shutter.shutter.picture` 33%, `engine.shutter.shutter.motion1` 12% |
| 16 | moving | blur | 0.095 | 0.072 | 0.36 | 0.5 | 1.3 | 44 | 0.92 | 2.7 | 3.2 | 0.029 | 5.3 | `engine.shutter.shutter.picture` 31%, `engine.shutter.shutter.overlays` 12% |
| 32 | moving | blur | 0.15 | 0.074 | 0.46 | 0.31 | 0.46 | 64 | 0.94 | 4.9 | 5.1 | 0.097 | 7.5 | `engine.shutter.shutter.picture` 30%, `engine.shutter.shutter.overlays` 13% |
| 64 | moving | blur | 0.27 | 0.079 | 0.58 | 0.43 | 1.2 | 5.3 | 2 | 2 | 2 | 0.059 | 4 | `engine.overlay2d.coverage2d.tiles` 19%, `engine.shutter.shutter.picture` 16% |
| 256 | moving | blur | 1.1 | 0.1 | 1.8 | 1 | 1.4 | 9.2 | 2.6 | 2.6 | 2.6 | 0.19 | 4.9 | `engine.overlay2d.coverage2d.tiles` 21%, `engine.shutter.shutter.picture` 13% |
| 4 | still | sharp | 0.0073 | 0.039 | 0.082 | 0.13 | 3.1 | 1.1 | 0.25 | 0.2 | 0.25 | 0.037 | 1.2 | `engine.out.surface.view3d.raster.linear` 84%, `engine.out.surface.opaque` 14% |
| 16 | still | sharp | 0.0075 | 0.039 | 0.079 | 0.034 | 0.38 | 0.75 | 0.25 | 0.2 | 0.26 | 0.037 | 1.2 | `engine.out.surface.view3d.raster.linear` 85%, `engine.out.surface.opaque` 14% |
| 32 | still | sharp | 0.0071 | 0.039 | 0.082 | 0.042 | 0.52 | 0.92 | 0.25 | 0.23 | 0.23 | 0.036 | 1.2 | `engine.out.surface.view3d.raster.linear` 84%, `engine.out.surface.opaque` 15% |
| 64 | still | sharp | 0.0071 | 0.039 | 0.079 | 0.038 | 0.21 | 0.91 | 0.26 | 0.25 | 0.26 | 0.041 | 1.2 | `engine.out.surface.view3d.raster.linear` 73%, `engine.out.surface.opaque` 12% |
| 256 | still | sharp | 0.0075 | 0.039 | 0.085 | 0.035 | 0.22 | 1.2 | 0.26 | 0.26 | 0.25 | 0.051 | 1.3 | `engine.out.surface.view3d.raster.linear` 70%, `engine.out.surface.opaque` 12% |
| 4 | still | blur | 0.016 | 0.054 | 0.14 | 0.5 | 1.4 | 1.7 | 0.61 | 0.58 | 0.56 | 0.013 | 2.2 | `engine.shutter.shutter.picture` 18%, `engine.shutter.shutter.motion1` 17% |
| 16 | still | blur | 0.016 | 0.055 | 0.13 | 0.14 | 0.35 | 1.2 | 0.59 | 0.62 | 0.5 | 0.015 | 2.2 | `engine.shutter.shutter.picture` 19%, `engine.shutter.shutter.motion1` 17% |
| 32 | still | blur | 0.015 | 0.054 | 0.14 | 0.62 | 1.5 | 2.1 | 0.59 | 1.2 | 0.5 | 0.014 | 2.2 | `engine.shutter.shutter.picture` 19%, `engine.shutter.shutter.motion1` 17% |
| 64 | still | blur | 0.015 | 0.054 | 0.15 | 0.13 | 0.49 | 1.4 | 0.6 | 0.57 | 0.61 | 0.013 | 2.2 | `engine.shutter.shutter.picture` 17%, `engine.shutter.shutter.motion1` 16% |
| 256 | still | blur | 0.016 | 0.055 | 0.14 | 0.22 | 0.43 | 1.7 | 0.6 | 0.62 | 0.63 | 0.015 | 2.2 | `engine.shutter.shutter.picture` 17%, `engine.shutter.shutter.motion1` 15% |

### objects

Rocks of one mesh each (perf/workloads/debris): 1.28 million triangles in all, whatever their count.

| count |  | script, s | build, s | package, MB | open, ms | picture covered |
|---|---|---|---|---|---|---|
| 1,000 | moving | 0.64 | 0.047 | 1.3 | 22 | 77% |
| 4,000 | moving | 0.62 | 0.17 | 5.3 | 78 | 78% |
| 16,000 | moving | 1.9 | 0.84 | 21 | 345 | 80% |
| 1,000 | still | 0.67 | 0.017 | 0.51 | 12 | 78% |
| 4,000 | still | 0.4 | 0.063 | 1.9 | 33 | 79% |
| 16,000 | still | 0.83 | 0.3 | 7.7 | 132 | 82% |

| count |  |  | describe | make | both, in the loop | write | record | threads in all | GPU | a frame | described before | the plan | the video | the largest passes |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 1,000 | moving | sharp | 0.9 | 0.28 | 1.5 | 0.11 | 1.2 | 2.6 | 1.1 | 1.2 | 1.2 | 0.28 | 3.7 | `engine.out.surface.view3d.raster.linear` 54%, `engine.out.surface.opaque` 46% |
| 4,000 | moving | sharp | 3.9 | 1 | 8.8 | 0.21 | 1.1 | 11 | 1.1 | 1.2 | 1.2 | 1.1 | 6.1 | `engine.out.surface.view3d.raster.linear` 55%, `engine.out.surface.opaque` 45% |
| 16,000 | moving | sharp | 28 | 4.2 | 41 | 0.8 | 3.8 | 47 | 1 | 3.3 | 1.2 | 4.9 | 12 | `engine.out.surface.view3d.raster.linear` 56%, `engine.out.surface.opaque` 44% |
| 1,000 | moving | blur | 4.2 | 12 | 21 | 0.2 | 1.2 | 23 | 3.9 | 4 | 4 | 0.56 | 6.9 | `engine.shutter.shutter.picture` 23%, `engine.shutter.shutter.view1` 19% |
| 4,000 | moving | blur | 22 | 42 | 108 | 0.67 | 3.5 | 113 | 3.7 | 8.1 | 4.3 | 2.8 | 14 | `engine.shutter.shutter.picture` 26%, `engine.shutter.shutter.view1` 18% |
| 16,000 | moving | blur | 115 | 171 | 452 | 3.1 | 12 | 468 | 4 | 34 | 4.7 | 12 | 55 | `engine.shutter.shutter.picture` 29%, `engine.shutter.shutter.view1` 17% |
| 1,000 | still | sharp | 0.022 | 0.25 | 0.4 | 0.087 | 0.35 | 1.3 | 1.1 | 1.2 | 1.2 | 0.068 | 3.6 | `engine.out.surface.view3d.raster.linear` 54%, `engine.out.surface.opaque` 46% |
| 4,000 | still | sharp | 0.024 | 0.89 | 1.3 | 0.21 | 0.97 | 3.1 | 1.2 | 1.2 | 1.2 | 0.17 | 3.6 | `engine.out.surface.view3d.raster.linear` 55%, `engine.out.surface.opaque` 45% |
| 16,000 | still | sharp | 0.035 | 3.4 | 5.8 | 1.1 | 4 | 12 | 1.3 | 1.3 | 1.3 | 0.71 | 4.5 | `engine.out.surface.view3d.raster.linear` 55%, `engine.out.surface.opaque` 45% |
| 1,000 | still | blur | 0.042 | 1.7 | 2.2 | 0.29 | 0.99 | 4.1 | 3.2 | 3.3 | 3.3 | 0.02 | 4.9 | `engine.shutter.shutter.view1` 23%, `engine.shutter.shutter.view0` 23% |
| 4,000 | still | blur | 0.062 | 6.4 | 9 | 0.75 | 2.8 | 13 | 3.4 | 3.5 | 3.4 | 0.016 | 5.2 | `engine.shutter.shutter.view1` 23%, `engine.shutter.shutter.view0` 23% |
| 16,000 | still | blur | 0.091 | 28 | 42 | 4.9 | 13 | 61 | 3.4 | 4.4 | 3.8 | 0.029 | 7.3 | `engine.shutter.shutter.view1` 23%, `engine.shutter.shutter.view0` 22% |
