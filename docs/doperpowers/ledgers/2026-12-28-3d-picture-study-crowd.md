# The 3D picture, study: what a crowd of people costs

**In short:** the time went into working out what each man does, again and again, and not into the card. With what is offered for the 55th landing, describing 43 acting people takes 22 ms a frame sharp and 47 blurred on one thread, where it took 186 and 624; the same 43 in a film with two more cameras take 71 and 121, where they took 299 and 2,338. The pictures are the same. The card has not been timed since: before, 43 people took 54 ms sharp and 107 blurred on an L4, so the bar below isn't reached, and what is left is structures for rays, light and what neighbouring frames share, not posing.

Written 27 to 29 December 2026, at the owner's pause. Where the heads stand then, all one commit each and offered for the 55th: `c12/crowd-told` (574ec48c41), `c12/hidden-in-space` (8aa0d54bb3), `c12/skin-on-card-55` (916c4785b4) and `c12/crowd-lights-55` (860a7558ee) are all in `c1/55-next`. Open of these: `pld_shapes_gpu_test` on a Mac, which the landing's gate is asked for.

**From the 55th on `men.py` does not build:** cloth is baked at the build then, and the bake refuses a man's coat, which lies in a stretched space (`BAKE_NOT_DONE_YET`, c12-landing-and-merges, 29 December; on the bake's list of what it refuses as yet, `plans/2026-12-26-p3-bake-job.md`, which comes with the 55th). So the crowd has no figure on the 55th until the coat is laid in an unstretched space or the bake takes a stretched one.

The bar: 43 acting people at 1080p60 with an open shutter under 40 ms a frame on an L4 and under 4 GB, and 200 as copies of eight.

## 1. The scenes

`perf/workloads/men/men.py` stands N people of C6's in rows and lets each act by himself: 1, 4, 12 or 43. The film is the 43 with a woman before them, whose photograph on a wall is two views of the same scene, of her alone and of her with one other, each with the other people hidden; it is C5-cinematic-3d's, and lies with the script that times both (`perf/workloads/men/film/times.sh`) on `c12/crowd-views`. All are drawn without their cloths, whose tables were taken out of the figures' cards. A person has 48,000 triangles in 14 meshes, a rig of 16,330 to 18,187 numbers, and skins of keys and joints. No two poses in a frame are the same, since everybody breathes: nothing is shared but the meshes at rest.

## 2. Where the time went

Nothing large was copied, hashed or sent. A man's whole act was worked out anew for each of his meshes and for each number that something reads off his bones, at each of the ten instants at which a blurred frame was looked at: eight for its lights, two for its picture. And his points were bent by one thread.

## 3. What each step gave

One thread, 1080p, ms to describe one more frame, sharp / blurred, the middle of three rounds. Each row stands on the ones before it; the rows were measured in pairs on the 54th's line, on different machines of one kind, so only the two numbers of a pair may be held against each other.

| | 1 man | 4 | 12 | 43 | Head |
|---|---:|---:|---:|---:|---|
| **What he does is worked out once an instant** | 4.6 → 4.2 / 29 → 23 | 17 → 15 / 115 → 88 | 46 → 39 / 159 → 99 | 186 → 135 / 624 → 348 | `c12/crowd-told`, in the 55th |
| **The lights are asked alone** (blurred) | 22 → 22 | 77 → 76 | 84 → 64 | 311 → 225 | `c12/crowd-lights-55` |
| **Keys and joints bend him on the card** | | | | 140 → 22 / 287 → 47 | `c12/skin-on-card-55` |
| **Still copies leave a frame at two moments** | | | | 20 to 22 / 39 to 44 | measured with `c5/copies-at-two`; the 55th has it by d404eedee9 |
| **All that is offered**, on the 55th's own base | | | | 118 → 24 / 320 → 40 | the three heads together |

The film with its two views went from 299 / 2,338 to 69 to 81 / 209 to 247 by the rows for bending and for still copies, and its blurred graph from 1,602 nodes to 259. With all that is offered it goes from 265 / 864 on the 55th's base to 71 / 121; the last step there is section 4's.

