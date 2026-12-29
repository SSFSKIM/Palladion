# What the shutter's first pass costs, and what made it a third faster

**The last word is the next section** (28 December): on the views of the 3D light, where films are drawn, some of what follows it came out otherwise.

## Where films are drawn: the views of the 3D light

Measured on 28 December on the state that the 54th landing closes with (`9c480787cd`), `palladion-l4`, held at 1200 MHz, a whole frame in ms and the first pass in brackets, three rounds that agree within .2 (within 3 for the two forms that read row after row, which were measured on `c6a7743ce9`; what is built takes 17.1 and 48.6 there). All forms draw the same picture, but for the search.

| `hub_gear` 2000 | 1080p | 2160p |
|---|---|---|
| as it was: search along the old list, texels all at once | 18.7 (7.9) | 52.7 (24.3) |
| the new search alone (what lies nearest is asked first), texels row after row | 15.8 (5.3) | 61 (34) |
| the same, tiles in rows and not in blocks | 15.8 (5.3) | 65 (38) |
| **the new search, texels all at once: what is built** | **17.0 (6.6)** | **48.2 (20.8)** |
| the same with a smaller texel, without the time to pack it | 16.5 (6.0) | 47.0 (19.8) |

The other frames hardly care: `hub_gear` 1000 8.31 → 8.20 and 22.3 → 22.1, `kirchhoff` 600 1.69 → 1.61 and 4.69 → 4.44, `saddle` 600 9.84 → 9.81 and 25.5 → 25.5.

- **How the sixteen texels are asked for decides more than what they hold.** All at once: the requests wait together. Row after row the kernel needs fewer registers, so more threads run, and 1080p gains 1.3 ms; at 2160p, where a moment takes up to three wide reads, each row waits by itself for memory, and that costs 14.
- **Packed motions lose here at 2160p,** by a quarter of the pass, though they won in the shutter's own views (below). They are floats again.
- **Blocks of tiles gain next to nothing here** by themselves: they stay, since the row form is worse without them.
- **A smaller texel isn't worth it.** Both lights with a shared exponent, the cover and the nearness in 16 bytes for 24, and one texture for three: the pass gains 1.0 of 20.8 ms at 2160p, .55 of 6.6 at 1080p, and loses .5 of 2.3 on `hub_gear` 1000. To pack it in a pass of its own takes 1.7 to 1.9 ms at 2160p. Packed by those who write it, it would touch every reader and writer of a view's light for some 2 % of the heaviest frame. So the solid light's bytes aren't what the pass waits for.
- **The filter's read is dropped:** .1 ms of 59 here.
- **One view instead of two is slower** where much moves fast: 86 ms for 59.5, since what the one view doesn't show falls to the pass by places.

**Next, if this pass is to gain more:** the row form at 1080p and the other at 2160p, chosen by a pipeline's constant, is 1.3 ms of the 17 for one more kernel to compile; where the two cross isn't measured.

# As measured on 26 and 27 December

Measured on 2026-12-26 and 27 on `palladion-l4` (a Tesla L4), frames of a finished video: each is drawn from two views, and a pixel looks up what it sees at each moment of the shutter (`shaders/regions/shutter.slang`). Times are the GPU's, the core held at 1200 MHz unless a line says otherwise. Films: `perf/c11/unseen/1/{hub_gear,kirchhoff,saddle}`; `hub_gear` frame 2000 is the heaviest that we have, a wheel that turns fast under half transparent layers.

## The answer

- **The pass waited for registers.** `csGeneral` held 255 of them a thread and ran half the threads that it could. A pixel kept the tile's eight motions as floats, and the places that it had come to. Packed as they are stored, and without the list of places, the pass takes 3.4 ms for 5.4 at 1080p.
- **At 2160p it waited for memory.** The tiles were drawn in rows across the whole picture, and each reads the views as far off as things move. In blocks of 8 by 8 tiles the pass takes 10.7 ms for 12.5, and not a pixel changes.
- **Together a frame of `hub_gear` 2000 takes 37.1 ms for 44.9 at 2160p and 8.7 for 10.7 at 1080p.** Where little moves it stays as it was or gains a little: `hub_gear` 1000 at 2160p 16.5 for 17.0, `kirchhoff` 600 4.54 for 4.83, `saddle` 600 18.0 for 18.2.
- **What it spends now is reading, then searching.** Of the 3.4 ms the fifteen outer texels of each wide read take 1.75 and the search .9. By kernels: `csGlass` 1.7, `csGeneral` 1.3, all others together under .1.
- Reads through the card's filter made it 3.1 ms, and the picture nearer to 64 plain steps than with the texels one by one, not farther (below).

