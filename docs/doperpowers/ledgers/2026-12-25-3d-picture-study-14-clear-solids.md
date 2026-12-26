# 3D picture, study 14: clear solids that bend light

An agent of Palladion-advisor's, 2026-12-25, for the [3D picture design](../specs/2026-12-24-c12-3d-picture-design.md) (row 14 of its open questions). Programs: `spikes/clear-solids` on `scratch/clear-solids`, over `C12-film-light`'s tracer.

The question: how are glass, water, gems, drops, eyes, ice and amber drawn right and fast, when a frame at the level *lit* has 3 to 5 ms on an L4 at 1080p and what this adds is stated on top? Today the engine tints what is behind such a thing and doesn't bend it, and a glTF that asks for transmission is refused.

## Verdict

**Draw them by a chain of real rays from each pixel that shows one, both ways at every face, strongest first, at most 24, and read what they end on from the view that is there already.** What the lamps send through is laid on the same view by a small fixed grid of rays from each lamp. No noise, nothing kept from one frame to the next, and one form for glass, water, gems, amber, eyes, ice and frosted panes.

Exact on the left, the form on the right, a moment sharp in the shutter's middle:

![glass of water](2026-12-25-3d-picture-study-14-clear-solids/tumbler.webp)
![gems](2026-12-25-3d-picture-study-14-clear-solids/gems.webp)
![eye and amber](2026-12-25-3d-picture-study-14-clear-solids/specimen.webp)
![lenses](2026-12-25-3d-picture-study-14-clear-solids/optics.webp)
![whisky](2026-12-25-3d-picture-study-14-clear-solids/whisky.webp)
![frosted glass](2026-12-25-3d-picture-study-14-clear-solids/frost.webp)

| | clear share of the picture | error, codes RMS / of 4 x 4 | seen in motion, whole / worst place | L4 at 1080p, ms | thrown light on top, ms |
|---|---|---|---|---|---|
| glass of water | 15.7% | 11.0 / 7.6 | 8.7 / 6.0 | **4.9** (3.9) | 0.7 |
| gems | 12.4% | 22.0 / 15.0 | 8.2 / 4.4 | **3.5** (3.2) | 0.7 |
| eye and amber | 18.4% | 11.3 / 8.7 | 8.8 / 5.8 | **2.8** (2.8) | 0.7 |
| lenses | 19.4% | 6.7 / 4.2 | 9.1 / 6.4 | **2.9** (2.8) | 0.7 |
| whisky with ice | 28.5% | 15.6 / 11.9 | 7.4 / 3.1 | **10.2** (7.9) | 0.7 |
| frosted glass | 29% | 9.5 / 8.4 | 7.9 / 4.9 | **2.9** (2.9) | 0.8 |
| the clock's rubies | | 39.0 / 27.9 | 8.9 / 4.2 | | |

*In brackets with at most 12 rays: as seen 8.5 / 4.6 in the water, 8.1 / 4.0 in the gems, 7.2 / 2.9 in the whisky, and nothing lost elsewhere.* The clock of the L4 was held at 1200 MHz, about a third slower than in use.

