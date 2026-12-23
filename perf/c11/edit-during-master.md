# Editing while a video is made

**While an eleven-minute film is made, an edit's picture now takes 0.5 to 0.8 s. It
took 2.2 to 15.** Beside the heaviest shot of the library it takes 0.5 to 0.8 s in
place of 9.0 to 34. The slowest of 124 edits took 1.5 s, and each costs the video at
most 0.6 s.

An author or an agent rarely waits for a finished video before going on. The
daemon ran one job at a time, so an edit's picture had to wait for the
master, and none of C11's other pages could show it: each times one thing
on an otherwise idle machine.

[`edit_during_master.py`](edit_during_master.py) makes masters of one film
one after another at 1080p. Beside them, one or two authors save a fresh edit,
run `palladion preview scene.py --at T`, look at the picture for three
seconds and save the next. All go through one daemon. The clock of an edit
runs from before the file is written until the command says that its
picture is there.

The three films are a short shot (`projectile`), the library's heaviest
flat one (`raindrop`) and [eleven minutes of eleven shots](film.md).

| Master of | Edited scene | Picture, no master | Beside it, before | **Beside it, now** | Master alone → beside edits, before | **Now** | Lost an edit |
|---|---|---:|---:|---:|---:|---:|---:|
| projectile | `vertex_form` | 0.15 | 2.2 (2.3) | 0.42 (0.46) | 2.5 → – | 1.68 → 2.2 | 0.47 |
| projectile | `illustration` | 0.33 | 2.3 (2.3) | 0.48 (0.53) | 2.5 → – | 1.72 → 2.2 | 0.49 |
| projectile | `classroom` | 0.29 | 2.3 (2.3) | 0.64 (0.70) | 2.5 → 2.7 | 1.66 → 2.1 | 0.47 |
| projectile | `vertex_form` and `classroom` | 0.29 | 2.6 (3.5) | 0.54 (1.21) | 2.5 → 2.7 | 1.69 → 2.3 | 0.41 |
| raindrop | `vertex_form` | 0.14 | 34 (35) | 0.49 (1.06) | 16.3 → 37 | 4.0 → 3.6 | 0.04 |
| raindrop | `illustration` | 0.23 | 9.2 (11.5) | 0.53 (1.22) | 16.3 → 38 | 4.0 → 4.7 | 0.50 |
| raindrop | `classroom` | 0.29 | 9.0 (12.3) | 0.85 (1.28) | 16.3 → 40 | 3.8 → 4.6 | 0.63 |
| raindrop | `vertex_form` and `classroom` | 0.21 | 9.8 (38) | 0.72 (1.32) | 16.3 → 38 | 4.1 → 4.7 | 0.37 |
| film | `vertex_form` | 0.13 | 15.1 (16.5) | 0.45 (0.88) | 21 → 79 | 14.2 → 15.1 | 0.25 |
| film | `illustration` | 0.23 | 2.2 (3.9) | 0.47 (1.11) | 21 → 45 | 13.6 → 15.2 | 0.42 |
| film | `classroom` | 0.29 | 2.4 (4.3) | 0.71 (1.50) | 21 → 37 | 14.3 → 15.9 | 0.40 |
| film | `vertex_form` and `classroom` | 0.22 | 6.7 (27) | 0.77 (1.43) | 21 → >124 | 14.2 → 16.3 | 0.29 |

Seconds, medians, the slowest edit in brackets. The master beside edits counts
only masters edited beside from start to end; where none ended, `>` marks
how long it had been at work, and a dash means that no edit fell inside one.
*Lost an edit* is what such a master took over its time alone, divided by
the edits made in it, now.

## What was wrong, and what changed

*Now* has several changes in it. What the first of them did alone was timed in
[an earlier sitting](https://github.com/SSFSKIM/Palladion/blob/8664a2708/perf/c11/edit-during-master.md);
the others weren't taken apart.

- **An edit is several requests**: the text it measures, the build, the
  picture. Jobs ran in the order they came, so the master took a turn between
  any two of them, and a turn is a chunk of up to six seconds. Now a master's
  jobs give way ([`job_queue.h`](../../cpp/daemon/core/src/job_queue.h)). Alone, that
  brought the film to 0.4 to 0.7 s and `raindrop` to 3.3 to 4.3.
- **What needs no GPU** (text, the build, the checks) now runs beside the master.
- **What is left is the chunk the master is on.** An edit's picture still waits
  for its end. `raindrop`'s chunks were five seconds long; the renderer now
  draws that shot four times as fast.
- **With the first change alone an edit cost the film's master a second and a half,**
  and `raindrop`'s four: the frame loop ended to let one picture be drawn, and was set
  up again. It now stays.

**Two authors no longer stop the long film.** Its master takes 16.3 s, 14.2 alone;
before, it had not ended after 124. With the first form of the new queue it hadn't
after 99: let in after ten seconds of waiting, it gave way again after one chunk. A
master now gets a turn as long as it was held up. While authors keep the GPU busy
without a gap, which three seconds of looking don't, it still gets only about a chunk
every ten seconds.

## Limits

- An edit every three seconds is quicker than an agent works, so a real
  master loses less.
- One host (NVIDIA L4, 16 CPUs), 2026-12-22 and 23, one sitting for each daemon.
  *Before* is `d320ac95e`, the forty-sixth landing's tree; *now* is the
  forty-seventh's branch with the new queue (`c332496c7`). The processors were shared.
- The preview's frame is drawn by the renderer before, as an author's is
  today.
- Two authors at most, and no build of a second film.

## Replay

```sh
tools/env python3 -B -m perf.c11.edit_during_master                # the table, from the record
# Anew, on a booked device: about 12 minutes, then the same with another build's PALLADION_DAEMON, then --pack BEFORE NOW.
tools/env cmake --build --preset release --target palladion palladiond pld-ir pld-measure palladion_expr palladion_wire
tools/env tools/measure --quiet-gpu python3 -u -B -m perf.c11.edit_during_master "$NEW"
```
