# The thirteen shots again, on the forty-eighth landing

**Without blur the forty-eighth makes three of these shots 2 to 8 times as fast as the forty-seventh
and the other four with 3D in 7 to 33% less time. The motion blur that it now gives every finished 3D video costs
more than that in five of the seven.** Five minutes of the four 3D shots take 220 s with it, 84 without,
and took 154 before.

This is the [first set of unseen shots](unseen-1.md) once more. They are development shots since its
first reading: their slowness was taken apart and worked on, so nothing here
shows that an aim is met by what a new author will write.

| Seconds for five minutes | Aim | the forty-seventh | **the forty-eighth** | without blur | 4K, the forty-seventh | 4K |
|---|---:|---:|---:|---:|---:|---:|
| mathematics | 6 | 14.1 | **31.9** | has none | 32 | 44 |
| science | 10 | 62.5 | **60.9** | 22.5 | 107 | 159 |
| 3D with light | 60 and 90 | 153.9 | **219.6** | 84.4 | 292 | 691 |
| illustrated film | 30 | 457.9 | **474.7** | 208.3 | 1899 | 1845 |

As in the first reading: seconds of `palladion master` for five minutes at 60 frames a second,
at 1080p unless it says 4K, later videos of a warm daemon on an NVIDIA L4 ([the first one takes longer](#the-first-time-takes-longer-and-it-is-what-one-gets)). *Mathematics* now has `ivt`
in it, which had no video before. Without it, it takes 14.0 s, as it did.

| Seconds a video | the forty-seventh | **the forty-eighth** | without blur | blur costs | 4K, the forty-seventh | 4K |
|---|---:|---:|---:|---:|---:|---:|
| `accumulation` | 2.2 | **2.0** | – | – | 5.3 | 4.7 |
| `fourier` | 3.7 | **3.6** | – | – | 6.6 | 5.9 |
| `vector_spaces` | 1.7 | **2.0** | – | – | 5.4 | 5.0 |
| `ivt` | – | **15.0** | – | – | – | 15.1 |
| `orbits` | 5.5 | **5.4** | – | – | 14.0 | 13.2 |
| `kirchhoff` | 29.4 | **16.8** | 3.5 | 4.8 times | 39.0 | 41.9 |
| `forces` | 8.5 | **20.0** | 5.7 | 3.5 times | 19.0 | 55.3 |
| `rotation` | 1.8 | **1.9** | – | – | 5.4 | 5.1 |
| `saddle` | 15.2 | **36.9** | 12.4 | 3.0 times | 37.6 | 90.5 |
| `hub_gear` | 12.4 | **30.2** | 10.1 | 3.0 times | 35.3 | 96.5 |
| `reading_room` | 34.1 | **72.6** | 31.6 | 2.3 times | 111.1 | 253.5 |
| `container_port` | 53.8 | **25.1** | 9.4 | 2.7 times | 35.3 | 78.5 |
| `cats` | 111.6 | **115.7** | 50.7 | 2.3 times | 462.8 | 449.5 |

## The first time takes longer, and it is what one gets

**The first video of a scene takes 62 s for five minutes of mathematics, not 32, and 73 for science, 256 for 3D and 490 for the film.** The figures on this
page are, like those of the first reading, for a daemon that has made that very video before. Nobody asks for the same video twice: every edit makes a new
scene, and only the parts of the old video that it leaves alone are kept.

| Seconds for five minutes, 1080p | the forty-seventh, the first time | again | the forty-eighth, the first time | again |
|---|---:|---:|---:|---:|
| mathematics | 27 | 14 | 62 | 32 |
| science | 86 | 63 | 73 | 61 |
| 3D with light | – | 154 | 256 | 220 |
| illustrated film | 457 | 458 | 490 | 475 |

The forty-seventh's 3D has no figure for the first time: `reading_room`'s whole command and its videos are from two passes.

Before it draws, the daemon describes every frame once to plan the video, and then each again to draw it. That doubles `ivt` (31.7 s, then
15.0) and `fourier` (7.1, 3.6), where describing is most of the work, and adds 8 to 11 s to `saddle` and `container_port`.
A part is the daemon's own first use of a kind of drawing, which no later scene pays: on the forty-ninth's line `kirchhoff` with its author's change took 0.3 s longer
the first time than later, `orbits` and `fourier` with theirs still 2.3 and 2.5 ([record](used-daemon.json), beside another session's build). [A master that is drawn while it is
planned](../../docs/doperpowers/plans/2026-12-14-p1-c12-n4-frame-loop.md) is being built.

## Shot by shot

- **Blur costs these shots 2.3 to 4.8 times their time,** most in `kirchhoff` and `forces`, which have labels over the 3D.
  It is half a frame of shutter, on in finished videos since #885, for frames with 3D in them only. `--shutter-steps 1`
  leaves it out. At 4K only the default was timed: `forces` and the four of 3D take 2.2 to 2.9 times what they took before.
  In all seven shots each frame's 3D is drawn from two views and every pixel's motion looked up between them; none falls back to eight
  pictures. Labels that move over it are described at all eight moments, which costs the processors: four of five frames of `kirchhoff`, two of three of `forces`.
- **What the landing gained shows without it, and three shots have most of it:** `kirchhoff` 29.4 → 3.5 s, `container_port` 53.8 → 9.4
  ([formula surfaces share their nodes](https://github.com/SSFSKIM/Palladion/pull/869)), and `cats` 111.6 → 50.7
  ([long lists of see-through surfaces](https://github.com/SSFSKIM/Palladion/pull/880)). In a fresh daemon the forty-seventh took 36 s for
  `container_port`, not 54 ([why](unseen-1.md#what-was-found-since)); by that, 3D was at 130 s before, not 154.
- **`ivt` can be finished now** and takes 15 s for 50 s of video, for describing its curves: the GPU is 7% busy.
- **Flat shots stand about where they stood,** `accumulation` 12% quicker and `vector_spaces` 14% slower
  at 1080p. At 4K all five are 5 to 11% quicker.

- **Made once more after all the others,** `accumulation` takes 2.2 s and not 2.0, `hub_gear` 33.9 and not 30.2, `kirchhoff` less than before, and the other
  ten stay within a tenth. Without blur `kirchhoff` and `forces`, which there come soon after `cats`, take 6.2 s and not 3.5, and 8.4 and not 5.7.
- **[A 3D shot is slower right after heavier 3D](used-daemon.md).** Without blur, eight videos of it in a row take 3.3 to 3.6 s each after the first. After
  one of `cats` and one of `container_port` in the same daemon it takes 5.2, 5.4 and 4.2; `forces` and `accumulation` stay within 4%
  ([record](used-daemon.json), on the forty-ninth's line, the host quiet).

## What each author waits for

| Whole command, s | from nothing | of it script and package | after the change | of it script and package |
|---|---:|---:|---:|---:|
| `accumulation` | 5.8 → 4.8 | 3.2 → 2.2 | 4.5 → 4.1 | 3.2 → 2.3 |
| `fourier` | 11.2 → 8.2 | 1.2 → 1.1 | 7.7 → 6.2 | 1.3 → 1.0 |
| `vector_spaces` | 3.6 → 3.2 | 1.8 → 1.2 | 2.7 → 2.6 | 1.8 → 1.2 |
| `ivt` | – → 34.5 | – → 2.8 | – → 33.7 | – → 2.7 |
| `orbits` | 11.3 → 8.9 | 3.0 → 1.4 | 11.7 → 8.9 | 3.1 → 1.5 |
| `kirchhoff` | 44.3 → 22.7 | 1.6 → 1.3 | 17.2 → 8.4 | 1.5 → 1.2 |
| `forces` | 40.7 → 52.3 | 31.7 → 30.7 | 42.2 → 57.5 | 32.5 → 31.6 |
| `rotation` | 4.9 → 3.3 | 2.6 → 1.0 | 4.9 → 3.7 | 2.6 → 1.0 |
| `saddle` | 36.9 → 62.4 | 17.3 → 14.7 | 35.7 → 61.4 | 17.8 → 14.9 |
| `hub_gear` | 17.1 → 36.9 | 3.7 → 2.5 | 16.8 → 38.8 | 3.9 → 2.6 |
| `reading_room` | 128.3 → 124.8 | 79.9 → 47.9 | 81.5 → 112.3 | 50.4 → 43.4 |
| `container_port` | 113.3 → 79.9 | 48.7 → 46.8 | 107.1 → 79.7 | 48.8 → 46.5 |
| `cats` | 113.0 → 121.0 | 1.6 → 1.6 | 4.1 → 8.1 | 1.6 → 1.6 |

The forty-seventh's value, then the forty-eighth's. From save to package every script is as quick or quicker
([#881](https://github.com/SSFSKIM/Palladion/pull/881)); `forces` and `container_port` compute 30 and 46 s in their own. The
finished file comes later where blur outweighs that: `saddle`, `hub_gear`, `forces` and, after a change, `reading_room`.

## What each shot leaves idle

| Shot | A video, s | GPU | Encoder | Power, W | Clock, MHz | Processors at work | of others | Busiest thread |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `accumulation`, 1080p | 1.9 | 69% | 62% | 61 | 2040 | 5.3 | 0.3 | 100% |
| `fourier`, 1080p | 3.7 | 31% | 31% | 47 | 2040 | 12.7 | 0.1 | 93% |
| `vector_spaces`, 1080p | 1.9 | 61% | 64% | 60 | 2040 | 4.1 | 0.5 | 45% |
| `ivt`, 1080p | 15.0 | 7% | 7% | 39 | 2040 | 13.0 | 0.1 | 99% |
| `orbits`, 1080p | 5.4 | 94% | 32% | 71 | 1920 | 7.2 | 0.2 | 52% |
| `kirchhoff`, 1080p | 16.4 | 71% | 12% | 61 | 1896 | 5.2 | 0.1 | 59% |
| `forces`, 1080p | 19.9 | 86% | 14% | 70 | 1594 | 4.0 | 0.1 | 45% |
| `rotation`, 1080p | 1.8 | 74% | 69% | 66 | 2028 | 5.0 | 0.4 | 45% |
| `saddle`, 1080p | 37.2 | 85% | 7% | 71 | 1484 | 12.2 | 0.1 | 92% |
| `hub_gear`, 1080p | 30.4 | 95% | 8% | 70 | 1544 | 1.9 | 0.1 | 25% |
| `reading_room`, 1080p | 72.7 | 99% | 3% | 72 | 1421 | 1.1 | 0.1 | 8% |
| `container_port`, 1080p | 24.9 | 97% | 13% | 72 | 1317 | 6.1 | 0.1 | 45% |
| `cats`, 1080p | 115.6 | 100% | 3% | 72 | 1410 | 0.8 | 0.1 | 9% |
| `accumulation`, 2160p | 4.7 | 62% | 94% | 62 | 2031 | 1.8 | 0.2 | 17% |
| `fourier`, 2160p | 5.9 | 38% | 81% | 52 | 2040 | 6.3 | 0.2 | 48% |
| `vector_spaces`, 2160p | 5.0 | 54% | 95% | 61 | 2035 | 1.4 | 0.2 | 13% |
| `ivt`, 2160p | 15.2 | 18% | 28% | 42 | 2040 | 13.0 | 0.1 | 99% |
| `orbits`, 2160p | 13.2 | 97% | 55% | 71 | 1796 | 2.7 | 0.1 | 20% |
| `kirchhoff`, 2160p | 42.5 | 88% | 20% | 67 | 1720 | 2.3 | 0.1 | 18% |
| `forces`, 2160p | 55.0 | 94% | 21% | 70 | 1447 | 1.7 | 0.1 | 14% |
| `rotation`, 2160p | 5.1 | 56% | 97% | 67 | 2028 | 1.7 | 0.2 | 12% |

One more video of each, watched every fifth of a second; at 4K not of the four of 3D and `cats`. *Processors at work* counts this build's own of 16. A thread near
100% is what the rest waits for.

- **With blur, `forces`, all four of 3D and `cats` are the GPU's, at its power limit:** 70 to
  72 W, where its clock falls from 2,040 MHz to between 1,317 and 1,594. `saddle` is the processors' as well: one thread is at 92%, and 12 of 16 at work.
- **`fourier` and `ivt` wait for the processors,** 13 of 16 at work.
- **At 4K the light shots are the encoders':** 94 to 97% busy.

## How it was read

[Record](unseen/1/reading-48.json) and [the same without blur](unseen/1/reading-48-sharp.json), 2026-12-23: `f9f3e61ce`, which is the
landing's `4f7297a04` and changes under `perf/c11/`. The same host as the first reading, to itself. The two videos of a figure
agree within 4%. Without blur the second of the two stands, since the first also made its pipelines. The pictures
weren't compared with the exact area again.

```sh
tools/env python3 -B -m perf.c11.unseen again 1 reading-48 reading-48-sharp   # the tables, from the records
```
