# How many things of a kind fit in a frame

**Thousands of flat shapes, letters, formula surfaces or solid objects can move in every frame of a video that is made within the aims. Four curves whose
formula changes can't, nor four see-through films, nor, with motion blur, four drawings on cards.** The forty-ninth landing at 1080p on an NVIDIA L4 with 16 processors:

| | sharp: all moving | all but one standing | blurred: all moving | all but one standing |
|---|---:|---:|---:|---:|
| flat shapes | over 4,096 | over 4,096 | – | – |
| letters | over 4,096 | over 4,096 | – | – |
| curves by a formula | **under 4** | 140 | – | – |
| surfaces by a formula | 1,700 | over 2,048 | 400 | over 2,048 |
| solid objects | 3,700 | over 16,000 | **under 1,000** | 2,500 |
| labels over 3D | over 256 | over 256 | 16 | over 256 |
| suns | 8 | 8 | 8 | 8 |
| cards with a drawing | 18 | 16 | **under 4** | **under 4** |
| see-through films, two deep | **under 4** | **under 4** | **under 4** | **under 4** |
| films over one pixel | **under 1** | **under 1** | **under 1** | **under 1** |

The largest count that stays within 1.67 ms a frame, or 3.33 with the blur that finished 3D has: five minutes in 30 and in 60 s. "Over" is the largest
count tried, "under" the smallest. All of a kind move in their own ways, or all but one stand. A flat picture has no blur.

- **See-through things are the GPU's.** The first pair of films costs 2.4 ms, 2,048 of them 4; each layer more over the whole picture costs 1.6 ms, with blur 2.4.
  [See-through by number](https://github.com/SSFSKIM/Palladion/pull/953) is being built.
- **Curves are the processors':** 1.9 ms of one of them for each whose formula changes. C3's curves for the fiftieth take the unseen mathematics that waits for them from 37 to 13 s.
- **Few labels over blurred 3D cost more than many,** for up to 32 are left to the processors and 64 are not. [Taken for the fiftieth](https://github.com/SSFSKIM/Palladion/pull/930).
- **A ninth sun is refused,** and a bright panel isn't drawn yet.

A script takes a second with 6 standing curves or 39 cards, and 108 or 16 ms more for each further one. Everything else is there in under a second up to 900 of a kind.

Six of the 34 counts are others than in the first table, taken as the branch of the landing began ([its page](../../docs/doperpowers/ledgers/2026-12-24-count-ladder.md) has the causes in the code). Solid objects that stand in a
blurred picture went from 1,200 to 2,500, moving cards from 12 to 18, standing curves from 180 to 140, blurred labels from 20 to 16; the other two moved by a twelfth or less. One take a point, so a count is good to about a third.

## How it was taken

    tools/env python3 perf/workloads/counts/ladder.py --out DIR    # ten minutes of a machine to itself

Each scene holds one kind of thing and covers about the same share of the picture whatever its count, so the table says what a kind costs and nothing of a scene that mixes them.
[Every clock](counts/49.md).
