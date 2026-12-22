# Does the new renderer's lead carry over?

**Yes. On 14 shots nobody had tuned it on, the new renderer makes the
same videos 3.3 times as fast as today's, against 4.2 times on the four
it was tuned on. The whole difference is one shot.** Without
`illustration` the tuned lead by 3.0.

The new renderer's authors measured and optimized on four videos, so a
lead on those four could have come from looking at them. The groups were
fixed on 2026-12-22, when the renderer's sessions said they had neither
timed nor tuned it on the untouched ones:

- **Tuned:** `linearity`, `recap`, `projectile`, `illustration`. The authors
  used native cuts of the first three, of the same length; these are the
  originals.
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

[Its pictures](renderer-quality.md) are compared on another page: slightly more
accurate than today's.

## Later videos

`palladion master` from a built package to a finished file at 1080p, in
a daemon that has made one video before. Seconds of the whole command,
summed over each group:

| | Shots | Today's | The loop | The loop, N5's 2D | Lead | Median shot |
|---|---:|---:|---:|---:|---:|---:|
| Tuned | 4 | 24.3 | 9.4 | 5.8 | 4.2× | 3.3× |
| **Untouched** | 14 | 68.3 | 26.9 | 20.8 | **3.3×** | 3.2× |
| 3D and mixed | 5 | 7.2 | 3.4 | 3.1 | 2.3× | 1.9× |
| Examples | 16 | 12.9 | 5.7 | 4.6 | 2.8× | 2.9× |
| Held out | 4 | 21.4 | 9.3 | 6.7 | 3.2× | 3.4× |

- **None of the 43 is slower.**
- The frame loop with today's 2D pass leads by 2.6× on the tuned and
  2.5× on the untouched: it owes nothing to the four.
- `illustration` is the outlier, 15× with N5's 2D. Six seconds with a fifth
  held and no path reshaped can't speak for illustration in general; the
  library's [One raindrop](library/README.md#a-film-that-never-holds-still)
  is there to test that.

## A daemon's first video

| | Today's | The loop, N5's 2D | Lead | Median shot | Slower |
|---|---:|---:|---:|---:|---:|
| Tuned | 26.6 | 9.6 | 2.8× | 2.3× | 0 |
| **Untouched** | 75.4 | 34.1 | **2.2×** | 2.1× | 0 |
| 3D and mixed | 9.8 | 9.4 | 1.0× | 1.0× | 3 of 5 |
| Examples | 19.8 | 20.5 | 1.0× | 1.0× | 6 of 16 |
| Held out | 23.5 | 11.2 | 2.1× | 2.3× | 0 |

A daemon's first video costs the new renderer half a second more than it
costs today's (0.54 s, the median of the 43), and a video that takes today's
a second can't win that back. Nine of the 43 are
slower, in both blocks, all of them under 1.8 s.

## At 4K

Ten scenes, later videos:

| | Shots | Today's | The loop | The loop, N5's 2D | Lead | Median shot |
|---|---:|---:|---:|---:|---:|---:|
| Tuned | 4 | 35.1 | 17.7 | 10.5 | 3.3× | 2.6× |
| 3D and mixed | 5 | 14.0 | 9.4 | 8.5 | 1.6× | 1.9× |
| Held out | 1 | 10.9 | 6.7 | 5.3 | 2.0× | 2.0× |

**None of the untouched shots is among them, so at 4K it isn't known
whether the lead carries over.** `cube_shell`, 216 translucent cubes, is
slower with the new renderer: 1.48 s against 1.31 s, in both blocks.
`volume`, translucent too, gains 1.1×.

## How it was timed

One NVIDIA L4 host with 16 CPUs, booked, 2026-12-22, natural clocks (2,040
MHz almost throughout), at `c135a5271` of the forty-sixth landing's tree
with the film's branch and a third path added to
[`loop_time.py`](../../cpp/media/tests/loop_time.py). Two blocks, the
order turned round between them; the same frames are drawn in all three.
Neither the scene's Python nor its package is in the time. The
two blocks of a row are 0.4% apart at the median for later videos and
0.9% for first ones. Four short scenes' clocks are 1.2 to 1.5 times
apart (`vertex_form`, `like_terms`, `live_tangent`, `cube_shell`).

All of it is one maker's lessons and the repository's examples, on one
device. 43 shots from them support no interval for another studio.

This replaces a comparison planned through
[`encoded.py`](../../cpp/render/source/tests/encoded.py), whose clock left
out the plan, the chunks and the join. That one also fixed a forecast
beforehand; these rows came first, so none was made.

```sh
tools/env python3 -B -m perf.c11.renderer_transfer        # the tables, from the record
```
