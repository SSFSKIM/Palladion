# Does the new renderer's lead carry over?

**Yes, at 1080p and at 4K. On 14 shots nobody had tuned it on, the new
renderer makes the same finished videos 3.3 times as fast as the one before
at 1080p and 2.7 times at 4K.** On the four it was tuned on it is 4.2 and
3.4 times, and the whole difference is one shot: without `illustration`
they lead by 3.0 and 2.4. An illustrated film made afterwards, in which
nothing stands still, comes out 7 and 8 times as fast. Of 44 shots none is
slower at either size, once a daemon has made its first video.

The new renderer's authors measured and optimized on four videos, so a
lead on those four could have come from looking at them. The groups were
fixed on 2026-12-22, when the renderer's sessions said they had neither
timed nor tuned it on the untouched ones:

- **Tuned:** `linearity`, `recap`, `projectile`, `illustration`. The authors
  used [native cuts](library/native-cuts.md) of the first three, which the
  library now has under these names. The rows here, of these three and of six
  untouched shots, are of the scripts that the native cuts replaced.
- **Untouched:** 14 of the library's other development math and
  illustration shots, from 12 source projects.
- **3D and mixed:** its five shots with 3D in them.
- **Examples:** 16 short scenes of `examples/`, three of them in the library
  too. The authors' tests draw them, and the new frame layer had been timed
  on `vertex_form`, so that three shots first counted as untouched were moved
  here after the rows were in.
- **Held out:** the four excerpts of the three anchor chapters. `discs`
  was profiled on 2026-12-22 to find what its CPU time went to. No
  constant was chosen on it, but it isn't untouched.
- **One raindrop:** [a thirty-second illustrated film](library/README.md#a-film-that-never-holds-still)
  made on 2026-12-22, after the groups, because the tuned `illustration` was the
  only one of its kind. Nothing in the tree timed here was made for it. It is
  a row of its own: it takes longer than the fourteen together.

[Its pictures](renderer-quality.md) are compared on another page: slightly more
accurate than before.

## Later videos

`palladion master` from a built package to a finished file, in a daemon
that has made one video before. Seconds of the whole command, summed over
each group:

| | Shots | 1080p, before | New | Lead | Median shot | 4K, before | New | Lead | Median shot |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Tuned | 4 | 24.2 | 5.7 | 4.2× | 3.3× | 35.2 | 10.5 | 3.4× | 2.6× |
| **Untouched** | 14 | 67.9 | 20.8 | **3.3×** | 3.2× | 99.9 | 37.2 | **2.7×** | 2.6× |
| 3D and mixed | 5 | 7.2 | 3.1 | 2.3× | 2.0× | 14.0 | 7.3 | 1.9× | 1.9× |
| Examples | 16 | 12.3 | 4.3 | 2.8× | 2.9× | 18.5 | 7.5 | 2.5× | 2.4× |
| Held out | 4 | 21.2 | 6.7 | 3.2× | 3.4× | 31.6 | 13.8 | 2.3× | 2.4× |
| One raindrop | 1 | 117.2 | 16.1 | 7.3× | 7.3× | 146.2 | 17.4 | 8.4× | 8.4× |

- **None of the 44 is slower at either size.** The least gain is on
  `cube_shell`, 216 glass cubes: 1.6× and 1.09×. Other solids and glass
  (`classroom`, `volume`, `expr_surface`, `tetrahedron`) gain 1.8 to 2.1× at
  1080p and 1.4 to 2.0× at 4K.
- In frames a second of the whole command the slowest by far is `raindrop`: 112
  at 1080p and 103 at 4K. Next come `tangent_zoom` (502), `cube_shell` (526)
  and `physics` (575) at 1080p, and `cube_shell` (149), `tangent_zoom` (297)
  and `physics` (304) at 4K.
- **Illustration gains most.** `illustration` is 15 and 13 times as fast,
  but that is six seconds with a fifth held and no path reshaped. One raindrop
  has 1,700 paths in view, two in five of them reshaped from frame to frame,
  and 1,800 different frames: 117 → 16 s at 1080p.

## A daemon's first video

| | Shots | 1080p, before | New | Lead | Median shot | 4K, before | New | Lead | Median shot |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Tuned | 4 | 26.1 | 7.9 | 3.3× | 2.7× | 37.4 | 12.9 | 2.9× | 2.3× |
| **Untouched** | 14 | 74.6 | 27.6 | **2.7×** | 2.5× | 106.6 | 44.8 | **2.4×** | 2.2× |
| 3D and mixed | 5 | 9.6 | 6.3 | 1.5× | 1.4× | 16.7 | 11.8 | 1.4× | 1.4× |
| Examples | 16 | 18.5 | 11.8 | 1.6× | 1.6× | 25.5 | 16.0 | 1.6× | 1.6× |
| Held out | 4 | 22.9 | 8.8 | 2.6× | 2.8× | 33.5 | 16.0 | 2.1× | 2.2× |
| One raindrop | 1 | 121.6 | 21.0 | 5.8× | 5.8× | 150.7 | 22.5 | 6.7× | 6.7× |

A daemon's first video costs both renderers about half a second more than a
later one, so short videos gain less. **One shot's first video is slower with the
new renderer:** `cube_shell`, by 2% at 1080p and 7% at 4K, in both blocks. This takes the pipelines a daemon
keeps on disk: compiling all of them, once for a machine and a build, adds
up to 0.6 s more.

## How it was timed

One NVIDIA L4 host with 16 CPUs, booked, 2026-12-22, natural clocks, at
`4a750bf80`: the forty-sixth landing's tree (`604298489`), which makes the new
renderer the default on Linux, and the timing scripts
([`loop_time.py`](../../cpp/media/tests/loop_time.py)). The new renderer's rows set
nothing, as a user's do; the other's set `PALLADION_FRAME_PATH=present`. Each
row says which renderer drew it, and none of the new one's fell back. Two
blocks, the order turned round between them. Neither the scene's Python nor
its package is in the time.

The two blocks of a row are 0.4% apart at the median for later videos, 5.5%
at most, and 1.5% for first ones. Three first videos are 18 to 43% apart: `vertex_form`, the
run's very first, which compiled the pipelines, `cube_shell`, and `physics`,
timed while another process ended.

All of it is one maker's lessons and the repository's examples, on one
device. 44 shots from them support no interval for another studio, and
today's Macs still use the renderer before.

An earlier run at `c135a5271`, in this file's history, had the new frame loop
with the old 2D pass as well: 2.5× on the untouched at 1080p.

```sh
tools/env python3 -B -m perf.c11.renderer_transfer        # the tables, from the record
```
