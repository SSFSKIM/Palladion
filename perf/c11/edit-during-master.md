# Editing while a video is made

**While an eleven-minute film is made, an edit's picture now takes 0.4 to
0.7 s. It took 2.2 to 15 s.** Beside the heaviest shot of the library, whose
pieces take five seconds each, it takes 3 to 4 s in place of 9 to 34.

An author or an agent rarely waits for a finished video before going on. The
daemon runs one job at a time, so an edit's picture had to wait for the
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

| Master of | Edited scene | Picture, no master | Beside it, before | **Beside it, now** | Master alone | Beside edits, before | Beside edits, now | Lost an edit |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| projectile | `vertex_form` | 0.31 | 2.2 (2.3) | 0.45 (0.62) | 2.5 | – | 3.8 | 1.32 |
| projectile | `illustration` | 0.53 | 2.3 (2.3) | 0.84 (0.95) | 2.5 | – | 3.9 | 1.41 |
| projectile | `classroom` | 0.38 | 2.3 (2.3) | 0.52 (0.60) | 2.5 | 2.7 | 2.9 | 0.38 |
| projectile | `vertex_form` and `classroom` | 0.30 | 2.6 (3.5) | 0.48 (0.90) | 2.5 | 2.7 | 3.5 | 0.53 |
| raindrop | `vertex_form` | 0.18 | 34 (35) | 3.3 (6.0) | 16.3 | 37 | 39 | 3.8 |
| raindrop | `illustration` | 0.30 | 9.2 (11.5) | 3.3 (5.7) | 16.3 | 38 | 39 | 3.8 |
| raindrop | `classroom` | 0.30 | 9.0 (12.3) | 4.3 (7.3) | 16.3 | 40 | 45 | 4.8 |
| raindrop | `vertex_form` and `classroom` | 0.24 | 9.8 (38) | 3.6 (5.6) | 16.3 | 38 | 42 | 2.1 |
| film | `vertex_form` | 0.19 | 15.1 (16.5) | 0.42 (1.02) | 19.8 | 79 | 39 | 1.85 |
| film | `illustration` | 0.31 | 2.2 (3.9) | 0.61 (1.64) | 19.8 | 45 | 37 | 1.82 |
| film | `classroom` | 0.30 | 2.4 (4.3) | 0.57 (1.86) | 19.8 | 37 | 32 | 1.42 |
| film | `vertex_form` and `classroom` | 0.24 | 6.7 (27) | 0.66 (2.4) | 19.8 | >124 | >99 | – |

Seconds, medians, the slowest edit in brackets. The master's columns count
only masters edited beside from start to end; where none ended, `>` marks
how long it had been at work, and a dash means that no edit fell inside one.
*Lost an edit* is what such a master took over its time alone, divided by
the edits made in it.

## What was wrong, and what changed

- **An edit is several requests**: the text it measures, the build, the
  picture. Jobs ran in the order they came, so the master took a turn between
  any two of them, and a turn is a chunk of up to six seconds.
- **A master's jobs now give way.** They start when no other job waits and
  no author is between two requests of an edit, or once they have waited ten
  seconds, so that a master always goes on
  ([`job_queue.h`](../../cpp/daemon/core/src/job_queue.h), `Turns`).
- **What is left is the chunk the master is on.** An edit still waits for
  its end: a tenth of a second in the long film, up to five in `raindrop`,
  whose frames are the dearest.

## What it costs the master

**Each edit takes the film's master about a second and a half,** and a
`raindrop` master four. That is several times what the edit itself takes. The
master stops, its encoder and the memory of the frame loop are given back to
draw one picture with the old renderer, and it sets out again. An edit's
picture drawn by the frame loop beside the master, as C12 is building, needs
none of that. Before, a master beside an editor took about as long
(`raindrop`) or longer (the film) and let fewer edits through: one to four
in a `raindrop` master, where there are now six.

**Two authors at once nearly stop the long film.** Its master had worked 99 s
on 20 s of film when the editors stopped. Let in after ten seconds of waiting,
it gave way again after one chunk. A master will get a turn as long as it was
held up; these rows are from before that.

## Limits

- An edit every three seconds is quicker than an agent works, so a real
  master loses less.
- One host (NVIDIA L4, 16 CPUs), 2026-12-22, one sitting for each daemon. *Before* is
  `d320ac95e`, the forty-sixth landing's tree; *now* is the same with this
  branch.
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
