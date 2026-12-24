# A daemon after a day's work

**After 250 edits and 80 videos of the library's scenes the daemon is as quick with flat shots as it was at the start.** A light
video takes 0.85 s, a heavy one 2.5 and an edit's picture 0.10, at every one of eleven looks.
Its memory grows from 3.0 to 5.3 GB. One shot by a new author is known that heavy 3D before it slows: `kirchhoff`, by half.

`palladiond` stays up while an author works and keeps what it made: opened
scenes, products on the GPU, pipelines. In [the unseen shots' first
reading](unseen-1.md#what-was-found-since) that made it slower: after one video of `kirchhoff` every later
video took 1.1 s more, since each step of the frame loop walked all the
products that the shot had left. No page of C11's had asked for it.

[`used_daemon.py`](used_daemon.py) lets one daemon work through a day. In each of ten rounds it takes 25 edits of
five scenes in turn (three flat, two in 3D), each a `palladion preview scene.py --at T` with its contact
sheet, and makes finished videos of eight other shots. Before the first round and after each it
times the same three things: a video of `projectile`, whose light frames wait for anything the daemon does between them, one
of `raindrop`, the library's heaviest flat shot, and the picture of a fresh edit.

| Edits before | Videos before | `projectile`, s | `raindrop`, s | An edit's picture, s | Memory, MB | GPU memory, MB | Other processors at work |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 0 | 0 | 0.86 | 2.52 | 0.10 | 2,953 | 7,624 | 0.8 |
| 25 | 8 | 0.85 | 2.48 | 0.10 | 3,552 | 14,311 | 0.8 |
| 50 | 16 | 0.84 | 2.45 | 0.10 | 3,891 | 14,318 | 0.8 |
| 75 | 24 | 0.85 | 2.52 | 0.10 | 4,135 | 14,315 | 0.8 |
| 100 | 32 | 0.84 | 2.45 | 0.10 | 4,374 | 14,316 | 0.8 |
| 125 | 40 | 0.85 | 2.48 | 0.10 | 4,540 | 14,315 | 0.8 |
| 150 | 48 | 0.85 | 2.50 | 0.10 | 4,809 | 14,312 | 0.8 |
| 175 | 56 | 0.85 | 2.49 | 0.10 | 5,050 | 14,315 | 0.8 |
| 200 | 64 | 0.85 | 2.47 | 0.10 | 5,254 | 14,315 | 0.8 |
| 225 | 72 | 0.86 | 2.46 | 0.10 | 5,173 | 14,299 | 0.7 |
| 250 | 80 | 0.85 | 2.52 | 0.10 | 5,328 | 14,312 | 0.8 |

Medians of three videos and of five pictures, 1080p. Each look makes four videos of a shot and leaves out the first, which opens its scene anew.
The looks come on top of the edits and videos counted: 13 of their own each time. *Other processors at work* are all but the daemon's and its
commands', so the edits' own Python and whatever others run: below one, the host was quiet.

- **What `kirchhoff` did, a day of these scenes doesn't do.** The walk is still in the loop, and their products are too few for it to
  show.
- **`kirchhoff` itself still feels what came before.** On the forty-ninth's line, without blur, it takes 3.3 to 3.6 s a video, seven times in a row after the
  first; after one video of `cats` and one of `container_port` 5.2, 5.4 and 4.2. `forces` and `accumulation` don't, within 4%.
  The daemon remembered how much room the lists of see-through surfaces had needed in the last three videos, whatever their scene, and gave every frame that much, so
  after `cats` fewer frames of `kirchhoff` fitted side by side. A film is one video, so a light shot after a heavy one paid too. A change on its way to the fiftieth landing remembers by scene, and
  both are gone:

  | Seconds, without blur | sizes by video | sizes by scene |
  |---|---:|---:|
  | `kirchhoff` after `cats`, four videos in turn | 5.0 5.3 5.5 4.0 | 3.9 3.3 3.2 3.3 |
  | a film of 60 frames of each of `cats`' shots and then `kirchhoff` | 8.3; 8.1 | 6.5; 6.4 |
  | the same film with `kirchhoff` first | 6.3 | 6.3; 6.2 |

  An L4 like the other's, with under a processor of others' work beside each row. Alone and after its first video `kirchhoff` takes 3.1 to 3.4 s there.
- **Edits make it grow, up to a bound.** Each is a new package, and opened scenes are kept up to a thirty-second of the host's
  memory, between half a gigabyte and four ([`frame_keys.cpp`](../../cpp/daemon/jobs/src/frame_keys.cpp)): 2.1 GB on this host, which has 66.
  With edits alone it grows by 2.0 GB in the first 200, some 8 MB for each edit with the 40 of the looks, and by 0.1 in the next 100. With videos
  alone it grows by 1.2 GB in 96, the looks' 60 edits among them. After ten minutes without a request the scenes
  kept fall to a quarter of a gigabyte, by the code.
- **The first picture after other work takes 0.13 s,** a fourth more than the next ones.
- **The three gigabytes at the start have none that we know of.** They are there after four videos of each kind and
  eight pictures.

## Limits

- One host (NVIDIA L4, 16 CPUs, 66 GB), 2026-12-23, the forty-eighth landing's `4f7297a04` with changes under `perf/c11/`.
- One author, one edit after the other with a second and a half between them, and scenes of the library. The probes are flat, and a day of heavier 3D would leave more on the
  GPU, where 14.3 GB of 23 are in use from the first round on.
- A run just before had its last three looks beside another session's build: 3.5 to 3.7 s and 5.8 to 6.2 for the same
  videos. Hence the last column.

## Replay

```sh
tools/env python3 -B -m perf.c11.used_daemon                 # the table, from the record
tools/env tools/measure --quiet-gpu python3 -u -B -m perf.c11.used_daemon "$NEW" --rounds 10    # 16 minutes on a booked device, then --pack "$NEW"
```
