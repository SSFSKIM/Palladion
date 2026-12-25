# What the highest level of light costs on one L4

Study 11 of [the 3D picture's design](../specs/2026-12-24-c12-3d-picture-design.md), by C12-film-light, 2026-12-24 and 25. The question: at 1080p60, for a film of five minutes (18,000 frames), what does a picture cost that a viewer cannot tell from the converged one, in motion? The code is a program of its own, `spikes/film-light/` on `scratch/film-light`; nothing of it is in the engine.

**In short**

- **A lit room, matte with some polished metal: 46 minutes on one L4** (155 ms a frame), at 9.62 of 10 for the whole picture and 8.97 at its worst place. Plain path tracing would take eight hours and be worse.
- **The way there is to keep light in the scene.** Matte light is found once for a stretch of frames in cells on the surfaces, seen from there by a view every 32nd frame, and read by every frame at the place of its thing. What is mirrored is found once a frame and shared with the frames within four.
- **A cheaper form of the same, as the engine is to build it, comes within 0.35 for the whole picture** (9.27 / 8.71), if its mirrored rays also use the frames about them (3 ms). Without that it falls to 8.90 / 7.82.
- **Things that move cost 60 to 75 ms a frame more**, by asking again only where the light changes unevenly.
- **Polished and brushed things: a third of a second a frame.** One sharp view, four mirrored rays a pixel whose lamps are in closed form, and Intel's denoiser: 1.7 hours for five minutes of the clock (brass and steel facing each other, 14 lamps, an open lens) at 7.86 / 4.85, one hour for a kitchen of satin and chrome at 9.12 / 7.94. Whole paths took 9.7 hours for 8.1 to 8.3 / 6.3 to 6.5 on the clock.
- **What made that possible was mending three faults in how few rays are used,** each worth more than any form tried: see [below](#three-faults-of-few-rays). Rays pooled among neighbours, light kept by direction and neighbouring frames were all tried and are out.
- **In the kitchen the rest isn't light any more:** exact light in the same single view reaches 9.30 / 7.74. What is missing there are the lamps' images on chrome, thinner than a pixel and averaged before the look. Kept [for each quarter of a pixel](#the-lamps-images-by-quarters-of-a-pixel) they give 0.6 at the worst place and cost no time.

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

## Polished and brushed things

Two scenes. *The clock:* C5's shot of a movement in a wooden box, everything metal but the box and the rubies, 14 lamps, the lens open; frames 96 to 103. *The kitchen:* made for this, satin metal (GGX's alpha .14 to .2), chrome that bends, tiles, a varnished board, a strip lamp under a shelf; 8 frames of 16, a ball rolls by. References: 16,384 whole paths and the denoiser; for the clock 4,096 and the denoiser score 9.73 / 9.32 against that, for the kitchen 9.96 / 9.86, so on the clock differences under 0.3 are noise.

### The form

1. **One sharp view a frame,** in the middle of the shutter and of the lens: light and depth, what is mirrored apart with where it stands, and what lies behind an edge. The picture is read from it through the lens and the shutter as C12-lens-3d's study does it (`spikes/3d-lens` on `scratch/3d-lens`); only what the view doesn't show is followed by paths.
2. **At the pixel all lamps are in closed form,** matte and mirrored; by chance is only whether something stands before them.
3. **So many rays a pixel along the lobe.** At each thing they meet every lamp is estimated without a ray (light x solid angle x the lobe's value towards its nearest point), one is taken by that, and its closed form over its chance goes with one shadow ray. What is matte there ends the ray at the light kept in cells; what is mirrored goes on, four things at most.
4. **The denoiser** on three pictures of the view: what is mirrored, the rest, what lies behind. It is told the view's own clean colours and normals.

No other frame is read but for the matte light's key views.

### What it costs

Whole / worst place, in motion, 960x540. Milliseconds: one L4 alone, 1080p, 1,590 MHz, 71.6 W, everything counted but the lens and the denoiser.

| Rays a pixel | Clock | ms | Kitchen | ms |
|---|---|---:|---|---:|
| 1 | 7.22 / 3.47 | 144 | 8.87 / 7.27 | 68 |
| 2 | 7.44 / 3.71 * | 169 | 8.86 / 7.20 * | 73 |
| 4 | 7.86 / 4.85 | 213 | 9.03 / 7.30 | 84 |
| 4, lamps' images by quarters | 7.86 / 4.85 | the same | **9.12 / 7.94** | the same |
| 16 | 8.27 / 5.55 | 480 | 9.10 / 7.43 | 150 |
| 64 | 8.52 / 6.09 | about 1,500 | 9.12 / 7.52 | 427 |
| exact light in the same view | 8.95 / 7.83 | | 9.30 / 7.74 | |

\* before the last of the three faults was mended whole, which moved the rows beside it by 0.03 to 0.1.

- **The denoiser on top:** 117 ms, or 39 ms at its fast setting. That costs 0.15 on the clock with four rays and 0.02 in the kitchen; its middle setting costs nothing seen.
- **Where the time goes:** a ray a pixel 22 ms (clock) and 5 ms (kitchen); the lamps at the pixel 30 and 16 ms at eight places, a third of that at two, which the clock doesn't notice and the kitchen pays with 0.16 / 0.37; a look by 64 rays at each pixel's edges 38 and 21 ms, which an engine with a view of its own doesn't need; the view 27 and 8 ms; the rest is matte light.
- **Before the first frame:** cells and two key views, 2.1 s for a shot of the clock, 0.13 s for the kitchen. A single still needs that and one frame. A new lamp or material makes them anew, a new camera only the key views.
- **Presets, proposed:** *draft* 1 ray and the fast denoiser, *finished* 4 rays, *highest* 16.

| Five minutes at 60 a second | Clock | Kitchen |
|---|---:|---:|
| 1 ray, fast denoiser | 55 min | 32 min |
| 4 rays | 1.7 h | 60 min |
| 16 rays | 3.0 h | 80 min |

### The lamps' images by quarters of a pixel

The look is given to each part of a pixel before their mean, so a white line a third of a pixel wide on dark chrome stays a white line. The one view keeps a pixel's mean, and there the line has become grey before the look. Four whole views would mend that, at four times the price of the denoiser. The lamps' part of what is mirrored is in closed form and has no noise, so it alone can be kept for each quarter: the eight places at which it is worked out lie two in each quarter as it is. The picture's rays take the pixel's denoised mean, less the lamps' mean, plus the lamps' part of the quarter they look at. All else stays one mean for the four, so nothing noisy gets the look by itself.

| 960x540, whole / worst | Kitchen | Clock | `ripple` | `classroom` | `diorama` |
|---|---|---|---|---|---|
| four rays | 9.03 / 7.30 | 7.86 / 4.85 | 8.83 / 6.82 | 8.79 / 7.32 | 9.32 / 8.48 |
| the same, lamps by quarters | **9.12 / 7.94** | 7.86 / 4.85 | 8.83 / 6.82 | 8.80 / 7.33 | 9.33 / 8.48 |
| exact light, one view | 9.30 / 7.74 | 8.95 / 7.83 | 8.81 / 6.94 | | 9.46 / 8.54 |
| exact light, lamps by quarters | 9.43 / 8.63 | not known (1,024 paths were too few) | | | |
| exact light, a view of twice the size | 9.69 / 8.74 | 8.80 / 7.41 | 9.10 / 7.02 | | |

- **It helps where chrome shows lamps, and nowhere does it harm.** It costs four more pictures of 16 bytes a pixel in the spike (they would pack into 16 in all) and no time that could be told apart on an L40S.
- 32 places for the lamps' closed form instead of 8 give nothing more (9.13 / 7.80), and leading the lamps' part round the denoiser gives less (9.03 / 7.82).
- **What a whole view of twice the size still has over it** (0.26 over the whole kitchen, 0.3 on `ripple`) was not looked into: other thin bright things than the lamps' first images.
- One ray at each of four places with a view and a denoiser of twice the size: 9.04 / 6.79 in the kitchen and 7.77 / 4.71 on the clock, no better than four rays in one view, and the denoiser costs four times as much.

### Scenes made by others

The settings above, not touched. `classroom` at dusk (one low sun, thin steel legs) and `diorama` (a sunlit slice of land with sea, sand and glassy water) are examples of the repository; 8 frames each, 4,096 paths and the denoiser as reference.

| Rays a pixel | `classroom` at dusk | `diorama` |
|---|---|---|
| 1 | 8.44 / 6.81 | 9.31 / 8.48 |
| 4 | 8.79 / 7.32 | 9.32 / 8.48 |
| 16 | 9.03 / 7.47 | 9.33 / 8.50 |
| exact light in the same view | not known (1,024 paths were too few) | 9.46 / 8.54 |
| 16 whole paths a pixel, denoiser | 9.22 / 7.99 | 9.27 / 7.58 |

In `classroom` the form with light kept for what is mirrored too ([above](#the-rooms)) is better and costs less. `diorama` found a fault in how the view was read: a thing that lets a share of the light through and what lies behind it are one picture there and have to be read as one.

### Three faults of few rays

All three are wrong *on the mean*, so more frames or a better denoiser don't cure them. They were in every earlier row of few rays of this study, and probably lie near anyone who builds the same.

1. **One fixed point of a lamp for its shadow** (the one nearest to the mirrored direction) when no ray of the lobe met it. Gilt metal got 0.90 of its mirrored light, walnut varnish 0.77. *Rule:* a point by chance, by what it brings.
2. **A pixel's own rays weighed by the lobe at the pixel's middle.** They start all over it; on a tap or a screw's head the lobe is narrower than the pixel's own spread of normals, and most counted for nothing. With one ray chrome was near black. *Rule:* own rays count whole; only a neighbour's ray is weighed by density here over density there. Clock, four rays: 6.97 / 3.63 to 7.50 / 4.60; kitchen, one ray: 8.18 / 4.41 to 8.64 / 6.60.
3. **A half hidden lamp counted by its area** and not by what each part of it brings (a long lamp's near end against its far one, or the part that a lobe looks at). It left 5 to 10 codes in shadows on stone and varnish at any number of rays. *Rule:* matte, the point is taken by cosine x cosine / distance²; mirrored, each ray and each point is weighed by (lobe's value x cosine) / (rays x lobe's density + points x lamp's density), and the share that arrives is the sum over what arrives by the sum over all. Kitchen, one ray: 8.67 / 7.16 to 8.87 / 7.27.

What is still off: walnut's varnish gets 0.92 to 0.94 of its mirrored light on the clock (the mean by 16 rays), not explained; paint in the kitchen 1.06.

### Tried, and out

- **Rays of neighbouring pixels pooled before the denoiser.** Clock, four rays, 3 by 3 pixels: 6.35 / 2.45 against 7.50 / 4.60; kitchen, one ray: 6.60 / 2.46 against 8.64 / 6.60. Pooled noise is smooth, and a trained denoiser takes it for a drawing. Pooling is for a filter of one's own; the two don't go together. Without the denoiser, 16 rays score 8.05 / 5.57 in the kitchen and four pooled ones 7.60 / 4.70.
- **Light kept by place and direction,** coarse to fine. Its entries grow as 1 / width⁴, so on narrow lobes it never pays (0.5 to 2.7 million new entries of 64 rays a frame on the clock). On satin, where it might have, 8.58 / 6.58 against 8.69 / 6.77 by four plain rays, still with 0.15 to 0.65 million new entries a frame.
- **Frames about it laid on the view,** mirrored light by its own motion. With exact light, a frame one away is off by 2.5 codes over 4 by 4 pixels, one four away by 4.0, as much as the denoiser's own error at 16 rays. The matrix that says where a mirrored thing stands, taken as a mean over the lobe through the whole chain (the lens study's), makes that 2.47 instead of 2.55. One frame to each side gives +0.15 / +0.5, more nothing. Out for simplicity: any frame stands alone, and an edit is one frame.
- **A guide** that picks each ray of a lobe among eight by the light kept: 7.14 / 4.53 to 7.42 / 5.20 at 4.8 times the time.
- **Widening lamps in what is met by the ray's cone** (against bright points): a quarter of the cone gives +0.3 on the clock with four rays and is in the form; all of it smears streaks on turned steel.
- **A shorter chain** (clock, four rays): one thing 5.50 / 0.51, two 7.16 / 2.96, four 7.54 / 4.53, to its end 7.50 / 4.60. In the kitchen one does nearly as well (8.66 / 6.69 against 8.76 / 7.04).
- **What flickers by itself** ([C11's number](../../../perf/c11/stretch.md)) stayed within 0.4 of the score in every row here, since the camera moves and every error with it. It tells forms apart only where the camera rests.

### Whole paths, for comparison

Every sample a path of its own through lens and shutter, the light kept at matte places. Clock:

| Samples a pixel | Plain, denoiser | Lamps in closed form, denoiser | L4, 1080p, ms (1,590 MHz, 71.7 W) |
|---|---|---|---:|
| 4 | – | 6.62 / 3.12 | 138 |
| 16 | 7.3 to 7.5 / 5.0 | 7.61 / 4.96 | 517; 554 in closed form |
| 64 | 8.14 to 8.27 / 6.3 to 6.5 | – | 1,936 |
| 256 | 8.87 / 7.52 | – | 7,748 |
| 4,096 (paths) | 9.73 / 9.32 | – | – |

They need no view and no reading, and in the kitchen 16 of them score 9.19 / 7.00, better on the whole than any row of the form: what they lose is its worst place. The denoiser is dearer there, since each pixel's four places are developed apart (four times its time).

**The denoiser** (Open Image Denoise 2.5, as Blender ships it): on the L4 at 1080p 39 ms for the picture and 112 with the colours and normals it is told cleaned first; its faster setting 13 and 48 ms; 4K four times that (1,100 to 2,000 MHz, 45 to 70 W). The same input gives the same bytes on the same card. It can read memory that Vulkan owns (it states file descriptors as external memory; not tried). In the dusk room it lets a cheaper mirrored part do (9.57 / 8.77) and adds little to the full form (9.69 / 9.26).

## What it means

1. **The engine's coming form is close to the film's level in rooms.** So the film level's work belongs to what that form cannot draw: polished things facing each other, clear things, sharp light thrown by them.
2. **For those a third of a second a frame is enough now,** with rays that hold no memory. Nothing kept between frames or pixels was worth its cost beside a denoiser.
3. **A denoiser belongs to the still preview and to the film level,** not to the level that every film uses. The level below pools its rays and filters them itself.
4. **The guessed fill was the largest error of the engine's own pictures** (3d-light found it beside these references: twice too strong by day). The exact pictures of the four lit examples are kept for that.

## Taken from others

Cells by hashed place: spatial hash caches (Binder and others 2018; SHaRC; ORCA, 2026). Two-sided windows: every studio denoiser. Evenly spread points in Z order (Ahmed and Wonka 2020; Burley 2020). Visible normals by a cap (Dupuy and Benyoub 2023). Paired samples: gradient-domain and control-variate rendering. A lamp's closed form times the share that arrives: Heitz, Hill and McGuire 2018. One lamp of many by an estimate, a point of it out of a few by what it brings: resampled importance sampling (Talbot 2005; ReSTIR 2020). Two ways of finding a lamp weighed together: Veach 1995. Not tried: ReSTIR's reuse between neighbours, learned denoisers over several frames.

## Not measured

Pipelines with reordering against ray queries. Water and shafts of light. The coat on the clock's box. Labels over a denoised frame. Rough coats over the clock's varnish. Sharp light from polished things: the kept form smooths a steel leg's streak on the floor by about a code. A shot longer than 48 frames.