- **What he does, once.** A figure's row of numbers is kept for each instant, and every mesh and every number read off a bone takes it from there. A thread keeps 4 million numbers, some 240 rows.
- **Lights alone.** Eight whole descriptions stood there for the mean of the lights over the shutter. Now the steps that the lights go by run in a scene of their own. It is worth most where few things have many points: C5-water's sea with nine floating bodies 48 → 10.5 ms.
- **Bending on the card.** 1.8 MB of joints and weights go up in a blurred frame of 43 instead of 103 MB of points. On an L4 the pictures of 1 and 12 people sharp and of 1, 12 and 43 blurred, three frames each at 720p, are equal byte for byte but in one, where one value of 8.3 million is off by one code. In motion, twelve frames one after another of one man and of twelve at 1080p, sharp and blurred, and three frames of 43 on the 55th's base of 29 December, every pixel is equal. No Mac has run it yet.

## 4. Hidden things in space

A step of the description ran only where something shown needs it, but for 3D things and cards alone it ran always. The photograph of her alone so posed 44 hidden men in every frame, at eight instants. `c12/hidden-in-space` ends that for everything in space: what is hidden costs whether it shows and no more, unless something shown follows it (a hand that holds, a camera that looks from there), and lamps and cutters are asked as before. By itself on the 55th's base, with the bending still on the processor, it takes the blurred film from 805, 919 and 778 to 675, 694 and 514 in three rounds on a busy machine, and the sharp one from 248, 254 and 274 to 227, 250 and 244.

The rule that leaves hidden things out was off altogether in this film, and in every film in which something hangs on a figure's bone: a number read off a bone (`Read RigNumber`) was a read without a rule in `varies.cpp`, and one such read turns the rule off for the whole scene. It now goes by all that the rig's inputs read. Whether the rule is on in a scene, and why not, `OpenedScene::counts().presence_off` says; it is worth asking of any film in which hidden things seem to cost.

Found on the way and mended in it: light that surfaces send on is measured of the whole scene and goes on towards what is about to show, so two frames in which nothing shown moves can differ by it; they were called equal, for 2D things that are hidden before this too.

## 5. The card

1080p, an L4, the 53rd's line, shared memory between frames off, clocks not held, ms of the GPU's passes sharp / blurred. The film kept the card at low clocks, so its row looks worse than it is, and "for the frames beside it" is of the first four frames, in which all of it is made anew: over 24 steady frames of the sharp film N4 has since counted 5.8 of 89.9 ms, 6%, that are made twice. Take the shares from the table, not the sums.

| | Posing | Structures for rays | For the frames beside it | Drawing surfaces | Light and the rest | All | Card memory, two frames in flight |
|---|---:|---:|---:|---:|---:|---:|---:|
| 1 man | .1 / .3 | 1.2 / 2.1 | .9 / 1.5 | .6 / 1.0 | 4.9 / 8.7 | 7.7 / 13.6 | 2.0 / 3.9 GB |
| 4 | .1 / 1.3 | 1.6 / 9.2 | 1.2 / 6.7 | .9 / 2.6 | 7.5 / 20 | 11 / 40 | 2.1 / 4.3 |
| 12 | .3 / .9 | 3.4 / 11 | 2.3 / 6.8 | 1.8 / 4.8 | 12 / 31 | 20 / 55 | 2.2 / 4.2 |
| 43 | .9 / 3.3 | 10 / 34 | 15 / 18 | 3.8 / 8.3 | 23 / 43 | 54 / 107 | 3.4 / 5.5 |
| Film | 1.0 / 15 | 24 / 205 | 90 / 237 | 4.8 / 16 | 40 / 76 | 160 / 548 | 5.1 / 11.3 |

gpu-driven-rendering has since refitted structures from rest (`c12/n4-crowd`: forty figures in 36.9 ms at held clocks, without this scene's light), which goes at the second column.

**What one man should cost** (estimated from these unit costs, not measured): 1000 pixels high all of his 48,000 triangles; at 200 pixels he covers some 8,000, so 4,000 triangles do; at 40 pixels 500. That is a factor of 12 and of 100 on posing, structures and drawing for most of a crowd.

## 6. A wood in the wind

C5-cinematic-3d's wood w1 (some 48 birches with ferns and grass, each plant's stem and leaves bent by one wind, haze between them), 24 frames packed by the 54th's tree; frames 2 to 21 at 1080p24 with a blur of eight steps, an L4 alone, ms of the card a frame, repeats within 5%. Base is the 55th's d88adff3c8, air-blur is `c12/air-blur-54` ae964370fc. That head and those before 72e2691e62 can lose a card where a cloud or a volume lies in the air with another light or mist (C12-densities mended it there): time with 72e2691e62 or later.

