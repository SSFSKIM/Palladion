# A five-minute film, finished again after an edit

**Under a second after an edit to one shot's picture the whole film is
finished again: 0.92 s at 1080p, 1.27 at 4K. An edit that moves or changes
the sound takes 1.7 to 1.9 s.** That is the forty-eighth landing's film
(#834), through `palladion preview film.py --no-sheet --encode`. The
forty-seventh takes 1.7 and 2.5 to 2.7 s at 1080p.

[`film_edit.py`](film_edit.py) keeps a film as an author does: a list of
shots, each in a file of its own. It has the first six shots of [the long
video](film.md) with their narration, 9,280 frames at 30 fps, 5 minutes 9
seconds. One project is edited in place, shot after shot, each edit on top
of the last and always into the same output. The clock starts before the edit
is saved and stops when the command is over.

| Seconds, 1080p, median (slowest) | 47th, `python3` | 47th, `palladion preview` | 48th, `python3` | 48th, `palladion preview` |
|---|---:|---:|---:|---:|
| one shot's picture | 1.80 (2.33) | 1.73 (2.18) | 1.48 (2.18) | 0.92 (1.64) |
| one shot a second longer | 2.60 (2.66) | 2.66 (2.97) | 2.30 (2.53) | 1.83 (2.06) |
| one line in other words | 2.39 (2.46) | 2.48 (2.67) | 2.12 (2.18) | 1.69 (1.73) |
| nothing | 1.43 (1.46) | 1.40 (1.52) | 1.27 (1.32) | 0.78 (0.80) |

| Seconds, 4K, median (slowest) | 47th, `python3` | 47th, `palladion preview` | 48th, `python3` | 48th, `palladion preview` |
|---|---:|---:|---:|---:|
| one shot's picture | 2.12 (4.61) | 2.01 (4.64) | 1.80 (4.53) | 1.27 (4.00) |
| one shot a second longer | 2.68 (2.77) | 2.59 (2.62) | 2.37 (2.67) | 1.87 (2.18) |
| one line in other words | 2.48 (2.55) | 2.33 (2.35) | 2.18 (2.22) | 1.73 (1.75) |
| nothing | 1.48 (1.49) | 1.35 (1.35) | 1.27 (1.30) | 0.80 (0.81) |

*Picture*: each of the six shots gets the library's registered edit, which
changes 218 to 1,029 pictures. *A second longer*: each shot's last picture
is held for a second, so all after it moves, its lines too. *Other words*:
a line is another take, already spoken, three times in two shots. *Nothing*:
the command again.

## Where the seconds go

| Seconds after the edit, 48th, 1080p, `palladion preview` | one shot's picture | one shot a second longer | one line in other words | nothing |
|---|---:|---:|---:|---:|
| the edited shot is built | 0.43 | 0.43 | 0.47 | – |
| every shot is built | 0.70 | 0.70 | 0.70 | 0.69 |
| the new video is written | 0.88 | 1.77 | 1.63 | 0.17 |
| and has its name | 0.89 | 1.78 | 1.65 | 0.75 |
| the command is over | 0.92 | 1.83 | 1.69 | 0.78 |

- **Two things happen at once.** The video of the edited shot and of the
  others' last packages is made while those are built again, which only
  confirms them. It gets its name once they have. The guess of what an edit
  touched was right in all of the forty-eighth's rows.
- **Building every shot takes 0.7 s, and nothing is finished before that.**
  `physics` is the last each time; the other five are built by 0.5 s.
  Through `python3` it takes 1.2 s, for Python and the SDK load first.
- **The sound is what an edit that moves it waits for:** the mix takes 1.0 to
  1.2 s of the 1.7 to 1.8 in which the video is written, since loudness is
  measured over the whole film. Hardly a picture is drawn for these edits.
- **The slowest edit** is `physics`, 1,029 new pictures: 1.6 s, and 4.0 at
  4K, where drawing and coding them takes 3.1.
- From nothing the film takes 5.3 s at 1080p and 9.7 at 4K.

## How it was measured

[Record](film-edit.json): an NVIDIA L4 host with 16 CPUs, 2026-12-23, a warm
daemon, under the lock for timed runs. The forty-seventh is the closed head
`c904f6461`; the forty-eighth `db2167746`, which adds #832 and #834. Two sittings of each at 1080p, in the order 47, 48, 48, 47, and one at
4K; two seconds pass between an edit and the one before.

This isn't [`film.md`](film.md)'s measure. Its film has eleven shots, and
each edit there had a project and an output of its own, so nothing of the
last run could be used. A longer film, or a shot whose script computes for
seconds, gives other figures: nothing is finished before the slowest shot is
built.
