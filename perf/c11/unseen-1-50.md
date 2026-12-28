# The thirteen shots, on the fiftieth landing

**Mathematics is finished three times as soon, 3D and the illustrated film in under three fifths of the time, science as before.** Five minutes, a scene's first video: mathematics 37 → 12 s, science 55 → 52, 3D 229 → 134, the illustrated film 479 → 274. At 4K they take 27, 128, 385 and 1,144.
Science stands because two of its four shots are blurred 3D, and `kirchhoff` gained nothing.

These are the shots of [the first unseen set](unseen-1.md) and [the forty-ninth's page](unseen-1-49.md) once more. Everybody who works on speed knows them by now, so they say what a landing changed and not what a new author gets:
that is [the second set](unseen-2.md), whose 3D stands under real lamps and takes three times as long.

| Seconds for five minutes | Aim | the landing before | **the first time** | again | the first time without blur | 4K, the first time | again |
|---|---:|---:|---:|---:|---:|---:|---:|
| mathematics | 6 | 36.6 | **12.4** | 10.9 | has none | 27.4 | 26.6 |
| science | 10 | 55.2 | **51.7** | 51.4 | 25.5 | 128 | 128 |
| 3D with light | 60 and 90 | 229 | **134** | 126 | 69.8 | 385 | 374 |
| illustrated film | 30 | 479 | **274** | 272 | 206 | 1144 | 1147 |

Seconds of `palladion master` for five minutes at 60 frames a second, 1080p unless it says 4K, on an NVIDIA L4 with 16 processors.
*The first time* is a scene's first video by a running daemon that has made others and never this one: what somebody gets who has just written it, or changed
something in all of it. *Again* is the same video once more. 3D has the motion blur that finished videos have by default. Its authors
baked their light, since the library had no lamp that casts a shadow.

| Seconds a video | the landing before | **the first time** | again | the first time without blur | 4K, the first time | again |
|---|---:|---:|---:|---:|---:|---:|
| `accumulation` | 2.6 | **2.5** | 1.9 | has none | 5.2 | 4.7 |
| `fourier` | 7.1 | **2.1** | 2.0 | has none | 4.7 | 4.6 |
| `vector_spaces` | 2.1 | **2.0** | 1.9 | has none | 4.8 | 4.7 |
| `ivt` | 14.1 | **2.1** | 1.9 | has none | 4.7 | 4.7 |
| `orbits` | 7.4 | **5.1** | 4.8 | has none | 12.7 | 12.6 |
| `kirchhoff` | 12.1 | **12.9** | 13.1 | 4.5 | 28.7 | 27.5 |
| `forces` | 18.1 | **17.6** | 17.4 | 7.0 | 46.3 | 47.6 |
| `rotation` | 2.3 | **1.9** | 1.8 | has none | 5.2 | 5.1 |
| `saddle` | 38.0 | **24.9** | 22.0 | 14.2 | 57.6 | 54.5 |
| `hub_gear` | 31.8 | **23.0** | 22.0 | 10.1 | 73.4 | 72.5 |
| `reading_room` | 74.5 | **32.5** | 31.3 | 18.1 | 100 | 97.5 |
| `container_port` | 27.9 | **20.4** | 19.3 | 10.0 | 57.7 | 56.4 |
| `cats` | 117 | **66.8** | 66.3 | 50.3 | 279 | 280 |

## What made it quicker

- **A video is drawn while it is planned, each frame described once** ([#956](https://github.com/SSFSKIM/Palladion/pull/956)), and C3's core works out curves that follow a value once
  ([#969](https://github.com/SSFSKIM/Palladion/pull/969)): `ivt` 14.1 → 2.1 s, `fourier` 7.1 → 2.1. The first video of a flat scene is now nearly as quick as the next.
- **See-through surfaces are shaded where they are drawn,** at four fixed places a pixel ([#953](https://github.com/SSFSKIM/Palladion/pull/953)): `reading_room` 74.5 → 32.5 s, `cats` 116.6 → 66.8.
- **A blurred frame is described at two moments,** and what stands between them goes straight and turns (`c12/n4-moments`), and many separate solids cost the processors less ([#957](https://github.com/SSFSKIM/Palladion/pull/957)): `saddle` 38.0 → 24.9 s, `hub_gear` 31.8 → 23.0, `container_port` 27.9 → 20.4. Which of the two
  gave how much wasn't taken apart.
- **At 4K,** where the GPU is the limit, as much: `reading_room` 250 → 100, `cats` 449 → 279, `saddle` 93 → 58, `hub_gear` 96 → 73, `container_port` 81 → 58 s.

## What is left

- **`kirchhoff` is slower when it is made again, and different each time:** four passes gave 12.1, 13.1, 14.3 and 16.2 s, where the forty-ninth took 10, and the GPU is at work for three quarters of it. A film of blurred 3D does best with four frames under way at once and gets
  sixteen since the fiftieth ([#967](https://github.com/SSFSKIM/Palladion/pull/967)). A rule for blurred videos is being built.
- **Blur costs these seven 1.3 to 3.8 times their time.** `kirchhoff` pays the most, `cats` the least.
- **3D is held by the GPU's power:** 71 of its 72 W at 1.3 to 1.4 GHz where it could run at 2.0. Work that is saved counts; work side by side doesn't.
- **One rounding costs nothing to speak of.** Since the fiftieth every operation of the 3D kernels rounds by itself, so that a frame has the same bytes however long its process has run. The same tree without that, each shot three to five times by a daemon that had
  drawn for longer than 15 s: `orbits` 4.86 against 4.82 s, `hub_gear` 22.2 and 21.9, `reading_room` 31.2 and 31.0, `container_port` 19.4 and 19.1.

## What an author waits for

| Whole command, s | from nothing | of it script and package | after the change | of it script and package |
|---|---:|---:|---:|---:|
| `accumulation` | 5.1 → 4.6 | 2.5 → 2.4 | 3.8 → 3.3 | 2.5 → 2.0 |
| `fourier` | 8.6 → 3.2 | 1.3 → 1.1 | 5.9 → 3.1 | 1.0 → 1.1 |
| `vector_spaces` | 3.2 → 3.1 | 1.2 → 1.2 | 2.1 → 1.9 | 1.3 → 1.2 |
| `ivt` | 16.8 → 4.8 | 2.8 → 2.9 | 17.0 → 4.7 | 2.8 → 2.8 |
| `orbits` | 8.3 → 6.2 | 1.5 → 1.5 | 8.3 → 6.3 | 1.6 → 1.5 |
| `kirchhoff` | 16.6 → 19.9 | 1.4 → 1.5 | 6.8 → 6.8 | 1.3 → 1.4 |
| `forces` | 49.2 → 47.4 | 31.6 → 31.0 | 51.3 → 50.4 | 32.0 → 31.7 |
| `rotation` | 3.4 → 2.9 | 1.1 → 1.0 | 3.3 → 2.9 | 1.1 → 1.0 |
| `saddle` | 52.4 → 40.0 | 15.6 → 15.2 | 51.0 → 37.8 | 15.2 → 15.2 |
| `hub_gear` | 34.0 → 24.7 | 2.6 → 1.5 | 33.2 → 25.6 | 2.7 → 1.6 |
| `reading_room` | 121.7 → 80.7 | 48.5 → 48.6 | 108.3 → 75.0 | 43.4 → 43.9 |
| `container_port` | 74.7 → 66.8 | 47.3 → 46.7 | 74.4 → 68.4 | 47.3 → 47.9 |
| `cats` | 117.7 → 70.0 | 1.6 → 1.8 | 7.7 → 4.8 | 1.6 → 1.7 |

The forty-ninth's value, then the fiftieth's. The scripts are the ones that their authors left.

## What each shot leaves idle

| Shot | A video, s | GPU | Encoder | Power, W | Clock, MHz | Processors at work | of others | Busiest thread |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `accumulation`, 1080p | 1.9 | 64% | 60% | 56 | 2040 | 5.4 | 0.5 | 99% |
| `fourier`, 1080p | 1.8 | 58% | 66% | 55 | 2040 | 5.5 | 0.5 | 100% |
| `vector_spaces`, 1080p | 2.0 | 65% | 65% | 54 | 2040 | 5.0 | 0.5 | 99% |
| `ivt`, 1080p | 1.9 | 64% | 62% | 57 | 2040 | 4.7 | 0.5 | 33% |
| `orbits`, 1080p | 4.8 | 91% | 35% | 69 | 1989 | 3.6 | 0.3 | 50% |
| `kirchhoff`, 1080p | 10.7 | 79% | 18% | 65 | 1928 | 3.4 | 0.2 | 50% |
| `forces`, 1080p | 17.7 | 90% | 15% | 69 | 1601 | 1.9 | 0.2 | 32% |
| `rotation`, 1080p | 2.0 | 62% | 59% | 62 | 2040 | 3.0 | 0.5 | 30% |
| `saddle`, 1080p | 21.6 | 97% | 13% | 71 | 1365 | 3.1 | 0.1 | 22% |
| `hub_gear`, 1080p | 21.9 | 98% | 13% | 72 | 1440 | 1.1 | 0.1 | 13% |
| `reading_room`, 1080p | 31.3 | 98% | 10% | 71 | 1308 | 1.6 | 0.1 | 11% |
| `container_port`, 1080p | 19.1 | 97% | 16% | 71 | 1347 | 1.8 | 0.2 | 16% |
| `cats`, 1080p | 66.1 | 100% | 5% | 72 | 1399 | 0.7 | 0.1 | 8% |

One more video of each, watched every fifth of a second. *Processors at work* counts this build's own of 16. A thread near 100% is what the rest waits for.

## How it was read

[Record](unseen/1/reading-50.json) and [the same without blur](unseen/1/reading-50-sharp.json), 2026-12-25, on `palladion-l4-spot2`, to itself under `tools/measure`: `82e58d760`, which is the landing
([#980](https://github.com/SSFSKIM/Palladion/pull/980), `afb50f7c4`) but for documents, two tests and the reading's tools. A figure is the mean of two readings; `kirchhoff`, `orbits` and `forces` were read four times, and `kirchhoff` stands with the second quickest, by [the set's rule](unseen.md).

```sh
tools/env python3 -B -m perf.c11.unseen landings 1 reading-49 reading-50 reading-50-sharp   # the tables, from the records
```
