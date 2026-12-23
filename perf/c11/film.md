# One long video of real shots

**As one scene, an eleven-minute video takes 229 s to a finished 1080p
file. Its eleven shots made one by one take 82 s. After an edit to one
shot the video takes 49 s, and that shot alone 4.5 s.** Today's renderer
plans, compiles and describes the whole scene for whatever it draws. No
single shot shows it: they last 6 to 100 seconds, and C7's nine-minute
test video repeats a few simple squares.

**[The new renderer](#on-the-new-renderer) makes the same video from its
built package in 19.6 s where today's takes 182, and about as fast as its
shots one by one.** An edit hasn't been timed on it yet.

[`film.py`](film.py) puts eleven of the library's 2D shots into one
narrated scene, one after another: 20,271 frames at 30 fps, 11.3
minutes, eleven source projects. Each shot is built by its own script,
unchanged. The film counts its clock and anchors from its start and
takes everything off screen at its end. The repository's two locked
takes are spoken over and over, inside the shots. Nothing is synthesized.

**Ten of the shots show the same in the film as alone, at every frame**
(by frame key, which covers all a frame shows). `physics` differs at 65
of its 1,110: it puts up a tally mark when the clock reaches a frame's
time exactly, and counted from the shot's start that time rounds to
either side. In 64 of them a mark is a frame early or late.

## What a frame takes to describe

**Today's renderer needs 14 times as long for a frame in the film as in
its shot. The new one needed 10 times as long, and 1.8 times since N1
leaves out what isn't on screen.**

Elapsed time on one thread of an x86-64 build host, one process at a
time, the middle 200 frames of each shot scaled to the shot's length.
*Today* is the evaluator with its frame key. *New* is the description of
C12's renderer. [Record](film-cost.json): 2026-12-22, `0d689b82f`, on
C7's branch before it landed. The host is shared, so read ratios, not
rates.
*Presence* is the same tool at `fd64e8156`, where N1 takes the steps of
objects that aren't on screen out of a frame.

| Film | Frames | Today: shots alone → film | New: shots alone → film |
|---|---:|---:|---:|
| two shots | 3,239 | 0.74 → 1.27 s (1.7×) | 0.22 → 0.45 s (2.0×) |
| four | 5,933 | 1.26 → 5.39 s (4.3×) | 0.57 → 3.11 s (5.5×) |
| the eight that never read the clock | 14,506 | 4.70 → 28.6 s (6.1×) | 1.80 → 6.55 s (3.6×) |
| all eleven | 20,271 | 7.68 → 113.7 s (14.8×) | 3.45 → 35.3 s (10.2×) |
| all eleven, a clock of its own in each | 20,271 | 7.67 → 101.5 s (13.2×) | 3.42 → 18.5 s (5.4×) |
| the eight, with *presence* | 14,506 | 4.84 → 38.0 s (7.9×) | 1.60 → 2.32 s (1.5×) |
| all eleven, with *presence* | 20,271 | 7.64 → 106.1 s (13.9×) | 2.82 → 4.94 s (1.8×) |

- **A step that reads the scene's clock ran at every frame of the film,**
  though its object is off screen. The new renderer ran about 2,500
  steps a frame everywhere in the film, against 1 to 110 in eight of the
  shots alone. Three shots read the clock (`physics`, `impulse`,
  `squeeze`) and the other eight pay for them.
- **The rest grew with the number of objects:** in the film of eight a
  frame still took 3.6 times its shot's.
- **With *presence* about 0.10 ms a frame is left** (0.07 to 0.18 by
  shot), and it still grows with the film: 0.01 ms with two shots, 0.05
  with four or eight, 0.10 with eleven. The cheapest shots show it most
  (`tangent_native`: 0.007 → 0.101 ms).
- **Before *presence* the new renderer joined none of the film's
  repeats,** since a clock reader anywhere counted the whole film as
  changing. With it, the renderer draws 14,827 of the 20,271 frames,
  where equal keys would allow 12,925. (`pld-source-2d` at `e6b14b09f`,
  validated software Vulkan, 320×180: the same pictures as with every
  frame drawn.) #725 lets the daemon join the rest by their keys.

The film's build is linear: 12.4 s, as long as its shots built one by
one. But an edit anywhere repeats all of it.

## A longer hold near the start

Ten more frames at the end of the first shot move the other ten shots.
C7's chunk cuts then encode **1,370 of 20,281 frames** again, 10 of 137
chunks. Cuts every eight seconds would encode 19,081. (`hold` at
`ee693b418`, by the keys #735 gives frames. By the keys before it, 1,186
frames.)

1,034 of the 1,370 are `physics`: after the move its clock rounds
differently, 67 of its frames are new, and most of its chunks hold one.
The other nine keep every frame, `impulse` and `squeeze` too, which
round the clock to a frame number first.

## What a script can do about it today

Read a value that an animation drives from 0 to the shot's length, not
the scene's clock less the shot's start:

```python
clock = P.ValueTracker(0)
# beside the shot's other actions
clock.animate(run_time=seconds, rate_func=P.linear).set_value(seconds)
```

With such a clock in every shot (`--clock own`) the longer hold encodes
288 frames in place of 1,370, and none are new. Before *presence* it
also halved the new renderer's description (table above). Comparing it with a
frame's exact time still rounds: `physics` differs at 16 frames. Compare
half a frame earlier.

## To a finished file, and again after an edit

`sitting` runs `scene.py --encode`, as an author does, on today's
renderer. `alone` does the same for each shot as a silent scene of its
own. The clock is the whole command's, from start to exit.

| | Film, 1080p | Shots alone, 1080p | Film, 4K | Shots alone, 4K |
|---|---:|---:|---:|---:|
| from nothing | 229 s | 82 s | 266 s | 111 s |
| after one shot's edit, median | 48.9 s | 4.5 s | 50.0 s | 5.3 s |
| the quickest edit | 43.6 s | 1.8 s | 43.7 s | 2.2 s |
| the slowest edit | 68.3 s | 12.1 s | 71.6 s | 16.7 s |
| nothing changed | 39.4 s | – | 40.1 s | – |

*From nothing* adds up eleven commands on the shots' side, and doesn't
join their files. [Record](film-files.json): one NVIDIA L4 host with 16
CPUs, 2026-12-22, hardware HEVC, a warm daemon, one take of each. The
film is timed at `28cb0639a`, the shots at `fd1774b39`, which differs
only in Python under `perf/` and in documents. C7's branch, before #735
(plan) and #693, #727 and #737 (compile).

**At 1080p an edit costs the film about 10 times what it costs its shot**
(median of the eleven, 5 to 24 times), though nearly the same frames are
encoded again. The film adds 42 to 58 s to each, so the cheapest edits
suffer most. Medians of the eleven edits:

| Seconds | Film | Shot alone |
|---|---:|---:|
| chunk plan | 21.5 | 0.2 |
| draw and encode | 9.4 | 2.4 |
| the SDK's compile | 8.5 | 0.6 |
| the scripts, Python's start and exit | 6.5 | 0.7 |
| build job | 1.9 | 0.1 |
| join | 1.2 | 0.1 |

Each row is a median of its own, so they don't add up exactly. The
sound is kept after an edit; the first time it takes 8.6 s, beside the
pictures.

**Nearly the same 12,946 frames take 187 s to draw in the film and
60 s alone.** Today's renderer describes each frame from the whole film, and
that sets the pace: 4K costs the film only 1.2 times 1080p.

## On the new renderer

`palladion master` on the film's built package, 1080p, the same host, two
takes of each at `c135a5271` ([record](film-master.json)). Neither
Python nor the build job is in this clock.

| Whole command | Today's renderer | The frame loop | The loop with N5's 2D |
|---|---:|---:|---:|
| in a daemon that has just made it | 182 s | 26.1 s | **19.6 s** |
| a daemon's first video | 183 s | 27.9 s | 21.6 s |
| its eleven shots, each a video of its own | 61 s | 24.0 s | 17.6 s |

**9 times today's speed, and a film no longer costs much more than its
shots.** As one scene they take today's renderer three times as long as
one by one, and the new one 1.1 times: a frame costs it what is on
screen, not the whole film. The last row adds up eleven commands from
[another page's record](renderer-transfer.md), native cuts replaced by
their originals of the same length.

The pictures were compared at `ee693b418`, with today's 2D pass in the
loop: every one of the 20,271 decoded pictures against today's file. The
lowest is at 50.3 dB, the median at 66. The new file is 4% smaller at the
same settings. N5's pictures were compared [shot by
shot](renderer-quality.md), not in the film, and an edit through the loop
hasn't been timed.

## Limits

- An author would write one scene's shots with shared parts and fades
  between them. These share nothing and are cut hard.
- The library's other ten 2D development shots are left out: six use forms
  the hard cut can't name yet (`gears`, `thin_film`, `linearity`,
  `row_swap`, `tetrahedron`, `camera_pixels`), two run at 60 fps, `flask`
  bakes its motion outside its scene, and `circle_area` makes its scene
  on import. Nothing in the film is 3D.
- The speech is two takes repeated, unrelated to the pictures.
- C7 tunes its chunk plan on this film (from 2026-12-22), C12 its
  description of a frame, and the SDK its compile. It isn't a held-out
  workload.
- One take of each file on one shared-use host, booked for the run.

## Replay

```sh
tools/env cmake --build --preset release --target palladion palladiond pld-ir pld-scene pld-overlay-pdl pld-tier0 pld-chunk-ranges
tools/env python3 -B -m perf.c11.film check            # each also with --clock own
tools/env python3 -B -m perf.c11.film cost "$NEW.json"
tools/env python3 -B -m perf.c11.film hold
# On a booked device, with the SDK's compiled parts, which a sitting requires (its own commit had none):
tools/env cmake --build --preset release --target palladion_expr palladion_wire
tools/env tools/measure --quiet-gpu python3 -u -B -m perf.c11.film sitting "$NEW_DIRECTORY" --size 1920x1080  # and 3840x2160
tools/env tools/measure --quiet-gpu python3 -u -B -m perf.c11.film alone "$NEW_DIRECTORY" --size 1920x1080
```
