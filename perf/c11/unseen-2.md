# The second unseen set: thirteen new shots on the fiftieth landing

**Five minutes of mathematics take 13 s, of science 20, of 3D under real lamps 389, of illustrated film 145 s.** That is twice the aim for flat lessons, and four to six times the aim for lit 3D. These are figures for the next author: nobody who works on the engine had heard of a topic before the set was read.

| Seconds for five minutes | Aim | the first set, whose shots are known | **the second set, by nobody seen** | again | a thousand different pictures |
|---|---:|---:|---:|---:|---:|
| mathematics | 6 | 12 | **13** | 11 | 1.5 |
| science | 10 | 52 | **20** | 19 | 1.3 |
| 3D with light | 60 and 90 | 134 | **389** | 371 | 22.0 |
| illustrated film | 30 | 274 | **145** | 151 | 9.2 |

Seconds of `palladion master` for five minutes at 60 frames a second, 1080p, NVIDIA L4 with 16 processors: a scene's first video by a running daemon that has made others. *Again* is the same video once more. The last column can't gain from pictures that stand still.
The first set's column is [its reading on the same landing](unseen-1-50.md): in 3D its light is baked, so the two are not the same picture.

| Shot | By | Lasts, s | Different pictures | **First video, s** | again | after the change: whole command | GPU at work |
|---|---|---:|---:|---:|---:|---:|---:|
| `riemann_sums` | Claude | 54 | 67% | **4.0** | 3.2 | 6.5 | 94% |
| `graphs` | Gemini | 54 | 38% | **2.4** | 1.6 | 4.1 | 95% |
| `computing_limits` | Claude | 53 | 53% | **1.5** | 1.4 | 2.8 | 97% |
| `asymptotes` | Gemini | 49 | 44% | **1.4** | 1.3 | 3.2 | 98% |
| `1d_motion` | Claude | 49 | 100% | **2.3** | 2.2 | 3.2 | 86% |
| `atom_spectra` | Gemini | 49 | 97% | **4.4** | 4.4 | 6.4 | 99% |
| `molarity_representations` | Claude | 52 | 99% | **4.1** | 3.9 | 4.3 | 95% |
| `properties_k` | Gemini | 56 | 58% | **3.0** | 2.8 | 2.5 | 93% |
| `down_landscape` | Claude | 57 | 100% | **56.0** | 53.1 | 58.2 | 98% |
| `lens_aperture` | Gemini | 42 | 91% | **41.8** | 39.6 | 41.2 | 93% |
| `before_play` | Claude | 49 | 100% | **80.4** | 80.2 | 93.9 | 96% |
| `after_rain` | Gemini | 42 | 100% | **68.7** | 62.5 | 66.5 | 98% |
| `life_star` | Gemini | 72 | 88% | **34.6** | 36.2 | 11.9 | 69% |

*The change* is what each author thought a viewer would ask for first; its time is the whole command, script and all. Lessons and the film have words, spoken by silence of estimated length.

## What it says

- **Flat lessons carry over.** The first set's four in mathematics, which everybody has worked on for three landings, take 12 s, and four that nobody knew take 13. In the first set the processors were the limit; here the GPU is at work for 86 to 99% of the time.
- **Lit 3D is the gap.** A lamp whose shadows are real makes a five-minute film take five to eight minutes, 16 to 27 ms a picture. All eight lit shots hold shadows of one to three lamps and a sky or a fill, which is the level *lit* that [the aims of 60 and 90 s](../../docs/doperpowers/specs/2026-12-11-below-package-design.md) are for;
  all but `hub_gear` also have surfaces with their author's own shader, and most a finish, whose level has no more than 117 s.
- **The two makers are alike in speed:** Claude's lessons 1.5 to 4.1 s, Gemini's 1.4 to 4.4; their 3D 56 and 80 s against 42 and 69.
- **One video of some two hundred took eleven seconds longer** (`asymptotes` after all the others, 12.1 s for 1.3). It didn't come back in a hundred repeats, nor when the same scenes were made in the same order. The encoder's side waits for at most ten seconds when no surface comes free, which would fit; nothing proves it.

