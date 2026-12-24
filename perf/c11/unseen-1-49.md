# The thirteen shots, on the forty-ninth landing

**A new author's five minutes of mathematics are finished in 37 s where the forty-eighth took 62, of science in 55 where it took 73, of 3D in 229 where it took 256.** The illustrated film stands at 479, from 490. No subject is at its aim: mathematics
and science take 6 times as long, 3D 2.5 to 3.8 times, the film 16.

These are the shots of [the first unseen set](unseen-1.md) and [the forty-eighth's page](unseen-1-48.md) once more. They
are development shots by now, so nothing here shows that an aim is met by what a new author will write.

| Seconds for five minutes | Aim | the landing before | **the first time** | again | the first time without blur | 4K, the first time | again |
|---|---:|---:|---:|---:|---:|---:|---:|
| mathematics | 6 | 61.6 | **36.6** | 21.6 | has none | 47.7 | 33.0 |
| science | 10 | 72.7 | **55.2** | 45.0 | 27.8 | 147 | 139 |
| 3D with light | 60 and 90 | 256 | **229** | 210 | 90.4 | 692 | 681 |
| illustrated film | 30 | 490 | **479** | 470 | 213 | 1842 | 1851 |

Seconds of `palladion master` for five minutes at 60 frames a second, 1080p unless it says 4K, on an NVIDIA L4 with 16 processors.
*The first time* is a scene's first video by a running daemon that has made others and never this one: what somebody gets who has just written it, or changed
something in all of it. *Again* is the same video once more. 3D has the motion blur that finished videos have by default. Its authors
baked their light, since the library had no lamp that casts a shadow, so nothing here is a figure for [lit 3D](../../docs/doperpowers/specs/2026-12-11-below-package-design.md), which the aims of 60 and 90 are for.

| Seconds a video | the landing before | **the first time** | again | the first time without blur | 4K, the first time | again |
|---|---:|---:|---:|---:|---:|---:|
| `accumulation` | 2.7 | **2.6** | 1.8 | has none | 5.4 | 4.8 |
| `fourier` | 7.1 | **7.1** | 3.5 | has none | 9.6 | 5.9 |
| `vector_spaces` | 2.0 | **2.1** | 1.9 | has none | 4.8 | 4.7 |
| `ivt` | 31.7 | **14.1** | 8.0 | has none | 13.9 | 7.9 |
| `orbits` | 7.5 | **7.4** | 4.7 | has none | 14.1 | 12.0 |
| `kirchhoff` | 21.4 | **12.1** | 10.0 | 4.3 | 37.7 | 35.2 |
| `forces` | 21.5 | **18.1** | 16.1 | 6.1 | 49.0 | 48.5 |
| `rotation` | 2.2 | **2.3** | 1.8 | has none | 5.6 | 5.1 |
| `saddle` | 47.7 | **38.0** | 33.1 | 15.0 | 93.0 | 89.5 |
| `hub_gear` | 34.4 | **31.8** | 28.1 | 10.7 | 96.1 | 94.1 |
| `reading_room` | 76.9 | **74.5** | 71.8 | 32.1 | 250 | 250 |
| `container_port` | 33.2 | **27.9** | 24.4 | 10.1 | 80.7 | 78.2 |
| `cats` | 119 | **117** | 115 | 51.9 | 449 | 451 |

## What made it quicker

- **What follows the time costs a frame only while it moves** ([#914](https://github.com/SSFSKIM/Palladion/pull/914)): `ivt`, whose scene is nearly all described by the processors, 31.7 → 14.1 s,
  and again 15.0 → 8.0.
- **The picture over a blurred 3D frame has room for what is in it, and no more** ([#929](https://github.com/SSFSKIM/Palladion/pull/929)): `kirchhoff` 21.4 → 12.1 s, `forces` 21.5 → 18.1.
- **A frame's 3D costs the processors less** ([#870](https://github.com/SSFSKIM/Palladion/pull/870), #914), and surfaces without a picture on them are drawn by a program that knows of none: `saddle` 47.7 → 38.0 s, `container_port` 33.2 → 27.9, `hub_gear` 34.4 → 31.8.
- **`reading_room` and `cats` are the GPU's from end to end** and gain 2 to 3%.
- **At 4K 3D stands where it stood,** since the GPU is its limit: `saddle` 90 → 90 s, `hub_gear` 96 → 94, `container_port` 79 → 78, made again. `forces` and `kirchhoff` gain 12% and 16% by #929.
- The files are written with [settings of their own for 10 bits](https://github.com/SSFSKIM/Palladion/pull/926), as large as before and nearer in colour.

## What is left

- **Mathematics waits for its curves,** worked out anew in every frame. C3's work on them is built and for the fiftieth: 62 → 13 s for the first five minutes of the four without 3D.
  Below, two trees that differ in nothing else, both older than the forty-ninth's end.
- **Blur costs these seven 2.3 to 3.1 times their time.** Without it the first five minutes of 3D take 90 s. The aims have it in them.
- **The first time costs what the plan costs:** each frame is described once to plan the video and once more to draw it, which is the most of `ivt`'s and `fourier`'s difference between the two columns.
  [A master that is drawn while it is planned](https://github.com/SSFSKIM/Palladion/pull/956) is in the fiftieth.
- **See-through surfaces** are shaded where they are drawn [in the fiftieth](https://github.com/SSFSKIM/Palladion/pull/953), which halves some frames of `reading_room`. The film gains 2 to 4% by it: `cats` needs something else.

| Seconds a video | first, before | **first, after** | again, before | again, after | whole command, before | after | 4K first, before | after |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `accumulation` | 2.7 | **2.7** | 2.0 | 1.9 | 5.0 | 4.9 | 5.4 | 5.3 |
| `fourier` | 7.2 | **2.2** | 3.7 | 2.0 | 8.2 | 3.3 | 10.3 | 5.0 |
| `vector_spaces` | 2.1 | **2.1** | 1.9 | 2.0 | 3.2 | 3.3 | 5.1 | 5.2 |
| `ivt` | 32.0 | **2.4** | 15.1 | 2.0 | 34.8 | 5.1 | 32.0 | 4.9 |
| `orbits` | 8.1 | **5.6** | 5.6 | 5.1 | 9.8 | 6.9 | 15.0 | 13.8 |

## What an author waits for

| Whole command, s | from nothing | of it script and package | after the change | of it script and package |
|---|---:|---:|---:|---:|
| `accumulation` | 4.8 → 5.1 | 2.2 → 2.5 | 4.1 → 3.8 | 2.3 → 2.5 |
| `fourier` | 8.2 → 8.6 | 1.1 → 1.3 | 6.2 → 5.9 | 1.0 → 1.0 |
| `vector_spaces` | 3.2 → 3.2 | 1.2 → 1.2 | 2.6 → 2.1 | 1.2 → 1.3 |
| `ivt` | 34.5 → 16.8 | 2.8 → 2.8 | 33.7 → 17.0 | 2.7 → 2.8 |
| `orbits` | 8.9 → 8.3 | 1.4 → 1.5 | 8.9 → 8.3 | 1.5 → 1.6 |
| `kirchhoff` | 22.7 → 16.6 | 1.3 → 1.4 | 8.4 → 6.8 | 1.2 → 1.3 |
| `forces` | 52.3 → 49.2 | 30.7 → 31.6 | 57.5 → 51.3 | 31.6 → 32.0 |
| `rotation` | 3.3 → 3.4 | 1.0 → 1.1 | 3.7 → 3.3 | 1.0 → 1.1 |
| `saddle` | 62.4 → 52.4 | 14.7 → 15.6 | 61.4 → 51.0 | 14.9 → 15.2 |
| `hub_gear` | 36.9 → 34.0 | 2.5 → 2.6 | 38.8 → 33.2 | 2.6 → 2.7 |
| `reading_room` | 124.8 → 121.7 | 47.9 → 48.5 | 112.3 → 108.3 | 43.4 → 43.4 |
| `container_port` | 79.9 → 74.7 | 46.8 → 47.3 | 79.7 → 74.4 | 46.5 → 47.3 |
| `cats` | 121.0 → 117.7 | 1.6 → 1.6 | 8.1 → 7.7 | 1.6 → 1.6 |

The forty-eighth's value, then the forty-ninth's. The scripts are the ones that their authors left, which compute light and paths for themselves; since the forty-ninth a slow function marked
`@P.cached` [runs once](https://github.com/SSFSKIM/Palladion/pull/889), and none of these has the mark.

## What each shot leaves idle

| Shot | A video, s | GPU | Encoder | Power, W | Clock, MHz | Processors at work | of others | Busiest thread |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `accumulation`, 1080p | 1.8 | 65% | 62% | 51 | 2040 | 6.4 | 0.5 | 99% |
| `fourier`, 1080p | 3.6 | 35% | 34% | 39 | 2040 | 12.4 | 0.2 | 90% |
| `vector_spaces`, 1080p | 1.9 | 60% | 60% | 48 | 2040 | 4.1 | 0.5 | 41% |
| `ivt`, 1080p | 8.2 | 13% | 15% | 33 | 2040 | 12.3 | 0.2 | 93% |
| `orbits`, 1080p | 4.7 | 91% | 37% | 64 | 2040 | 8.9 | 0.2 | 67% |
| `kirchhoff`, 1080p | 9.5 | 90% | 20% | 71 | 1836 | 7.2 | 0.2 | 57% |
| `forces`, 1080p | 16.4 | 93% | 16% | 71 | 1525 | 4.2 | 0.2 | 36% |
| `rotation`, 1080p | 2.0 | 67% | 65% | 57 | 2040 | 4.9 | 0.5 | 37% |
| `saddle`, 1080p | 33.3 | 96% | 8% | 71 | 1443 | 10.6 | 0.1 | 80% |
| `hub_gear`, 1080p | 28.7 | 97% | 9% | 71 | 1530 | 1.7 | 0.1 | 20% |
| `reading_room`, 1080p | 71.7 | 99% | 4% | 72 | 1437 | 1.0 | 0.1 | 7% |
| `container_port`, 1080p | 24.2 | 97% | 13% | 71 | 1341 | 3.3 | 0.2 | 28% |
| `cats`, 1080p | 114.5 | 100% | 3% | 72 | 1427 | 0.8 | 0.1 | 8% |

One more video of each, watched every fifth of a second. *Processors at work* counts this build's own of 16. A thread near 100% is what the rest waits for.

## How it was read

[Record](unseen/1/reading-49.json) and [the same without blur](unseen/1/reading-49-sharp.json), 2026-12-24, on `palladion-l4-spot2`, to itself: `9b512e70e` of the landing ([#941](https://github.com/SSFSKIM/Palladion/pull/941), `6e0d36680`) with the reading's tools. What came after it
until the landing closed is in tests and build files only. A figure is the mean of two readings, or of the two undisturbed ones of three; a first video during which others kept a processor or more busy is told apart in the record and left out. The GPU's compiled programs are kept
from one daemon to the next, as a user's cache keeps them; the forty-eighth's reading compiled them anew, which cost its first videos up to a second. [The curves, before](unseen/1/reading-curves-before.json)
and [after](unseen/1/reading-curves-after.json).

```sh
tools/env python3 -B -m perf.c11.unseen landings 1 reading-48 reading-49 reading-49-sharp   # the tables, from the records
```