| | Base | With air-blur | Peak card memory, base / air-blur |
|---|---:|---:|---:|
| Haze and wind | 2,692, again 2,577 | 634, again 633 | 15.3 / 8.4 GB |
| No haze | 611 | 609 | 8.0 / 8.1 |
| Haze, no wind | 14.8 | 14.8 | 4.6 / 4.5 |
| Haze and wind, sharp | 277 | | |
| Haze and wind, no lights | 209 | | |

- **The haze** sends the base to eight whole pictures a frame, each with its own light: some 2,020 ms. With air-blur it costs 24.
- **The wind** is all the rest: the camera stands still in every row, and without wind a frame is the one before it, shown again.
- **Of the 609 ms** without haze, the sky's light on the leaves takes 332 (`sky_light` 146, `sky_mirror` 101, `sky_now` 70, `mirror_rays` 8, `mirror_record` 7), the sun's shadows 51, drawing the leaves 198, all else 28. The leaves are drawn five times a frame: the picture 62, what lies under it 22, and for the blur the opening 36, the closing 40 and what lies under there 39.
- **Open:** what the bend itself costs (it is worked out where the leaves' points are drawn, so it is inside the 198), and what a moving camera costs a wood that holds still.

## 7. Next, in this order

The crowd's:

1. **The card's table anew** on the 55th's line with `c12/n4-crowd`, clocks held (`PALLADION_HOLD_MHZ=1200 perf/tools/hold_clocks.sh`), sharing on, from the tenth frame on. Everything after it depends on which column is left.
2. **One evaluation for a scene and its views.** `c12/crowd-views` (on the 54th's line, its commits not yet squashed, not reviewed) lets a view take a figure's row from the scene where both stand at one instant. In sharp frames it shares all of them; in blurred ones it gained nothing measurable (three rounds within 2 ms of 210), because the views looked at hidden people at eight instants, which section 4 ends. Measure it again on top of that before deciding; if the film is then under its scene and a half, drop it.
3. **Coarser bodies by size in the frame**, with the same joints and keys: gpu-driven-rendering's index lists over the same vertices serve the raster and rays; only the choice by size is missing. It is the one step that goes at posing, structures and drawing at once.
4. **200 as copies of eight.** Rigs and the meshes that they bend are refused below a Copies (`check_rigs` in `cpp/eval/src/rigs.cpp`). C5-3d-content's forms (`c5/copies-own-forms`) already lay a skinned mesh's points out by form. Eight prototypes chosen by the row (`Copies.which`) need no more than that refusal lifted where a rig's values read no row, and a test that a copied skin draws; eight forms of one prototype, each copy at an instant of its own, need the rows of a rig by form and step.
5. **The bake**: the light that surfaces send on takes 14 s for the film, since each looked-at instant bends all 611 meshes at full fineness on the processor. It should take the coarse bodies.
6. **A hang that others have seen**: gpu-driven-rendering met a card that stood still under a blurred crowd (their jobs 15523 and 15527, on the 55th's base). It never happened in these runs, whose longest pass was the blurred film's "published product" at 520 ms and which held 14.6 GB with two frames in flight.
7. Small: where two joints of a skin stand exactly half a turn apart, the card and the processor may choose the other sign.

The wood's:

1. **First one run of a few minutes that says which cure is the right one**: C5-cinematic-3d has the package `w1-54-walk` (the same tree, frames and haze, no wind, the camera gliding forward some 14 cm a second); `pld-sky-times <package> 2-21 1920 1080 8` times it by pass. Run it with `c12/air-blur-54` at 72e2691e62 or later and `w1-54` beside it, which took 634 ms with the head before the mend. If it costs nearly as much, the sky's light asked anew in every frame is the whole matter; if far less, it is what moving copies cost.
2. **The sky's light on leaves**, 332 of 609 ms. It is the same item as fur's: many small moving things whose light is worked out anew each frame. One cure should serve both.
3. **Leaves drawn five times for the blur**: the opening, the closing and what lies under take 137 of the 198 ms of drawing.

What a crowd's heads change in a film without figures: nothing in its pictures, but for the frames that section 4 names as wrongly called equal. Thirty films without figures took 1.03 of the time before in sharp frames and .98 in blurred ones with `c12/hidden-in-space`, one pair each, which is this machine's noise.