## Baked light against lamps

The first set's authors had no lamp that casts a shadow and baked their light. New authors were given the same four topics:

| | Lines of script and shader, baked | with lamps | Package, MB, baked | with lamps | Five minutes, s, baked | **with lamps** |
|---|---:|---:|---:|---:|---:|---:|
| `saddle` | 742 | 581 | 136 | 13 | 129 | **263** |
| `hub_gear` | 944 | 755 | 18 | 41 | 127 | **606** |
| `reading_room` | 1,888 | 769 | 168 | 51 | 174 | **484** |
| `container_port` | 1,401 | 1,265 | 85 | 25 | 108 | **355** |

**Half to four fifths of the script and a third of the package, for two to five times the wait.** The light's builders know these topics, so this compares two ways to make a scene and meets no aim. *Lines* leave out what only draws `reading_room`'s book.

## What they missed

Two fresh readers saw six moments of each shot, knew nothing of its maker, and held it against the best of its kind ([their words](unseen/2/readers.json)):

| | Could stand among the best | A few days' work away | Far |
|---|---|---|---|
| both say | `riemann_sums` | `graphs`, `computing_limits`, `1d_motion`, `atom_spectra`, `molarity_representations`, `down_landscape` | `properties_k`, `after_rain`, `life_star` |
| they differ | | `asymptotes`, `lens_aperture`, `before_play`: near for one, far for the other | |

What both miss most often, across the shots:

- **The step that carries the idea is said and not drawn.** No photon in `atom_spectra`, no lit walk at the end of `graphs`, no bent ray in `lens_aperture`, no molecules when `properties_k` reverses its reaction.
- **One subject that owns the frame.** Four lessons divide the picture into titled boxes with the drawing small in one of them.
- **Surfaces that answer to light:** glass that doesn't bend what is behind it, water that mirrors nothing, footlights that light nobody, in all four 3D shots, and a star that is one smooth ball in new colours. This is the engine's: refraction, mirrors of what stands beside and light from what shines are not in the fiftieth.

The first two are the authors' and the guide's. Five of the six that at least one reader calls far are Gemini's, of its seven; its work also broke off three times when its quota ran out.


**What the authors wanted and hadn't,** from [their reports](unseen/2), of the eight in 3D: depth of field (three; "of a 3D scene it is not built yet"), their own shader on `Copies` (four; "only surfaces of the engine's own material can be copied yet"), copies that follow a sampled path (three), mirrors of what stands
beside (four), more than eight lamps (one). In lessons: a camera whose width follows a value (two), `LaggedStart` of sequences (two), a paper shader under a moving camera (one).
**Gone since [the first set](unseen/1/notes.md):** lamps with shadows, gradients, a sans typeface, a changing number in the text face. **Still there:** a table read inside a surface or a copy; `VGroup` that refuses solids without naming `Group` (five authors).
**The guide** doesn't say how to make a solid shine (`node.emission`), which names a shader's fields can't have, that eight lamps are the limit, or that `.until(cue)` wants `run_time=(low, high)`.

## How it was read

Topics by lot from the closed fiftieth (`4b3ac101a`), 2026-12-25; [the rules](unseen.md#from-the-second-set-on) are older than the set. [Record](unseen/2/reading.json), and [the four made again](unseen/1-again/reading.json), on `palladion-l4-spot2`, to itself under `tools/measure`, by the landing's own tree with the reading's tools (`82e58d760`).
Three things went other than planned. `graphs` didn't build at first: its author's last changes had never been drawn, because its tools ran out of time on the crowded machine; it was given the message and mended it. The authors in 3D looked at their stills on processors, where a frame that takes over 20 s is stopped, so some left out a soft fill that the GPU
draws. And eight opened the file with the second request early; they say that they did nothing about it. The next set keeps it out of their directory.
