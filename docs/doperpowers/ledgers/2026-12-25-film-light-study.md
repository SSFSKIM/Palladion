# What the highest level of light costs on one L4

Study 11 of [the 3D picture's design](../specs/2026-12-24-c12-3d-picture-design.md), by C12-film-light, 2026-12-24 and 25. The question: at 1080p60, for a film of five minutes (18,000 frames), what does a picture cost that a viewer cannot tell from the converged one, in motion? The code is a program of its own, `spikes/film-light/` on `scratch/film-light`; nothing of it is in the engine.

**In short**

- **A lit room, matte with some polished metal: 46 minutes on one L4** (155 ms a frame), at 9.62 of 10 for the whole picture and 8.97 at its worst place. Plain path tracing would take eight hours and be worse.
- **The way there is to keep light in the scene.** Matte light is found once for a stretch of frames in cells on the surfaces, seen from there by a view every 32nd frame, and read by every frame at the place of its thing. What is mirrored is found once a frame and shared with the frames within four.
- **A cheaper form of the same, as the engine is to build it, comes within 0.35 for the whole picture** (9.27 / 8.71), if its mirrored rays also use the frames about them (3 ms). Without that it falls to 8.90 / 7.82.
- **Things that move cost 60 to 75 ms a frame more**, by asking again only where the light changes unevenly.
- **Polished things facing each other are another matter.** On the clock shot (brass, steel, a clear ruby, an open lens) no reuse tried gets under hundreds of samples a pixel; with Intel's denoiser 64 samples reach 8.1 / 6.3 in 10 hours for five minutes, and 256 reach 8.9 / 7.5 in 39.

## How it was judged

ColorVideoVDP as in [the stretch test](../../../perf/c11/stretch.md), in motion, whole picture and the worst place of 90 by 90 pixels; the design's bar is 9.75 at the worst place. "Codes" are steps of 255, RMS; `dark` means places under 40, averaged over blocks of 4 by 4. References are drawn by the study's own path tracer (all bounces, no fill), 12 frames for the rooms, 8 for the clock. That tracer was checked against Blender's Cycles on the clock: every material within 2 %, the picture within 0.2 %.

The rule of averaging is the design's of 24 December: light is averaged over shutter and lens at each of a pixel's places, each place is given the look, then the pixel is their mean.

Times on the L4 are taken alone on the card (`palladion-l4`, under the lock, `perf/tools/mark.sh --guard`); clock and power beside each.

## Rays on the L4

1080p, one sample a pixel, `VK_KHR_ray_query` from compute (clock and power not sampled in this row):

| ms | classroom | diorama | ripple |
|---|---:|---:|---:|
| a scattered ray and the surface it meets | 0.98 | 0.68 | 0.29 |
| one bounce and a lamp's ray from there | 1.39 | 0.96 | 0.34 |
| a whole path, up to 8 surfaces | 6.6 | 2.9 | 0.88 |

An L4 does a third of an L40S's work in these programs (2.7 to 3.0 times slower, at 66 to 72 W). Ray-tracing pipelines with reordering were not measured.

## The rooms

`examples/classroom` at dusk (sun a twelfth, bluer; a weak sky): dark, where blotches show most. 1080p, 32 frames, everything a frame needs counted in, its share of views and cells too. Scores at 960x540 by the new rule, but for those marked *, which are at 1080p by the old one.

| Form | ms a frame, L4 | Five minutes | Clock, power | Whole / worst |
|---|---:|---:|---|---|
| **Kept light**, views of 512 samples, 16 samples a pixel | 154.6 | 46 min | 1,530 MHz, 72.0 W | 9.62 / 8.97 |
| the same, 64 samples a pixel, mirrored light finer | 293.8 | 88 min | the same | 9.72 / 9.09 |
| the same, 64 samples a pixel | not timed | | | 9.71 / 9.25 |
| views of 64 samples, 16 samples a pixel | 99.5 | 30 min | the same | about 9.4 / 7.1 * |
| **The engine's form**, put together from the study's parts, with frames about it for what is mirrored | 66.7 | 20 min | 1,785 MHz, 54.8 W | 9.27 / 8.71 |
| the same, nothing from other frames | 70.9 | 21 min | the same | 8.90 / 7.82 |
| One frame alone, no neighbours | 2,140 | | 1,545 MHz, 66.6 W | 9.48 / 8.13 |
| Plain samples, 256 a pixel, the rest of the light kept | about 1,700 (from the L40S) | 8.5 h | | 9.31 / 7.09 * |

The engine's form here is the study's own kernels, which were not made fast: an upper bound. It is: views of 256 samples at half size; two shadow and two mirrored rays a pixel, up to 16 more where an error would show; four mirrored steps, ended by the light kept there; 8 places a pixel.

**Where the 155 ms go:** views 59 (1.88 s each, one every 32nd frame), mirrored light 60 (7 for the first two rays, 45 for up to 126 more where an error would show, 8 for joining and filtering), the picture's own samples 21, cells 6.5, the rest 8.

**What still shows at its worst places:** grain in the soft edges of the sun's patches, and thin bright lines along round steel legs, one or two codes, where a mirrored light found at the pixel's middle is read a fraction of a pixel aside. No blotches, no dark corners.

**What shows in the cheap form without neighbours:** single bright points on the steel legs and under the desks that jump from frame to frame. Ragged edges of the sun's patches are a third of the rest. The matte light shows no difference.

### How the light is kept

1. **Cells** on the surfaces that rays meet, by place and side, 10 cm in this room, 372,000 of them, each holding the light that arrives from all round but the lamps'. Filled in rounds of 16, 64 and 256 rays, whose ends are lit by the lamps there and by the cells of the round before, so each round adds a bounce. 205 ms once a shot on the L4. A ray that ends within two cells looks on instead, or corners fill with a cell's mean.
2. **Views** at every 32nd frame, for each pixel: one ray and one lamp's ray a sample, ended by a cell. Then the frame halfway between two views, the quarters, and so on, each only for places that no view shows (1.3 % of the picture, then under 1 %).
3. **Each frame** takes, for the place that a sample meets, the last view at or before it and the first at or after it that show the place, by nearness in time. A thing carries its light along, since places are found on the thing.
4. **What is mirrored** is found in each frame for the pixels' middles, at one instant through the middle of the lens, joined with the frames 1 and 3 to each side as far as the lobe looks the same way, filtered within the lobe. Surfaces with a GGX width under 0.02 are asked by each sample itself.
5. **The picture's samples** (over the pixel, the lens and the shutter) see, ask one lamp ray each for the edges of shadows, and look the rest up.

*Memory:* 9 MB would do for this room's cells (the spike takes 256, built for trying); a view is 40 to 48 bytes a pixel, 100 MB at 1080p, two whole ones at a time.

*Compared at 480x270, blotches in dark places:* views gathered from cells every 32nd frame with 64 samples 0.83 codes; each frame asking the cells by itself, 32 samples and a filter but no window in time, 1.12, at sixteen times the work. A window over 27 frames of plain paths costs 10 to 20 times the views' price for the same.

### Things that move

A lectern slides through the room. Scores at 480x270 and 960x540.

| | 1.2 m/s (480x270) | 6 m/s (960x540) | ms a frame, L4, 1080p (1,545 MHz, 66.6 W) |
|---|---|---|---:|
| a view every 32nd frame, nothing asked again | 9.46 / 9.13 | 8.97 / 5.30 | 155 |
| asked again where the light goes unevenly | 9.44 / 9.12 | **9.52 / 9.05** | 214 to 229 |
| a view every 4th frame | 9.49 / 9.11 | – | |

- Every 4th frame the cells are lit again by 64 rays that go the same ways each time, and only the difference to the first time is added. So the difference is exactly zero where nothing changed.
- A pixel asks the cells about its place whether light goes evenly between the two views it is read from. Where it is off by over a code, the views' light is mended by 16 to 32 paired samples: light now less light at the views' times, by the same random numbers. The difference is quiet, so 32 samples do what 512 do from nothing. Pixels read from unlike pairs of views must not be filtered together, and mended places come before those lit anew, or light that is over leaks back in.
- The share of the picture that is asked again, at one code: 61 % at every 16th frame, 50 % at every 8th, 27 % at every 4th (6 m/s); 55, 45 and 24 % (1.2 m/s). A thing a metre high in a dim room changes half of it by a code.
- The part lit falsely in time is what lies beside a patch of sun that appears within four frames: 5 codes for a frame or two at 6 m/s, not seen by the judge.

## The clock

C5's shot of a movement in a wooden box: everything metal but the box and the rubies, 14 lamps, the lens open. 960x540, frames 96 to 103; samples are whole paths with the light kept at matte places. Reference: 16,384 paths and the denoiser; 4,096 and the denoiser score 9.73 / 9.32 against it, so differences under 0.3 are noise.

| Samples a pixel | Alone | With the denoiser | L40S, ms |
|---|---|---|---:|
| 16 | 4.67 / 0.83 | 7.3 to 7.5 / 5.0 | 94 |
| 64 | – | 8.14 to 8.27 / 6.3 to 6.5 | 325 to 380 |
| 256 | – | 8.87 / 7.52 | 1,500 |
| 4,096 (paths) | 7.25 / 4.99 | 9.73 / 9.32 | 11,000 |

**L4, 1080p** (1,590 MHz, 71.7 W; the denoiser's 39 to 112 ms and about 90 ms for the views of matte light come on top):

| | ms a frame | Five minutes at 60 a second |
|---|---:|---:|
| 16 samples | 517 | 2.6 h |
| 64 samples, the mirrored chain ended after two steps | 690 | 3.5 h |
| 64 samples | 1,936 | 9.7 h |
| 256 samples | 7,748 | 39 h |

- *What the denoiser does:* a single frame of 16 samples looks finished. In motion it boils: small mirrored shapes and out-of-focus highlights change their form from frame to frame. Highlights that should be clean discs are smeared at 16 and at 64 samples.
- *Not the lens:* with the lens closed the scores are the same (16: 7.13 / 4.54, 64: 8.14 / 6.58, 256: 8.86 / 7.83). It is the chain of polished things that is hard.
- *How far the mirrored chain is followed* (64 samples, denoiser): one step 5.12 / 0.61, two 7.14 / 3.47, four 8.05 / 6.04, to its end 8.14 / 6.28. The light kept at the last thing met stands for what it mirrors. Two steps cost a third of the whole chain, four about 60 %. In a still picture two steps look right but for a dark collar.
- *Tried and of little or no use here:*
  - the frames 1 to 4 to each side laid on the picture before the denoiser, by the way each place moves or the way its mirrored image does, as far as both pictures agree: 7.49 / 5.04 to 7.54 / 5.43. Looser agreement leaves trails. Interpolating the noisy light between pixels makes it worse (6.7 / 1.8), since the denoiser then takes the mixed noise for a drawing: read the nearest pixel;
  - more samples where the error is largest: noise is even over this picture, and stopping early makes the dark parts 1 to 3 codes darker;
  - not asking lamps of narrow metal: a third faster, noisier by as much;
  - widening each lobe by the one before it, against bright points: 13 codes off in one corner. Without a denoiser it is needed in a room (0.05 after a matte surface costs 0.14 codes, 0.1 already 0.3).

**The denoiser** (Open Image Denoise 2.5, as Blender ships it): on the L4 at 1080p 39 ms for the picture and 112 with the colours and normals it is told cleaned first; its faster setting 13 and 48 ms; 4K four times that (1,100 to 2,000 MHz, 45 to 70 W). The same input gives the same bytes on the same card. It can read memory that Vulkan owns (it states file descriptors as external memory; not tried). In the dusk room it lets a cheaper mirrored part do (9.57 / 8.77) and adds little to the full form (9.69 / 9.26).

## What it means

1. **The engine's coming form is close to the film's level in rooms.** So the film level's work belongs to what that form cannot draw: polished things facing each other, clear things, sharp light thrown by them.
2. **For those there is no cheap picture yet.** The next thing to try is light kept by *direction* on polished surfaces, so that a chain ends at its second step without the noise of the rest; it can save a factor of three or so, by the step table above, not a hundred.
3. **A denoiser belongs to the still preview and to the film level,** not to the level that every film uses.
4. **The guessed fill was the largest error of the engine's own pictures** (3d-light found it beside these references: twice too strong by day). The exact pictures of the four lit examples are kept for that.

## Taken from others

Cells by hashed place: spatial hash caches (Binder and others 2018; SHaRC; ORCA, 2026). Two-sided windows: every studio denoiser. Evenly spread points in Z order (Ahmed and Wonka 2020; Burley 2020). Visible normals by a cap (Dupuy and Benyoub 2023). Paired samples: gradient-domain and control-variate rendering. Not tried: ReSTIR's reuse between neighbours, path guiding beyond half the samples by direction (no gain in the room), learned denoisers over several frames.

## Not measured

Pipelines with reordering against ray queries. Water and shafts of light. The coat on the clock's box. Labels over a denoised frame. The clock in the engine's own form. Sharp light from polished things: the kept form smooths a steel leg's streak on the floor by about a code. A shot longer than 48 frames.
