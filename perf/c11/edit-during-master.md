# Editing while a video is made

**While an eleven-minute film is made, an edit's picture now takes 0.2 to 0.4 s. It
took 2.2 to 15.** Beside the heaviest shot of the library it takes 0.2 to 0.5 s in
place of 9.0 to 34. The slowest of 120 edits took 0.93 s. An edit costs the film
0.1 to 0.2 s, that shot 0.2 to 0.4 and a short shot nothing that shows.

An author or an agent rarely waits for a finished video before going on. The
daemon ran one job at a time, so an edit's picture had to wait for the
master, and none of C11's other pages could show it: each times one thing
on an otherwise idle machine.

[`edit_during_master.py`](edit_during_master.py) makes masters of one film
one after another at 1080p. Beside them, one or two authors save a fresh edit,
run `palladion preview scene.py --at T`, look at the picture for 1.5 to 4.5
seconds and save the next. All go through one daemon. The clock of an edit
runs from before the file is written until the command says that its
picture is there.

The three films are a short shot (`projectile`), the library's heaviest
flat one (`raindrop`) and [eleven minutes of eleven shots](film.md).

| Master of | Edited scene | Picture, no master | Beside it, before | **Beside it, now** | Master alone → beside edits, before | **Now** | Lost an edit |
|---|---|---:|---:|---:|---:|---:|---:|
| projectile | `vertex_form` | 0.13 | 2.2 (2.3) | 0.14 (0.15) | 2.7 → – | 1.59 → 1.61 | 0.01 (0.12) |
| projectile | `illustration` | 0.24 | 2.3 (2.3) | 0.27 (0.29) | 2.6 → – | 1.53 → 1.56 | 0.03 (0.11) |
| projectile | `classroom` | 0.29 | 2.3 (2.3) | 0.34 (0.37) | 2.6 → 2.7 | 1.53 → 1.48 | -0.04 (0.07) |
| projectile | `vertex_form` and `classroom` | 0.29 | 2.6 (3.5) | 0.34 (0.68) | 2.8 → 2.7 | 1.56 → 1.54 | -0.03 (0.05) |
| raindrop | `vertex_form` | 0.13 | 34 (35) | 0.20 (0.22) | 16.3 → 37 | 3.2 → 3.9 | 0.41 (0.84) |
| raindrop | `illustration` | 0.24 | 9.2 (11.5) | 0.34 (0.40) | 16.3 → 38 | 3.2 → 3.2 | 0.19 (0.75) |
| raindrop | `classroom` | 0.30 | 9.0 (12.3) | 0.50 (0.54) | 16.3 → 40 | 3.0 → 3.2 | 0.25 (0.87) |
| raindrop | `vertex_form` and `classroom` | 0.29 | 9.8 (38) | 0.50 (0.84) | 16.3 → 38 | 3.2 → 4.0 | 0.36 (0.48) |
| film | `vertex_form` | 0.12 | 15.1 (16.5) | 0.18 (0.41) | 21 → 79 | 10.0 → 10.4 | 0.13 (0.18) |
| film | `illustration` | 0.23 | 2.2 (3.9) | 0.27 (0.50) | 21 → 45 | 9.8 → 10.1 | 0.11 (0.14) |
| film | `classroom` | 0.29 | 2.4 (4.3) | 0.38 (0.93) | 21 → 37 | 9.8 → 10.2 | 0.16 (0.26) |
| film | `vertex_form` and `classroom` | 0.29 | 6.7 (27) | 0.43 (0.77) | 21 → >93 | 9.8 → 10.4 | 0.10 (0.13) |

Seconds, medians, the slowest edit in brackets. The master beside edits counts
only masters edited beside from start to end. Where none ended before the authors
stopped, `>` marks how long it had been at work by then; a dash means that no edit
fell inside one. *Lost an edit* is what such a master takes now over its time alone,
divided by the edits made in it: the average, and in brackets the master that lost
most.

## What was wrong, and what changed

*Now* is the closed forty-seventh landing. The steps between were timed as they
came: [the first form of the queue](https://github.com/SSFSKIM/Palladion/blob/8664a2708/perf/c11/edit-during-master.md),
[the last](https://github.com/SSFSKIM/Palladion/blob/c590f888a/perf/c11/edit-during-master.md) (0.5 to
0.8 s beside the film and beside `raindrop`), and [the picture beside the
video](https://github.com/SSFSKIM/Palladion/pull/826) against that queue alone.

- **An edit is several requests**: the text it measures, the build, the
  picture. Jobs ran in the order they came, so the master took a turn between
  any two of them, and a turn is a chunk of up to six seconds. First a master's
  jobs learned to give way ([`job_queue.h`](../../cpp/daemon/core/src/job_queue.h)), and what needs
  no GPU (text, the build, the checks) went beside it. An edit's picture still waited
  for the end of the chunk the master was on, and the master stopped for it.
- **Now the picture is drawn beside the video,** by the same renderer, ahead of the
  video's next frame. The master no longer stops, so one author or two make little
  difference to it: the film's takes 10.4 s beside two, 9.8 alone. Before, it was
  still at work when they stopped after 93 s, and took 124 in all.
- **Beside a master a picture takes 0.02 to 0.2 s longer than without one,** so little
  is left to gain here. The rest is the picture itself, 0.1 to 0.3 s.
- **What a master still loses** is partly known: two authors' scenes push the film's own out of the
  daemon's two opened ones, and the next master opens it again (#826).

## Limits

- An edit every three seconds is quicker than an agent works, so a real
  master loses less.
- One host (NVIDIA L4, 16 CPUs), 2026-12-22 and 23. *Before* is the daemon of
  `d320ac95e`, the forty-sixth landing's tree, driven by the commands of `2015d63ca`; *now* is
  the engine of `c904f6461`, daemon and commands, run from `53e7be9fa`, which adds only benchmarks.
  The processors were shared. `raindrop` was taken twice, since others filled all 16
  during the first: its pictures took 0.28 to 0.58 s there, without a master up to 0.54.
- The two sittings differ in method. *Before* timed a master alone three times for each
  film, stopped its authors after 90 s and had them look for three seconds each time.
  *Now* times one alone twice for each row, and stops them after 150. A steady look beside
  masters of about its own length meets each at the same point, so it now varies.
- With no master under way a preview is drawn by the renderer before, beside one by the
  new one. So the two columns of pictures don't differ in the waiting alone.
- Two authors at most, and no build of a second film.

## Replay

```sh
tools/env python3 -B -m perf.c11.edit_during_master                # the table, from the record
# Anew, on a booked device: about 12 minutes, then the same with another build's PALLADION_DAEMON, then --pack BEFORE NOW.
tools/env cmake --build --preset release --target palladion palladiond pld-ir pld-measure palladion_expr palladion_wire
tools/env tools/measure --quiet-gpu python3 -u -B -m perf.c11.edit_during_master "$NEW"
```
