# Thirteen shots by new authors, on the forty-seventh landing

**New shots miss every aim by subject. Five minutes of mathematics take 14 s
where 6 is the aim, of science 63 for 10, of 3D 154 for 60 to 90 and without the
lights that the aim includes, of an illustrated film 458 for 30. One shot of the
thirteen can't be finished at all.** The library's own shots take 7.5, 10.3 and 28 s
on the same tree, so they don't show what a new author gets.

Thirteen agents who hadn't seen Palladion wrote a shot each from [the same
brief](unseen/brief.md), on topics that a hash drew once the tree was frozen
([the rules](unseen.md)). Nobody who works on the renderer knew the topics
before the first pass.

![A picture from each of the twelve that have a video](unseen-1.jpg)

| Seconds for five minutes | Aim | The library | **Unseen** | 4K | for 1,000 different pictures: the library | unseen |
|---|---:|---:|---:|---:|---:|---:|
| mathematics | 6 | 7.5 | **14.1** | 32 | 0.71 | 0.94 |
| science | 10 | 10.3 | **62.5** | 107 | 0.74 | 3.64 |
| 3D with light | 60 and 90 | 16 to 31, without light | **153.9** | 292 | – | 8.55 |
| illustrated film | 30 | 28 | **457.9** | 1899 | – | 25.44 |

Seconds of `palladion master`, from the built package to the closed file, for five
minutes at 60 frames a second (18,000 frames), at 1080p unless it says 4K: an
NVIDIA L4, a daemon that has made the video before, 10 bits. The aims and the
library's figures are [the below-package
spec's](../../docs/doperpowers/specs/2026-12-11-below-package-design.md). At 4K the
library takes 13 s for mathematics, 20 for science, 43 for plain 3D and 61 for the film.

- **The brief explains a part of the mathematics and little of the rest.** These shots
  are silent and rarely hold still: 84% of the mathematics' frames are
  different pictures, 58% of the library's. With the library's holds they would take
  9.8 s and the science 51, if a repeated picture cost nothing.
- **Our science shots were easier than what new authors draw.** Only `rotation`
  costs what the library's do. The others draw solids or a turning globe, and
  a different picture of theirs costs 2 to 12 times as much.
- **Nothing in the library is like `cats`,** an illustrated film in depth. A
  thousand of its pictures take 25 s, of `raindrop` 1.6. It is the one shot that takes longer to make than to watch: 1.5 times its length at 1080p, 6.3 times at 4K.
