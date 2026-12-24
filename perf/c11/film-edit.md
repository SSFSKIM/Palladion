# A five-minute film, finished again after an edit

**Under a second after an edit the whole film is finished again, at 1080p: 0.83 s after one
to a shot's picture, 0.84 to 0.91 after one that moves or changes the sound.** Those are medians; the
slowest of the thirty behind them took 1.2. That is the forty-ninth landing's line, through `palladion preview film.py --no-sheet --encode`. The forty-eighth
([#834](https://github.com/SSFSKIM/Palladion/pull/834)) takes 0.9 and 1.6 to 1.7 s, the forty-seventh 1.7 and 2.5 to 2.7.

[`film_edit.py`](film_edit.py) keeps a film as an author does: a list of
shots, each in a file of its own. It has the first six shots of [the long
video](film.md) with their narration, 9,280 frames at 30 fps, 5 minutes 9
seconds. One project is edited in place, shot after shot, each edit on top
of the last and always into the same output. The clock starts before the edit
is saved and stops when the command is over.

| Seconds, 1080p, median (slowest) | 47th, `python3` | 47th, `palladion preview` | 48th, `python3` | 48th, `palladion preview` | 49th so far, `python3` | 49th so far, `palladion preview` |
|---|---:|---:|---:|---:|---:|---:|
| one shot's picture | 1.80 (2.33) | 1.73 (2.18) | 1.42 (1.70) | 0.89 (1.18) | 1.36 (1.77) | 0.83 (1.21) |
| one shot a second longer | 2.60 (2.66) | 2.66 (2.97) | 2.23 (2.39) | 1.71 (1.89) | 1.35 (1.44) | 0.84 (0.92) |
| one line in other words | 2.39 (2.46) | 2.48 (2.67) | 2.13 (2.23) | 1.61 (1.66) | 1.42 (1.45) | 0.91 (0.92) |
| nothing | 1.43 (1.46) | 1.40 (1.52) | 1.10 (2.92) | 0.54 (0.55) | 1.05 (1.05) | 0.55 (0.57) |

| Seconds, 4K, median (slowest) | 47th, `python3` | 47th, `palladion preview` | 48th, `python3` | 48th, `palladion preview` |
|---|---:|---:|---:|---:|
| one shot's picture | 2.12 (4.61) | 2.01 (4.64) | 1.74 (3.50) | 1.18 (2.97) |
| one shot a second longer | 2.68 (2.77) | 2.59 (2.62) | 2.27 (2.42) | 1.77 (1.91) |
| one line in other words | 2.48 (2.55) | 2.33 (2.35) | 2.11 (2.17) | 1.69 (1.70) |
| nothing | 1.48 (1.49) | 1.35 (1.35) | 1.08 (1.09) | 0.56 (0.56) |

*Picture*: each of the six shots gets the library's registered edit, which
changes 218 to 1,029 pictures. *A second longer*: each shot's last picture
is held for a second, so all after it moves, its lines too. *Other words*:
a line is another take, already spoken, three times in two shots. *Nothing*:
the command again.

## Where the seconds go

| Seconds after the edit, 49th so far, 1080p, `palladion preview` | one shot's picture | one shot a second longer | one line in other words | nothing |
|---|---:|---:|---:|---:|
| the edited shot is built | 0.36 | 0.36 | 0.42 | – |
| every shot is built | 0.45 | 0.43 | 0.44 | 0.45 |
| the new video is written | 0.78 | 0.79 | 0.85 | 0.17 |
| and has its name | 0.79 | 0.80 | 0.86 | 0.51 |
| the command is over | 0.83 | 0.84 | 0.91 | 0.55 |

- **Two things happen at once.** The video of the edited shot and of the
  others' last packages is made while those are built again, which only
  confirms them. It gets its name once they have. The guess of what an edit
  touched was right in all rows of the forty-eighth and forty-ninth.
- **Building every shot takes 0.4 s,** each shot 0.3 to 0.4 beside the others, and nothing is
  finished before that. Through `python3` it takes 1.0 s, for Python and the SDK load
  first. After an edit to a picture the video of the edited shot is what the rest waits for.
- **The sound no longer holds an edit up.** Mixed and encoded in a quarter of the time
  ([#857](https://github.com/SSFSKIM/Palladion/pull/857)), it takes 0.3 s of the 0.8 in which the video is written; the forty-eighth
  took 1.0 to 1.2, since loudness is measured over the whole film. Hardly a picture is drawn for these edits.
- **The slowest edit** is `physics`, 1,029 new pictures: 1.2 s, and 3.0 at
  4K on the forty-eighth, where drawing and coding them takes 2.4.
- From nothing the film takes 3.9 s at 1080p; the forty-eighth took 4.8, and 8.2 at 4K.

## How it was measured

[Record](film-edit.json): an NVIDIA L4 host with 16 CPUs, 2026-12-23, a warm
daemon, under the lock for timed runs. The forty-seventh is the closed head
`c904f6461`; the forty-eighth its branch at `679d649b6` with the compile's last round
(`154f93ee9`). Two sittings of each at 1080p and one at 4K, the forty-seventh's some hours
earlier; two seconds pass between an edit and the one before. The forty-ninth's two are of its line at `cd23cdf8c`
with changes under `perf/c11/` (`a6d1b188c`), on another machine of the same kind, and at 1080p only.

This isn't [`film.md`](film.md)'s measure. Its film has eleven shots, and
each edit there had a project and an output of its own, so nothing of the
last run could be used. A longer film, or a shot whose script computes for
seconds, gives other figures: nothing is finished before the slowest shot is
built.