## What a pixel spends, by taking it away

One change each, `hub_gear` 2000 at 1080p, on the pass as it was (5.39 ms) and as it is (3.42):

| taken away | was | is |
|---|---|---|
| the wide read: one texel for sixteen | 3.16 | 1.67 |
| the search for what is seen | 3.32 | 2.49 |
| the motions kept from moment to moment | 4.09 | – |
| the search in the second view, where the first has nothing | – | 3.41 |

The times taken away don't add up to the whole: what shrinks a kernel's registers speeds up all the rest of it.

## Registers, and where the driver puts them

`VK_KHR_pipeline_executable_properties` tells the registers of a kernel, its code's size, and the shared memory. A thread can have 255; 128 let twice as many run, 80 three times.

| form | `csGeneral` | 1080p | 2160p |
|---|---|---|---|
| floats, and a list of places seen | 255 | 5.39 | 15.4 |
| packed, and the list | 128–255 | 4.33 | 14.9 |
| **packed, only the place found** | 80–128 | 3.42 | 12.5 |
| the motion found last, for the list | 64–128 | 3.02 | 11.7 |
| the motions in shared memory | – | 3.3 | 12.5 |

- The last but one is faster still, but changes 60,000 of 8.3 million values, by up to 107 codes. It was left out.
- **Fewer registers are no gain where a kernel waits for memory.** `csHidden` makes the few pixels that neither view shows. They lie far apart. Packed, it went from 3.0 to 10.3 ms at 2160p, at either clock. With fewer than about 200 registers the driver often moves up to 48 KB a group into shared memory by itself, which leaves less of the first cache. So these kernels keep the floats (`Motions`).
- Without effect on it: listing the pixels of a subgroup together; groups of 64 threads (worse). Listing a tile's pixels together gave a fifth.

## The order of the tiles

First pass, 2160p, one texel a read, so that only memory speaks: ms for a million pixels are .80 at 1080p, .76 at 1440p, .94, 1.23, 1.52 and 1.75 at 1620, 1800, 1980 and 2160p. With the tiles in blocks of

| | rows | 32 | 16 | 8 | 6 | 4 |
|---|---|---|---|---|---|---|
| frame, 2160p | 39.8 | 39.2 | 37.8 | 37.1 | 38.5 | 36.9 |

Blocks of 6 gain half as much as 4 and 8: a power of two lies as the images do in memory. At 1080p none of it matters.

## The wide read

Its sixteen texels are weighted by Catmull and Rom's cubic, and the sum is kept between the least and the most of the inner four. `hub_gear`, 1080p, against 64 plain steps:

| | first pass | rms 2000 | rms 400 | channels nearer / farther than today, 2000 |
|---|---|---|---|---|
| sixteen texels (today) | 3.38 | 2.442 | 2.687 | |
| outer ones left out where the inner four are the same (the sum is what those are) | 3.37 | – | – | – |
| the same where they differ by less than a 64th | 3.21 | – | – | – |
| outer ones through the filter, `csGeneral` | 3.29 | 2.439 | 2.685 | 20,500 / 15,900 |
| the same in glass tiles too, where the layer is one over all sixteen | 3.09 | 2.438 | 2.685 | 26,900 / 20,200 |

So no pixel needs its texels one by one, and there is nothing to choose between pixels.

## What else was tried

- **A still pixel asks for one sample where its four are the same** (602f8d0fb0): 2 % of a frame of `hub_gear` 2000, nothing elsewhere.
- **300 more operations a pixel cost nothing** that could be measured. Arithmetic isn't what these kernels wait for.
- **The rare parts in passes of their own** (the second view's search, what lies under both): the pass takes as long without them. Dropped.

## What is next

1. A pixel whose motion is one all through the shutter needs no moments: its light is an integral along a line, as `csAlong` has it for whole tiles. How many pixels of `csGeneral` and `csGlass` that are is not counted yet.
2. The pixels by places (`csPlaces`, 5.9 ms of the 37 at 2160p) and the hidden ones (3.2): they grow with the way in pixels, so faster than the picture.

## How to time a variant quickly

A build for one changed line of `shutter.slang` compiles 59 shaders. A small Vulkan layer that gives the driver other SPIR-V for a module of a given size needs only the four that these frames use, and shows the same times as a program built with them.