- **`container_port` is made faster at 4K than at 1080p,** 35 s a video against 54.
  And `kirchhoff` leaves the GPU nearly idle. So part of these figures isn't the
  price of the pictures. What was found since stands [below](#what-was-found-since).

## What each author waits for

| Shot | Length, s | Different pictures | Five minutes of it, 1080p | 4K | Whole command, from nothing | of it script and package | After the change | of it script and package |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| *mathematics* | | | | | | | | |
| `accumulation` | 53 | 85% | 12.7 | 29.8 | 5.8 | 3.2 | 4.5 | 3.2 |
| `fourier` | 51 | 81% | 21.5 | 38.6 | 11.2 | 1.2 | 7.7 | 1.3 |
| `vector_spaces` | 57 | 85% | 8.9 | 28.1 | 3.6 | 1.8 | 2.7 | 1.8 |
| `ivt` | – | – | – | – | – | – | – | – |
| *science* | | | | | | | | |
| `orbits` | 54 | 100% | 30.8 | 77.9 | 11.3 | 3.0 | 11.7 | 3.1 |
| `kirchhoff` | 58 | 98% | 152.4 | 202.1 | 44.3 | 1.6 | 17.2 | 1.5 |
| `forces` | 56 | 100% | 45.5 | 101.6 | 40.7 | 31.7 | 42.2 | 32.5 |
| `rotation` | 49 | 83% | 11.0 | 32.6 | 4.9 | 2.6 | 4.9 | 2.6 |
| *3D with light* | | | | | | | | |
| `saddle` | 58 | 100% | 78.8 | 194.7 | 36.9 | 17.3 | 35.7 | 17.8 |
| `hub_gear` | 54 | 100% | 68.6 | 195.3 | 17.1 | 3.7 | 16.8 | 3.9 |
| `reading_room` | 56 | 100% | 182.7 | 595.4 | 128.3 | 79.9 | 81.5 | 50.4 |
| `container_port` | 57 | 100% | 283.2 | 185.7 | 113.3 | 48.7 | 107.1 | 48.8 |
| *illustrated film* | | | | | | | | |
| `cats` | 73 | 100% | 457.9 | 1899.3 | 113.0 | 1.6 | 4.1 | 1.6 |

"Whole command" is `python3 scene.py --encode`, first with nothing kept, then after the
change that its writer thought viewers would ask for. *Script and package* is what
passes before the renderer is asked for a picture. At 4K only the videos were timed.

- **Four authors wait 17 to 80 s before a picture is drawn,** and 18 to 50 after a
  small change: `forces`, `saddle`, `reading_room` and `container_port`. The last three
  compute light and shadow into meshes in their scripts, since no lamp here casts a
  shadow yet ([their notes](unseen/1/notes.md)).
- **Six of the twelve changes touched every frame,** and those videos were made anew. `cats`
  got a fifth shot, kept all it had and was finished in 4 s.
- **`ivt` has no video:** `PLOT_UNRESOLVED`, a curve not resolved at seven of its frames. Its
  author saw stills, a contact sheet and a clean check. The cause was found the same
  day: a table read exactly at one of its samples was taken to be a whole step
  wide, so a curve moved by it was cut far too finely. With the fix, which the
  forty-eighth has, it is finished but takes 15 s, 90 for five minutes: with it, the
  mathematics would stand at 32 s, not 14.

## What was found since

[What limits each shot](../../docs/doperpowers/ledgers/2026-12-23-unseen-shots-causes.md) was
taken apart within the day. Two of the causes change how this page is read, and so does what a later look at the record showed:

- **`kirchhoff` and `container_port` waited for bookkeeping.** Every formula surface of a
  frame was looked up in a list of its own. #869, in the forty-eighth, ends that: 3.4 and 8.9 s a video
  on the same machine, where they took 38 and 52.
- **And a daemon that had made `kirchhoff` was slower from then on.** `orbits` takes 5.3 s in a
  daemon of its own, 6.4 after one video of `kirchhoff`, and took 9.7 after eight of them and
  other shots; `container_port` 36 in fresh daemons and 52 in the used one. One daemon made all shots of this
  reading, so those after `kirchhoff` (`forces`, `rotation`, all 3D and `cats`) stand here for an author
  whose daemon has made such a shot. With #869 `orbits` takes 5.2 s after it.

- **The first video of a scene takes longer than these figures,** which are for one made before: five minutes of mathematics 27 s and not 14, of
  science 86, of 3D 194; the film the same. [The later page](unseen-1-48.md#the-first-time-takes-longer-and-it-is-what-one-gets) says why.

[All thirteen on the forty-eighth](unseen-1-48.md) are read since.

## Are the pictures right?

| Against the exact area | Shots, pictures | the 2D pass before | **2D pass** | pixels more than 8 codes off, in a million | finished file, luma | the same with 8 bits |
|---|---:|---:|---:|---:|---:|---:|
| mathematics, 1080p | 3, 18 | 61.9 dB | **62.6 dB** | 81 → 58 | 56.3 dB | 54.0 dB |
| science, 1080p | 2, 12 | 58.3 dB | **58.6 dB** | 323 → 310 | 54.0 dB | 53.3 dB |
| mathematics, 4K | 3, 18 | 64.2 dB | **64.6 dB** | 57 → 52 | 58.7 dB | – |
| science, 4K | 2, 12 | 60.0 dB | **60.1 dB** | 189 → 182 | 56.7 dB | – |

Six moments of each flat shot at both sizes, against [the exact
picture](renderer-quality.md), untimed.

- **They are as right as the library's.** In all 60 pictures the 2D pass has the
  smaller error of the two, and its worst pixel is 21 codes of 255 off.
- **10 bits, the default now, brings the finished file nearer to the picture:** by
  2.3 dB in the mathematics and 0.7 in the science.
- **Seven shots have 3D in them** (the four, `kirchhoff`, `forces` and the cards of `cats`), and
  3D has no exact picture. In twelve stills of each nothing looked wrong. They
  look like work one could publish, shadows computed in the script included.

## How it was read

[Record](unseen/1/reading.json), 2026-12-23: the closed head `c904f6461`, an L4 host with 16
CPUs booked for it, two later videos of one daemon for each figure. Every shot was read in
two passes, since at the end of the first another program stood on the GPU. They agree within a tenth but for
`kirchhoff` (156 and 210 s) and `reading_room` (255 and 188). Those two were read twice
more (152 and 152, 183 and 183) and stand with the second quickest of four.
The rest are from the second pass. What slowed the two wasn't found; that a daemon grew slower
with what it had made is likely a part of it.
`reading_room`'s waits are from the first pass: its script keeps the light it computed
in `/tmp`, so only there it had to compute it. Until 2026-12-23 16Z this page gave the later
64 and 52 s for them, not 128 and 82.

## Limits

- Four shots a family tell a large miss from a hit, and no more: [without one of them its figure moves by up to a factor of two](confidence.md). The
  mathematics has three, for `ivt` gave none.
- **One maker.** All thirteen are the same model with the same guide. They had the
  project's instructions too, which name speed beside picture quality.
- They are silent, and our videos are narrated. The second set has words.
- `saddle` and `forces` are lighter than their authors wanted, for their previews ran
  on processors with 12 GB of memory.
- The aim for 3D is for a renderer with shadows and motion blur. These have neither,
  so its row can't be met by them, only missed.
- In the long renders the GPU runs at its power limit (about 70 W), which a larger card
  doesn't have.

These shots join the library as development shots and close nothing again.

## Replay

```sh
tools/env python3 -B -m perf.c11.unseen score perf/c11/unseen/1   # the tables, from the record
# Anew, on a booked L4 at the tree in the record: 35 minutes at 1080p, 45 at 4K; the pictures afterwards, untimed.
tools/env cmake --build --preset release --target palladion palladiond pld-ir palladion_expr palladion_wire pld-overlay-pdl pld-exact pld-compare pld-both-passes
tools/env tools/measure --quiet-gpu python3 -u -B -m perf.c11.unseen read 1 "$NEW" --sizes 1920x1080
tools/env python3 -B -m perf.c11.unseen pictures "$NEW"
```
