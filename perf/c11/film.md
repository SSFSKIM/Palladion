# One long video of real shots

**An eleven-minute video takes 16 to 18 s from its scripts to a finished 1080p
file, and 4.7 s after an edit to one of its eleven shots. Before the
[forty-sixth landing](#on-the-new-renderer) it took 229 s and 49 s.** So it is
when the film is written as a list of shots, each a scene of its own. As one
long scene it takes 20 to 21 s, and 10 after an edit.

[`film.py`](film.py) puts eleven of the library's 2D shots into one
narrated scene, one after another: 20,271 frames at 30 fps, 11.3
minutes, eleven source projects. The records name six of them, the
library's [native cuts](library/native-cuts.md), with `_native` appended.
Each shot is built by its own script, unchanged. The film counts its clock
and anchors from its start and takes everything off screen at its end. The repository's two locked
takes are spoken over and over, inside the shots. Nothing is synthesized.

**Ten of the shots show the same in the film as alone, at every frame**
(by frame key, which covers all a frame shows). `physics` differs at 65
of its 1,110: it puts up a tally mark when the clock reaches a frame's
time exactly, and counted from the shot's start that time rounds to
either side. In 64 of them a mark is a frame early or late.

## To a finished file, and again after an edit

The whole command, `scene.py --encode`, as an author runs it: from the start
of Python to its exit, with the video, its sound and its captions in place.

| Seconds, 1080p | old renderer, one scene | 46th landing | 47th | 47th, a list of shots |
|---|---:|---:|---:|---:|
| from nothing | 229.1 | 29.9 | 21.0 | 16.1 |
| again from nothing, one shot edited (`--no-cache`) | 231.9 | 28.7 | 20.1 | 17.9 |
| one shot's picture edited, median of the eleven | 48.9 | 13.3 | 9.8 | 4.7 |
| the quickest of them | 43.6 | 12.8 | 9.3 | 4.2 |
| the slowest | 68.2 | 14.9 | 11.2 | 6.4 |
| one shot a second longer | – | – | 12.2 | 7.7 |
| one line spoken in other words | – | – | 11.9 | 7.6 |
| nothing changed | 39.4 | 10.3 | 8.5 | 3.9 |

| Seconds, 4K | old renderer, one scene | 46th landing | 47th | 47th, a list of shots |
|---|---:|---:|---:|---:|
| from nothing | 266.4 | 42.8 | 29.8 | 24.4 |
| again from nothing, one shot edited (`--no-cache`) | 260.9 | 42.3 | 28.4 | 25.0 |
| one shot's picture edited, median of the eleven | 50.0 | 14.2 | 10.6 | 6.0 |
| the quickest of them | 43.7 | 13.3 | 10.1 | 5.1 |
| the slowest | 71.6 | 17.5 | 13.1 | 9.3 |
| one shot a second longer | – | – | 13.0 | 8.7 |
| one line spoken in other words | – | – | 12.5 | 8.4 |
| nothing changed | 40.1 | 10.7 | 9.2 | 4.7 |

[Record](film-files.json), and the commit of each sitting in it: an NVIDIA L4
host with 16 CPUs, hardware HEVC, a warm daemon, 2026-12-22 and 23. One take of
each row. The list's at 4K, taken while others built programs on the host, are the
quickest of three (all in the record: 24.4 to 27.9 s from nothing, 6.0 to 7.0 for the
median edit). The old renderer's are from before the forty-sixth landing. The
47th's are from its branch, not from the landing itself.

- **The list saves 5 s at every edit** and 2 to 5 s from nothing: it runs the shots'
  scripts side by side, and the one scene runs them one after another.
- **An edit that touches the sound costs 3 s more:** the film's loudness is measured
  over the whole of it, so all of its sound is mixed and encoded again.
- **4K adds 1.3 s to the list's median edit,** 3 to the slowest, and half as much
  again from nothing.
- **After most edits the renderer isn't what an author waits for.** At the median it
  draws and encodes for 0.3 s of 4.7. For the four shots whose edit changes a
  thousand pictures or more it is about a quarter of the wait, and at 4K up to two fifths:

| Seconds of an edit, 1080p | old renderer, one scene | 46th landing | 47th | 47th, a list of shots |
|---|---:|---:|---:|---:|
| the scripts: Python, the shots, their packages | 16.9 | 8.6 | 7.4 | 2.8 |
| chunk plan | 21.5 | 1.7 | 0.8 | 0.2 |
| draw and encode | 9.4 | 1.8 | 0.4 | 0.3 |
| join | 1.2 | 1.1 | 1.1 | 1.2 |

A row is a median of its own over the eleven edits, so they don't add up
exactly.

**The rest is Python.** A profile of the unchanged film (`py-spy`, the same host
and build): the one scene spends 3.9 s running the shots' scripts, 2.0 compiling what
they made, 0.7 in the build job, 0.3 importing the SDK. The list imports it in 0.6 s
and then waits 2.1 for its shots, of which the longest decides: `squeeze`, whatever
was edited, whose script alone runs for 1.3 s.

**One by one, the shots took 82 s from nothing and 4.5 s after an edit on the
old renderer, and 30 s and 1.8 s at the forty-sixth landing** (medians, 1080p,
silent, their files not joined).

## On the new renderer

Until the forty-sixth landing a finished video was drawn by the old renderer, which
described every frame from the whole film. Nearly the same 12,946 frames took it 187
s in the film and 60 s in the shots alone. The new one pays for what is on screen:
at the landing, `palladion master` made the video from its built package in 19.6 s
where the old one took 182, and in 1.1 times what its shots took one by one
([record](film-master.json), `c135a5271`).

The pictures were compared at `ee693b418`, with the old 2D pass in the new
frame loop: every one of the 20,271 decoded pictures against the old file. The
lowest is at 50.3 dB, the median at 66. The new file is 4% smaller at the
same settings. The new 2D pass was compared [shot by
shot](renderer-quality.md), and every shot of the list draws the frames it draws
alone.

## What a frame takes to describe

**Why one long scene was slow: the old renderer needs 14 times as long for a frame
in the film as in its shot. The new one needed 10 times as long, and 1.8 times
since N1 leaves out what isn't on screen.**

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
  (`tangent`: 0.007 → 0.101 ms).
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
  description of a frame, and the SDK its compile. So by [Phase 1's
  rule](unseen.md) it shows what changed and closes nothing.
- One shared-use host, with the GPU booked for the run and not the processors.

## Replay

```sh
tools/env cmake --build --preset release --target palladion palladiond pld-ir pld-scene pld-overlay-pdl pld-tier0 pld-chunk-ranges
tools/env python3 -B -m perf.c11.film check            # each also with --clock own
tools/env python3 -B -m perf.c11.film cost "$NEW.json"
tools/env python3 -B -m perf.c11.film hold
# On a booked device, with the SDK's compiled parts, which a sitting requires (its own commit had none):
tools/env cmake --build --preset release --target palladion_expr palladion_wire
tools/env tools/measure --quiet-gpu python3 -u -B -m perf.c11.film sitting "$NEW_DIRECTORY" --size 1920x1080  # and 3840x2160; --form list
tools/env python3 -B -m perf.c11.film files  # the tables, from the record
tools/env tools/measure --quiet-gpu python3 -u -B -m perf.c11.film alone "$NEW_DIRECTORY" --size 1920x1080
```
