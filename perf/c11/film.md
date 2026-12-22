# One long video of real shots

**Describing an eleven-minute video takes 10 to 15 times as long as
describing its shots one by one.** The cost of a frame follows
everything the scene holds, not what is on screen. No single shot
shows it: they last 6 to 100 seconds, and C7's nine-minute test video
repeats a few simple squares.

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
- **The rest grows with the number of objects:** in the film of eight a
  frame still takes 3.6 times its shot's.
- **The new renderer joins none of the film's repeats:** it draws 20,271
  frames where 12,861 would do. A clock reader anywhere counts the whole
  film as changing. (`pld-source-runs` at `f4602ae1d`, software Vulkan,
  320×180: drawing joined runs and drawing every frame give the same
  bytes, and 7,410 frames equal the one before and are in no run.)

The film's build is linear: 12.4 s, as long as its shots built one by
one. But an edit anywhere repeats all of it.

## A longer hold near the start

Ten more frames at the end of the first shot move the other ten shots.
C7's chunk cuts then encode **1,186 of 20,281 frames** again, 10 of 139
chunks. Cuts every eight seconds would encode 19,081.

1,110 of the 1,186 are `physics`: after the move its clock rounds
differently, 67 of its frames are new, and they lie in all its chunks.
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

With such a clock in every shot (`--clock own`) the new renderer's
description takes half as long (table above), the longer hold encodes
152 frames in place of 1,186, and none are new. Comparing it with a
frame's exact time still rounds: `physics` differs at 16 frames. Compare
half a frame earlier.

## To a finished file, and again after an edit

`sitting` runs `scene.py --encode`, as an author does: from nothing, again
unchanged, after each shot's registered edit, and an edited film from
nothing. The clock is the whole command's. Not measured yet.

`encoded` runs C12's `encoded.py` on the film: today's renderer and the
new one, first frame to closed file. It needs a checkout that holds
#711. Not measured yet.

## Limits

- An author would write one scene's shots with shared parts and fades
  between them. These share nothing and are cut hard.
- The library's other ten 2D development shots are left out: six use forms
  the hard cut can't name yet (`gears`, `thin_film`, `linearity`,
  `row_swap`, `tetrahedron`, `camera_pixels`), two run at 60 fps, `flask`
  bakes its motion outside its scene, and `circle_area` makes its scene
  on import. Nothing in the film is 3D.
- The speech is two takes repeated, unrelated to the pictures.
- C7 tunes its chunk plan on this film (from 2026-12-22), and C12 its
  description of a frame. It isn't a held-out workload.

## Replay

```sh
tools/env cmake --build --preset release --target palladion palladiond pld-ir pld-scene pld-overlay-pdl pld-tier0 pld-chunk-ranges
tools/env python3 -B -m perf.c11.film check            # each also with --clock own
tools/env python3 -B -m perf.c11.film cost "$NEW.json"
tools/env python3 -B -m perf.c11.film hold
# On a booked device:
tools/env tools/measure --quiet-gpu python3 -u -B -m perf.c11.film sitting "$NEW_DIRECTORY" --size 1920x1080
```