- **The price goes with faces, not with area.** One solid over a fifth of the picture costs 3 ms; bodies in one another that send light round and round cost 5 to 10.
- **It doesn't reach the design's bar of 9.75 at the worst place, in any scene.** To my eye it is the same thing in the same light, and in motion it holds; the whisky's sides and the floor of the glass of water stay a little grainy. What is left is detail finer than a pixel (rims, a diamond's facets, print through a strong lens): the exact picture averages thousands of ways there, the form follows one, and three at edges. Two things would bring it nearer. Four places in every pixel give 9.1 / 6.8, 8.6 / 5.6, 8.9 / 6.6 and 9.3 / 7.2 in the first four scenes, for three to four times the chains (an estimate). Exact light at every end on top gives 9.2 / 7.2, 9.3 / 7.8 and 9.7 / 9.1 in the first three: gems and amber gain most from their ends, the glass of water from more places.
- **Where it fails** is listed [below](#where-it-fails-and-what-wasnt-measured): whisky's time, thick bodies with a very dull surface, gems at a lens that blurs, coloured fire.

**The clock's rubies**, which began this: flat pink today. Above exact, below the form, eight frames; dark, clear and lit from inside, the flat jewel under the upper one too.

![the clock's rubies](2026-12-25-3d-picture-study-14-clear-solids/motion-clock.webp)

## Scenes and measure

Eight scenes made for this study, and the clock's ruby from study 12:

| scene | what is in it | share of the picture that is clear |
|---|---|---|
| `tumbler` | a thick glass of water with a straw on a patterned cloth, a drop, a ball | 15.7% |
| `gems` | a diamond, a sapphire, an emerald and a ruby, cut, on metal feet, turning between small and large lamps | 12.4% |
| `specimen` | an eye with its cornea; an insect in amber with bubbles | 18.4% |
| `optics` | a printed page under a moving magnifier, a ball, a hollow thin ball, a block, a pane, a prism | 19.4% |
| `whisky` | whisky in a cut glass, two pieces of ice, one of them frosted, bubbles | 28.5% |
| `frost` | a frosted screen before pegs, a rough green stopper, sea glass, a ball that is a little dull, an etched thin pane | 29% |
| `pond` | moving water in the sun over a floor of pebbles | nearly all |
| `turning` | the glass of water, while the camera turns past a window 30 times as bright as the room | 15% |

Each has 12 frames with 8 moments in the shutter; 8 frames are scored, at 960 x 540. **Exact** is a path tracer that knows bodies inside one another: 8,192 paths a pixel where something clear shows, followed for up to 1,024 faces (64 were too few: light goes round and round in a rim and a thick floor by total reflection, and the picture lost it). In the exact pictures below, only what is seen *through* a clear thing is exact; all else in them is the form's own view, so that nothing else is scored. The engine's picture of today, a flat tint, isn't drawn by this harness and has no row here. **Codes** are errors in steps of 255 over clear pixels, `b4` as means of 4 x 4 pixels. **Seen** is ColorVideoVDP in motion, the whole picture / its worst place of 90 pixels; 10 is no difference and the design's bar is 9.75 at the worst place.

The absorption, the lamps and all colours of these scenes are linear Rec. 709. The engine's light goes to Rec. 2020 with the 52nd, where a body's colour by channel is another one: the preset values below have to be turned once, whole, and the falloff then happens in the engine's own primaries.

## Answers

### 1. How far a ray is followed

A chain of rays that follows **both ways at every face, the strongest first**, until so many rays are spent or a way brings less than 2%. What is left over when it stops isn't dark: it gets the scene's own fill in its direction.

Error (`b4`) by the number of rays a place may spend, its ends lit exactly:

| rays at most | tumbler | gems | specimen | pond | optics |
|---|---|---|---|---|---|
| 4 | 22.7 | 25.6 | 14.0 | 2.8 | 11.1 |
| 6 | 11.5 | 17.5 | 7.9 | 2.7 | 9.8 |
| 8 | 10.3 | 14.7 | 5.5 | 2.7 | 5.1 |
| 12 | 8.5 | 12.4 | 5.4 | 2.8 | 5.4 |
| 24 | 6.0 | 10.8 | 5.1 | 2.8 | 5.5 |
| no limit | 4.7 | 7.9 | 2.9 | 2.6 | 3.9 |
| *rays really spent at 24, a mean* | 14.4 | 8.3 | 4.3 | 2.1 | 6.6 |

- **Enter and leave is enough only for a pond.** A glass of water, a gem and a lens need 8 to 12, and a gem gains up to 24.
- **One way alone, the stronger at each face, is worse at the same price:** with 8 faces 10.9, 15.3, 11.4, 3.0 and 8.9.
- **What ends the chain matters more than its length.** Black at the end of 8 rays: 42.5, 24.7, 12.7, 3.4 and 12.2. The mean light of the picture and the scene's fill in the way's direction are equal in these six (within 0.03 of a point as seen); the fill is taken, for the next reason. A last ray straight on through all faces is no better than either.
- **What the picture itself shows must not be the fill.** The camera turns past a window 30 times as bright as the room: with the picture's own mean as the end, the glass's mean error drifts from -0.9 to -2.6 codes within eight frames, because the window leaves the picture and still lights the glass. With the scene's fill it stays between -1.8 and -2.2, and the picture is seen the same (8.70 / 6.45 and 8.71 / 6.53). [Exact and form](2026-12-25-3d-picture-study-14-clear-solids/turning.webp).
- **The threshold has to stay at 2%.** At 5% and 10% the tumbler falls from 9.10 to 8.95 and 8.87, and the amber's worst place from 6.8 to 4.4 and 3.7: a lamp found by a weak way is a bright spot.

### 2. What a ray may read where it leaves

Where the chains end, by the light that they bring:

| | tumbler | gems | specimen | pond | optics |
|---|---|---|---|---|---|
| a place that the view shows | 74% | 19% | 50% | 71% | 66% |
| outside the picture | 8 to 10% | 5% | 4% | 6.5% | 16.5% |
| hidden behind something | 3 to 5% | | | | |
| sky or a lamp | 5% | 26% | 5% | 7% | 8% |

So **the one view, read where depth and thing agree, serves glass, water and lenses, and not gems**; the rest is shaded anew at the hit. Three rules came out of the pictures:

- **Read the light that arrives, not the shown colour.** The view keeps the lamps' light and the light from all round at a place, and the hit's own colour goes onto it. A glossy thing's shown colour is up to 16 codes wrong from another side.
- **What the hit mirrors of the lamps** comes from the closed form, times the share of the lamps' light that the view says arrives. A ray for it brings a quarter of a point in amber and nothing elsewhere.
- **A metal at the end is a step of the chain:** the way goes on, mirrored. Without it the gems' feet were black.

As seen, whole / worst place, with four places a pixel:

| | tumbler | gems | specimen | optics |
|---|---|---|---|---|
| every way followed, its ends exact | 9.23 / 7.20 | 9.34 / 7.82 | 9.67 / 9.09 | |
| 24 rays, read from the view | 9.05 / 6.81 | 8.62 / 5.60 | 8.91 / 6.55 | 9.27 / 7.20 |

### 3. Bodies, and bodies in one another

- A ray keeps a list of up to three bodies that it is in. **The smallest rules** (by its box): a face between two places with the same ruling body is no face at all. So ice in water, a bubble in amber and water that is modelled a little into its glass are right without a word from the author, and two bodies that touch have one face between them with the ratio of their indices, if the inner one reaches a hair into the outer. Kept sorted, the first of the list rules and nothing is searched.
- **A clear face is smooth.** The engine's least lobe width for lamps (0.002) blurs what is seen through four faces by one to two pixels, so it isn't applied to them.
- Beer's law by the length inside the ruling body gives the amber's and the whisky's depth and the ruby's dark, lit inside.

**Dull faces: frosted glass, ice, and the metal that a gem stands in.** A seventh scene, `frost`: a frosted screen with pegs close behind it and far, a rough green stopper, pebbles of sea glass, an etched thin pane, a ball that is only a little dull. A way through a dull face is still one ray, but it carries two numbers, how wide its light is gathered by now and how fast that grows. Where it ends, the view is read from a ladder of softer copies of itself, half the size each, at that width; a lamp's share of the lobe comes in closed form; what the view doesn't show is the fill. A slope of the face turns what goes through by `1 - eta` of itself and what is mirrored by twice itself.

| `frost`, codes RMS / b4 | |
|---|---|
| drawn as if polished | 21.4 / 18.7 |
| one ray a way, one width | 11.9 / 10.4 |
| the lobe as a core and a skirt (1.0 and 3.5 of its width, 60 and 40%) | 11.1 / 9.7 |
| and a dull first face gets four ways across its lobe, each followed by one of four neighbours for all | 10.5 / 9.5 |
| **and the softer copies hold what a thing shows, its mirrored light too** | 9.5 / 8.4 |

The pegs near the screen stay readable and the far ones melt away, as in the exact picture. The fourth line costs no ray more than the second: it is the sharing of weak ways again. The last one was a fault that only a picture showed: a metal has no matte colour, so in copies that hold matte light alone it is black, and so was the clock's lower jewel, which lies in a metal seat. What still differs: thick pieces with a very dull surface keep a trace of the polished inside, and are 3 to 4 codes too dark.

**A metal's own lobe widens the way too.** Followed as a mirror, the metal under a gem came out dark with single bright pixels that boil. With its width carried on, the clock's ruby loses its sparks and is dark, clear and lit from inside, and the gems' worst patch of 90 pixels falls from 27 to 19 codes.

### 4. What light does behind a clear solid

A dark shadow gives a glass away at once. Four forms of the light that lamps send through clear things, each put into the same view in the light's place, against the same light by 268 million random rays a lamp and body (RMS in codes over the whole picture; frames 5 and 6):

| | tumbler | gems | specimen | optics | whisky |
|---|---|---|---|---|---|
| nothing: the solid shades like an opaque one | 5.3 | 0.7 | 6.5 | 10.5 | 5.3 |
| straight on through, unbent, by faces' shares and the body's colour | 2.6 | 1.8 | 6.1 | 7.2 | 4.4 |
| **a fixed grid of rays from each lamp through each clear body**, 64 x 64 x 4 | 1.0 | 0.2 | 1.5 | 1.3 | 2.0 |
| the same, 32 x 32 x 4 (25,000 to 49,000 rays in all) | 1.25 | | 1.8 | 1.65 | |

- **The straight way is not honest enough.** It takes the dark core out of a ball's shadow, puts nothing where the light goes instead, and makes gems worse than an opaque shadow does.
- **The grid** is a square of cells over the disc that a body fills as the lamp sees it, and the lamp in 2 x 2 parts. Each ray follows the chain to where it ends on something that isn't clear, and its light is laid on the view as a soft patch. The patch's size and lean come from the ray's own differentials: how far its cell and its part of the lamp spread on that ground. So a bright line is sharp and a softbox's light is soft, with no noise and nothing searched. Large patches go to coarser copies of the view, about 100 pixels each. More parts of the lamp help more than more cells (1 part: 1.65 and 2.6; 4: 1.0 and 1.3; 9: 1.0 and 1.2).
- **It lies on the view, like all light that arrives.** So it shows through the glass itself, in mirrors and on the thing inside.
- **Inside a body of index n it has to be divided by n squared.** Rays that enter draw together and spread again on the way to the eye; a path cancels both, light that is laid down cancels neither. The iris behind its cornea was 1.8 times too bright without it.
- Left out: what the first face mirrors onto the table, about 0.2 codes of darkness.

*Over eight frames of motion,* the whole picture, against many random rays; codes RMS, and seen whole / worst place; the grid is the small one:

| | nothing | straight on through | the grid, 32 x 32 x 4 |
|---|---|---|---|
| tumbler | 5.2; 7.2 / 2.9 | 2.6; 7.5 / 2.4 | 1.0; 9.4 / 7.6 |
| specimen | 6.5; 8.4 / 4.3 | 6.1; 8.1 / 2.1 | 1.8; 9.4 / 8.2 |
| whisky | 5.0; 8.8 / 5.3 | 4.6; 8.5 / 5.2 | 2.2; 9.3 / 7.1 |
| gems | 0.7; 9.7 / 8.3 | 1.8; 9.3 / 7.3 | 0.3; 9.8 / 9.4 |

So without it a picture with a glass in it loses up to two points at a glance and two to five at the worst place, more than any choice inside the glass costs; gems lose little. It costs 0.65 to 0.76 ms at 1080p on the held L4 (64 x 64: 0.74 to 1.3).

From the left: many random rays, nothing, straight on through, the grid; below, eight times the difference to the first:

![thrown light, glass of water](2026-12-25-3d-picture-study-14-clear-solids/thrown-tumbler.webp)
![thrown light, eye and amber](2026-12-25-3d-picture-study-14-clear-solids/thrown-specimen.webp)
![thrown light, lenses](2026-12-25-3d-picture-study-14-clear-solids/thrown-optics.webp)

**Water in the sun** is the same thing with more cells, because the net of light on the floor is fine and the water covers the picture. Codes RMS at 960 x 540: nothing 28.6, straight on through 18.0, 128 x 128 cells 6.8, 256 x 256 4.4, 512 x 512 2.9. From the left: random rays, nothing, straight, 256 x 256 (65,000 rays, 0.75 ms on an L4 that wasn't alone):

![pond](2026-12-25-3d-picture-study-14-clear-solids/pond.webp)

### 5. The lens and the shutter

A mirrored picture is read with four numbers that say how it shifts when the eye moves over the lens. What is seen *through* a solid can be asked more directly, because most of it stands in the view: each clear pixel keeps **where its strongest way ends in the view, what share it brings, and a matrix of four numbers for how that place moves over the lens** (Igehy's differentials carried through the faces), beside the rest of its light as one colour. A place of the lens then reads the view at that place, shifted; no search for agreement is needed. In the solid's own frame a turning glass is only an eye that moves the other way, so the same matrix serves the shutter, with the way's last direction to slide the end along the thing that it meets.

Against exact pictures with lens and shutter, all by true rays to the glass's surface, whole / worst place:

| what is seen through it | tumbler | optics (the magnifier glides) | whisky | gems (they turn) | clock |
|---|---|---|---|---|---|
| as if painted on the solid | 8.26 / 5.23 | 9.18 / 7.14 | 6.97 / 2.57 | 7.61 / 3.18 | 8.99 / 4.58 |
| one record a pixel, the lens | 8.49 / 6.09 | 9.22 / 7.14 | 6.97 / 2.72 | 7.61 / 3.18 | 8.99 / 4.58 |
| and the shutter | 8.49 / 6.09 | 9.22 / 7.14 | 6.96 / 2.71 | 7.61 / 3.18 | 8.99 / 4.58 |
| every place of the lens followed by a ray of its own | 8.70 / 6.53 | 9.24 / 7.12 | 7.65 / 3.71 | 7.82 / 3.28 | 8.99 / 4.60 |

So **the four numbers serve**: they bring half of what a ray for every place of the lens would, in the glass and the lens, and nothing where the strongest way ends outside the view, as in gems, which a real lens rarely softens more than their own facets do. The shutter's part is small at these speeds. In `optics` codes fall from 5.98 to 5.44 with the lens and 5.39 with the shutter, and 5.24 is the bound.

### 6. Edges

One place at the pixel's middle; **where the eight pixels about it saw another chain of faces or another end, two more places** (3 to 8% of the picture, 12% in the whisky, under 1% in the frosted scene). The chain of faces is a number that the first pass leaves for each pixel, so this costs no ray where all is smooth.

| seen, whole / worst place | tumbler | gems | specimen | optics |
|---|---|---|---|---|
| one place | 8.66 / 6.18 | 8.13 / 3.17 | 8.76 / 5.61 | 9.17 / 7.10 |
| and four where neighbours differ | 8.81 / 6.56 | 8.22 / 3.12 | 8.83 / 5.69 | 9.20 / 7.13 |

Two places beside the middle, which is there already, are as good as four new ones and cost half. With 12 rays for each: 10.9 and 11.9 codes in the tumbler, 8.67 and 8.56 as seen.

**Calm.** How much a pixel jumps from frame to frame beyond a steady change (mean of |before - 2 now + after| over clear pixels, codes), over eight frames of motion:

| | tumbler | gems | specimen | optics | whisky | clock |
|---|---|---|---|---|---|---|
| exact | 10.3 | 25.2 | 10.6 | 9.0 | 6.4 | 24.8 |
| 24 rays, nothing shared, four places | 11.5 | 25.2 | 10.8 | 10.5 | 7.1 | 25.6 |
| **the form** | 11.3 | 23.6 | 10.8 | 10.0 | 7.3 | 23.0 |

The frames side by side, exact above, the form below. A diamond's sparks sit in the same facets in the same frames:

![gems in motion](2026-12-25-3d-picture-study-14-clear-solids/motion-gems.webp)
![glass of water in motion](2026-12-25-3d-picture-study-14-clear-solids/motion-tumbler.webp)

What it took: a lamp seen through several faces is smaller than a pixel, so one pixel finds it and the next doesn't. Where such a way is a weak one that a pixel follows for its neighbours, they copied the find, a white blob of 2 x 2 pixels. The shared ways are now gathered over 5 x 5 pixels, and a find that stands alone among several counts for less: the whisky goes from 8.2 to 7.3, the gems from 26.3 to 23.8, with no time that could be measured. Bringing the single dots that are left (none to 40 a frame, 170 in the whisky; the exact gems have 27 of their own) down to their brightest neighbour changes no score.

### 7. What an author says

*Today* (SDK on `c12/on-51st`): a surface has `color`, `opacity`, `metalness` and `roughness`. `opacity` under 1 is a coloured film, seen through straight; it keeps that meaning, for diagrams and cut-aways. A glTF with transmission, volume or index of refraction is refused as "not drawn yet", so no old word has to change its sense.

*Proposed, one word and one value:*

```python
P.Sphere(radius=1, clear=P.WATER)
stone = P.Model("cut.glb", clear=P.RUBY)
P.Mesh(..., clear=P.Clear(ior=1.77, color="#c8102e", depth=0.4, roughness=0.0, thin=False))
```

- **`ior`** says how much it bends and how much it mirrors, together.
- **`color` is what white light has become after `depth` units inside.** Without `depth` it is the body's own mean thickness, 4 times its volume over its area. So a preset looks the same in a bead and in a boulder, and a red stone is red whatever unit the scene is in. An author who wants a small piece paler than a large one of the same stuff says a depth.
- **`roughness`** is that of its surface, 0 unless it is said here or on the surface: today's default of 0.5 would frost every glass.
- **`thin`** is for a wall that is modelled as one sheet or a shell with nothing in it: a pane, a soap bubble, an empty flask as one surface. It mirrors twice and doesn't bend.
- `clear=` stands in place of `color`, `opacity` and `metalness`, and beside them it is refused.
- Bodies in one another need no word: the smaller one rules. Water in a glass is a body that reaches a hair into the glass.
- A glTF maps onto it whole: `transmission` with `volume` (attenuation colour and distance are `color` and `depth`), `ior`, `roughness`; a file with transmission and no volume is `thin`.
- *Colour:* the stated colour is turned once, whole, into the engine's light (Rec. 2020 from the 52nd), then its logarithm over the depth is taken there. Turning the finished absorption instead would be another colour.

*Presets* (index; what white becomes over its mean thickness, linear Rec. 709; roughness):

| | index | colour | roughness |
|---|---|---|---|
| `GLASS` | 1.5 | 0.96, 0.985, 0.97 | 0 |
| `WATER` | 1.333 | 0.93, 0.975, 0.985 | 0 |
| `ICE` | 1.31 | 0.88, 0.95, 0.97 | 0.22 |
| `FROSTED_GLASS` | 1.5 | 0.93, 0.97, 0.95 | 0.42 |
| `DIAMOND` | 2.42 | 0.99, 0.99, 0.98 | 0 |
| `RUBY` | 1.77 | 0.5, 0.008, 0.03 | 0 |
| `SAPPHIRE` | 1.77 | 0.015, 0.06, 0.45 | 0 |
| `EMERALD` | 1.58 | 0.02, 0.38, 0.12 | 0 |
| `AMBER` | 1.54 | 0.72, 0.26, 0.02 | 0 |
| `WHISKY` | 1.36 | 0.8, 0.4, 0.07 | 0 |

Exact and form; each preset large and small, the same colour in both:

![presets](2026-12-25-3d-picture-study-14-clear-solids/presets.webp)

Not in it: dispersion, the coloured fire of a diamond. It would take the chain once for each of three colours after the first face, and wasn't measured.

## Time

An L4 whose clock is held at 1200 MHz (its power limit doesn't let it hold more), alone, 1080p, warmed for 12 s, medians of 60, ms; the mean clock over the row was 1199 MHz. The row was taken just before the metals entered the softer copies, which adds one sum to each pixel of the view and no pass.

| | softer copies of the view | list | chains | shading what the view doesn't show | edges, all three | together | with at most 12 rays |
|---|---|---|---|---|---|---|---|
| tumbler | 0.19 | 0.09 | 2.73 | 0.55 | 1.30 | **4.85** | 3.93 |
| gems | 0.18 | 0.09 | 1.56 | 0.34 | 1.35 | **3.53** | 3.15 |
| specimen | 0.19 | 0.09 | 1.30 | 0.44 | 0.81 | **2.83** | 2.83 |
| optics | 0.19 | 0.09 | 1.51 | 0.37 | 0.71 | **2.87** | 2.84 |
| whisky | 0.19 | 0.09 | 5.79 | 1.13 | 2.95 | **10.15** | 7.87 |
| frost | 0.19 | 0.10 | 1.87 | 0.35 | 0.40 | **2.90** | 2.92 |

`list` finds the pixels; an engine has it from its tiles. The structure for rays and the view itself aren't in these sums: a lit frame has both. An L40S needs a quarter to a third of it. The first form that was timed took 9.0 in the tumbler.

What was tried to make it faster:

- **Weak ways shared by four neighbours: kept.** A way that brings less than a fifth is named by its place in the tree of ways, and only one pixel of every 2 x 2 follows it; the others take it from the nearest pixels that did. No noise and nothing lost (tumbler 8.49 against 8.48, gems 7.83 against 7.64), a fifth to a quarter off the chains. The four places at an edge share theirs in the same way.
- **A structure of the clear bodies alone** for the rays inside them: nothing (0.758 against 0.772 ms on an L40S; the gems 0.446 against 0.426), and by mask in the same structure nothing either. A ray inside a body starts beside the triangles that it can meet.
- **A body in one record** of 112 bytes in place of three reads that wait for each other, and the list of bodies kept sorted: 3 to 5%.
- Tracing every ray twice adds a fifth to a third, so at least that much is the rays themselves; reading and lighting the solids that they end on is another quarter.
- **Chains for one pixel of four** with the place in the view taken from the four about the others: the picture is the same (8.82 and 8.82), but on the L4 it is no faster than sharing (4.9 against 4.6 ms, both with 12 rays at edges and four places), so the simpler one stays.
- Threads that take the next pixel when theirs is done: slower (0.78 against 0.66 ms).
- An edge's place taken from a neighbour that shows the same face: gems worse (7.28 to 7.07).
- Ending a chain when all that is left brings little: the amber's worst place falls from 5.7 to 4.0.
- **The pixel's own cone carried along each way,** widened and gathered by each face's curvature, so that a lamp is met in part and fine print is read softer: 5 to 11% dearer; the tumbler 0.03 better, the whisky's dots down by a third, all else the same. It stays in the code as `CONE`, off.

## Where it fails, and what wasn't measured

- **Several clear bodies in one another over a large part of the picture** (the whisky): 10 ms, and the lowest score. Below the surface of the drink the sides stay grainy, and a faint lamp high in the back wall isn't found by 24 rays at all ([eight frames](2026-12-25-3d-picture-study-14-clear-solids/motion-whisky.webp)).
- **A thick body with a very dull surface** keeps a trace of its polished inside: pebbles of sea glass, the frosted cube of the presets. Frosted ice in the whisky is too dark above the surface.
- **Gems** find only a fifth of their light in the view, and a lens or a shutter that blurs doesn't soften what is seen in them.
- **A metal seen through glass in a softened way** shows what it mirrors to the camera, not to the glass: the clock's rubies are 7 codes too bright on the mean.
- **Thrown light** that a clear thing's first face mirrors onto the table is left out.
- *Not measured:* coloured fire (dispersion); the lens record's own time on an L4 (its pictures are in 5, made by the study's slower path); a shutter with fast motion; deforming water behind a lens; the pond's time on a held L4; thin walls beyond the hollow ball and the etched pane; the new sharing in the pond and `turning`, which were scored with the form before it (`turning` 8.57 / 6.21).
- *A fault of the study's own harness:* it sometimes ends with a corrupted heap after its last picture is written. An address-sanitised run found nothing; pictures and times are complete before it.

## For the build

What the engine has to have, in the study's experience; how is the builder's:

- **One loop for mirrored and bent rays.** The chain already goes on from a metal, with its lobe's width. 3d-light's mirrored rays are this loop without `clear`: the same end (the view's arriving light, its softer copies, the measured fill), the same list for what the view doesn't show.
- **The view keeps light that arrives, apart from the thing's colour,** the lamps' part apart from the round part, and beside them what the pixel shows. Clear things aren't in it. Thrown light is added to its lamps' part before anything reads it.
- **For each clear body a fill, `a + b . d` for each colour.** 3d-light's measured fill in the place of the thing serves; it must not come from the picture.
- **For each body one record of 112 bytes** in one read: its place, where its triangles are, index, absorption, lobe, the size of its box for the order of bodies in one another.
- **For lens and shutter one record a clear pixel:** where its strongest way ends in the view, its share, four numbers for how that place moves over the lens, its last direction, and the rest of the light as one colour.
- **Settings:** the most rays (12 or 24), the grid of a lamp (32 or 64; more for water), and places at edges (none, two; four everywhere for a still picture).
- **Every loop needs a fixed end** (80 turns, 32 faces of one kind here): a ray that starts on a face it can't leave is rare and takes the card with it.
