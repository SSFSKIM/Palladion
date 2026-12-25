# 3D picture, study 14: clear solids that bend light

An agent of Palladion-advisor's, 2026-12-25, for the [3D picture design](../specs/2026-12-24-c12-3d-picture-design.md) (row 14 of its open questions). Programs: `spikes/clear-solids` on `scratch/clear-solids`, over `C12-film-light`'s tracer.

The question: how are glass, water, gems, drops, eyes, ice and amber drawn right and fast, when a frame at the level *lit* has 3 to 5 ms on an L4 at 1080p and what this adds is stated on top? Today the engine tints what is behind such a thing and doesn't bend it, and a glTF that asks for transmission is refused.

## Scenes and measure

Six scenes made for this study, and the clock's ruby from study 12:

| scene | what is in it | share of the picture that is clear |
|---|---|---|
| `tumbler` | a thick glass of water with a straw on a patterned cloth, a drop, a ball | 15.7% |
| `gems` | a diamond, a sapphire, an emerald and a ruby, cut, on metal feet, turning between small and large lamps | 12.4% |
| `specimen` | an eye with its cornea; an insect in amber with bubbles | 18.4% |
| `optics` | a printed page under a moving magnifier, a ball, a hollow thin ball, a block, a pane, a prism | 19.4% |
| `whisky` | whisky in a cut glass, two pieces of ice, one of them frosted, bubbles | not measured |
| `pond` | moving water in the sun over a floor of pebbles | nearly all |

Each has 12 frames with 8 moments in the shutter; 8 frames are scored, at 960 x 540. **Exact** is a path tracer that knows bodies inside one another: 8,192 paths a pixel where something clear shows, followed for up to 1,024 faces (64 were too few: light goes round and round in a rim and a thick floor by total reflection, and the picture lost it). **Codes** are errors in steps of 255 over clear pixels, `b4` as means of 4 x 4 pixels. **Seen** is ColorVideoVDP in motion, the whole picture / its worst place of 90 pixels; 10 is no difference and the design's bar is 9.75 at the worst place.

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
- **What ends the chain matters more than its length.** Black at the end of 8 rays: 42.5, 24.7, 12.7, 3.4 and 12.2. The mean light of the picture and the scene's fill in the way's direction are equal in these six (within 0.03 of a point as seen); the fill is taken, because it doesn't change when the camera turns to a window. A last ray straight on through all faces is no better than either.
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

One place at the pixel's middle; **where the eight pixels about it saw another chain of faces or another end, four places** (1.5 to 5% of the picture). The chain of faces is a number that the first pass leaves for each pixel, so this costs no ray where all is smooth.

| one place / and four where neighbours differ | tumbler | gems | specimen | optics |
|---|---|---|---|---|
| seen | 8.66 / 6.18, 8.81 / 6.56 | 8.13 / 3.17, 8.22 / 3.12 | 8.76 / 5.61, 8.83 / 5.69 | 9.17 / 7.10, 9.20 / 7.13 |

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

Not in it: dispersion, the coloured fire of a diamond. It would take the chain once for each of three colours after the first face, and wasn't measured.

## Time

An L4 whose clock is held at 1200 MHz (its power limit doesn't let it hold more), alone, 1080p, warmed for 12 s, medians of 50, ms. `list` is what the study needs to find the pixels; an engine has it from its tiles.

*The form as it stands (12 rays for a place at an edge, weak ways shared):*

| | share of the picture | list | chains | shading | places at edges, all | together | together, 12 rays in both lists |
|---|---|---|---|---|---|---|---|
| tumbler | 15.7% | 0.13 | 2.34 | 0.56 | 1.86 | **4.9** | 4.0 |
| gems | 12.4% | 0.13 | 1.31 | 0.36 | 1.74 | **3.5** | 3.2 |
| specimen | 18.4% | 0.13 | 1.28 | 0.46 | 0.96 | **2.8** | 2.7 |
| optics | 19.4% | 0.13 | 1.42 | 0.36 | 0.83 | **2.7** | 2.6 |

With 24 rays for a place at an edge too: 6.0, 4.1, 3.0 and 3.0. Without the four places: 3.0, 1.8, 1.9 and 1.9. An L40S needs a quarter to a third of it. Before the savings below the tumbler took 9.0.

*What the rays buy, as seen, whole / worst place:*

| rays: a pixel, a place at an edge | tumbler | gems | specimen |
|---|---|---|---|
| 24, 24, nothing shared | 8.82 / 6.55 | 8.10 / 3.06 | 8.78 / 5.80 |
| 24, 24 | 8.75 / 6.42 | 8.06 / 3.10 | 8.74 / 5.68 |
| 24, 12 | 8.56 / 4.98 | 7.99 / 3.10 | 8.74 / 5.68 |
| 16, 16 | 8.55 / 4.96 | 8.00 / 3.10 | 8.74 / 5.68 |
| 12, 12 | 8.48 / 4.66 | 7.95 / 3.11 | 8.74 / 5.68 |

What was tried to make it faster:

- **Weak ways shared by four neighbours: kept.** A way that brings less than a fifth is named by its place in the tree of ways, and only one pixel of every 2 x 2 follows it; the others take it from the nearest pixels that did. No noise and nothing lost (tumbler 8.49 against 8.48, gems 7.83 against 7.64), a fifth to a quarter off the chains. The four places at an edge share theirs in the same way.
- **A structure of the clear bodies alone** for the rays inside them: nothing (0.758 against 0.772 ms on an L40S; the gems 0.446 against 0.426), and by mask in the same structure nothing either. A ray inside a body starts beside the triangles that it can meet.
- **A body in one record** of 112 bytes in place of three reads that wait for each other, and the list of bodies kept sorted: 3 to 5%.
- Tracing every ray twice adds a fifth to a third, so at least that much is the rays themselves; reading and lighting the solids that they end on is another quarter.
- **Chains for one pixel of four** with the place in the view taken from the four about the others: the picture is the same (8.82 and 8.82), but on the L4 it is no faster than sharing (4.9 against 4.6 ms), so the simpler one stays.
- Threads that take the next pixel when theirs is done: slower (0.78 against 0.66 ms).
- An edge's place taken from a neighbour that shows the same face: gems worse (7.28 to 7.07).
- Ending a chain when all that is left brings little: the amber's worst place falls from 5.7 to 4.0.
