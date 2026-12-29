# Light and mist in the air

> **Parent:** `C12`'s [3D picture](2026-12-24-c12-3d-picture-design.md), step 6a. Measured beforehand in [study 3](../ledgers/2026-12-24-3d-picture-study-3-round-layers.md). Owner: `C12-densities`. Status: being built, 2026-12-24; the sharp frame first.

## What it is for

A lamp glows in fog, hills pale into the sky, the sun falls through a window into a dusty room, a camera passes clouds. Authors build this today from dozens to hundreds of see-through triangles. It looks poor, and it is the dearest thing in our frames: 63 ms for one glow of twelve shells, where a formula takes 0.03.

Afterwards an author places such a thing in a line, with numbers one can guess, and it looks right at the first try. It meets solids, glass, cards, labels and other things in the air correctly, also in motion, and holds still when it should. Tiles without any pay nothing.

## The one idea that everything rests on

**A surface seen through air is `D(s) · light + α · C(s)`.** `s` is its depth, `C(s)` the light that the air sends from the eye up to there, `D(s)` what it lets through. `α`, the surface's opacity, stays as it is. Do this to every surface of a pixel, the solid one included, and any stack of them in any order is exact: what the air sends between two surfaces is a difference of two `C`, and the sum over the stack cancels to exactly that. It holds for each colour channel by itself.

So nothing in the air has a place in the order of surfaces. No walk cuts a ray, no list sorts air among glass, no kernel is made for the two together. Whoever has a surface's light and depth calls one function. Against small steps, with three panes among one to six crossing densities: 0.02 to 0.2 of 255 RMS up to optical depth 1.5, 0.7 at 5.

**Two kinds, which differ in what they do to what lies behind:**
- **Mist covers.** What is behind it fades into its colour. Haze, clouds, smoke. An author gives it an `opacity`.
- **Light adds.** It dims no scene light behind it. Glows, halos, cones, shafts. An author gives it a `strength`, 1 being its colour as given, in a line of sight through its middle.

**Which light** (root `I4`): each is scene light, which goes through the look, or shown light, whose colour is what one sees. Shown light lies over what is behind as `screen` does, so two glows never clip.

**Where scene light meets what is shown as it is** (a bare background, a card, a thing without light) the root's "picture at a place of the pixel" holds: with `O` what is shown there, `S` the light that the air sends, `W` what its scene-lit mist covers and `o` what the shown mist before that light lets through (1 without one), one sees `O + (1 − k) · o · look(S / o) + k · W · look(S / W)`, `k = O / (1 − W)` between 0 and 1. Before black it is the light as the look develops it, before white only what mist takes away shows, and so a dark smoke covers a white page. Where the air holds nothing, that is the background itself, to the byte. The view hands the composite these parts of each of a pixel's samples, `(O, W, S, C)`, `C` being `o` times the luminance of `S` summed over what sends it (`shaders/regions/place_picture.slang`), and develops nothing: so light in the air is averaged over the shutter and the lens as light, and an exposure acts on it. What shown light lies over still develops in the view, since `screen` needs the picture under it, and so does, as yet, scene light before a card or a see-through surface that is shown as it is. `shaders/view3d/developed.slang` has the looks' formulas for that, and ACES, which has none, is taken for the default look there; so a view with scene light in its air is another under another look (`Scene3::air_look`). A see-through lit surface keeps its light, and there scene light before a shown mist has a part of the pixel, `1 - exp(-m)`, `m` its brightest channel.

## The forms

Each has a space of its own in which it is simple, and an ordinary 3D transform puts it into the world. So everything an author can do to a 3D thing works: move, scale, turn, fade, follow a value.

| Kind | Within its space | Its sum along a ray |
|---|---|---|
| Ball | `(1 - r²)²` in the unit ball | a polynomial |
| Halo | `1 / (r² + a²)` times `((1 − r²) / (1 + a²))³`: a tight core and a long weak skirt that ends with no edge to see, since the picture's encoding stretches the dark: what falls to nothing slower than the power 2.4 shows a rim | an arctangent and a polynomial: the factor is what is left of the first when three terms of its series at the rim are taken off |
| Haze | even, or thinning upwards from a height | linear, or an exponential |
| Cone, beam, shaft | study 3's | three places, or by pieces |
| Cloud | many balls of one colour with noise on their outlines | the balls' |

How much shows is stated for a line of sight through the middle, whatever the size and stretch. A haze is stated by the distance at which half of a thing is gone.

### Exactly

What a renderer that sums by small steps has to draw (written 2026-12-25 for `exact-3d` and `C9-reference-hardening`; the engine's own shortcuts are at the end). `(x, y, z)` is a place in the node's own space, `a` the `core`, `smooth(u) = u² (3 − 2u)` for `u` held to 0..1.

| | How much there is at a place | The line it is stated for, and the sum `M` along it |
|---|---|---|
| Ball | `(1 − r²)²`, `r < 1` | any through the middle; `16/15` |
| Halo | `1 / (r² + a²) · ((1 − r²) / (1 + a²))³`, `r < 1` | any through the middle |
| Cone | `(1 − v²)² / ρ² · (1 − z²)³`, `ρ = a + (1 − a) z`, `v = √(x² + y²) / ρ < 1`, `0 < z < 1` | across the axis at `z = 1/2`; `16/15 · 2 / (1 + a) · 27/64` |
| Shaft | `smooth((1 − abs x) / a) · smooth((1 − abs y) / a) · (1 − z²)³`, `0 < z < 1` | along x or along y through the axis at `z = 1/2`; `(2 − a) · 27/64` |
| Haze | 1; with a `height` `exp(−max(h, 0) / height)`, `h` the metres above the node's place along the direction of its local +Z | a metre |

- *Its share* of a stretch of a line of sight is the sum over that stretch divided by `M`, with lengths measured in the node's own space. So every line through the middle of a flattened Ball gets the whole amount, from whichever side one looks. A Cone and a Shaft start hard at `z = 0`, where the lamp or the window is.
- *A Haze's metres and its `height` are the world's,* however the node is scaled; only where it stands and which way is up are the node's.
- *A mist's optical depth* is `share · Strength · −ln(1 − min(Opacity, .9999))`; a Haze's `Strength · Opacity` for each metre, so its Opacity is no cover. An Opacity of 1 is therefore a depth of 9.2 through the middle and not a wall.
- *Mists at one place mix along the line:* each sends its colour by its own rate there, and all are dimmed by all that lies before that place. Light is dimmed at each place by the mist before it, and dims no mist and no scene light.
- *Scene light and a scene-lit mist's colour* are light as any: times the camera's exposure, then the look. A mist's colour is the light it sends, by what it covers; no lamp lights it.
- *Scene light* adds `colour · share · Strength · Opacity`.
- *Shown light* has the part `c = colour · share · Strength · Opacity` before the thing that is seen, dimmed by the mist before each place and held to 1; over what is seen there, developed first if it is scene light, comes `1 − (1 − below) (1 − c)`, by channel and in linear values, for each such light in turn. The share is that of the whole way from the eye to the thing, and is not cut on the way: `c` is a definition for the eye and no matter in the air. The form that holds under cutting, `1 − (1 − c)^share`, was looked at and is not taken: a channel that is full, as red is in a plain red or orange, would then be full at every share, and a soft glow would be a disc with an edge.
- *A stack of surfaces* is this page's first sentence: each, by its own opacity, is seen through all that lies before it. Of a shown light with the part `c` before it, what a surface gives (shown, scene light and its share of the pixel alike) is taken times `1 − c`, by channel, and `c` times the weight with which that surface counts in the picture is added to what is shown; so a pane of opacity 0 changes nothing, and several shown lights multiply their `1 − c`. A line of sight begins at the eye, not at the near distance, and over the bare background it ends at the camera's `far`, measured as depth is, along the view.
- *What the air takes from.* It takes from what is seen, directly, in a mirror or through glass, and nothing from what lights a surface: no lamp's ray, no sky's light, no bounce between two matte walls. A mirrored or refracted ray that meets nothing goes the camera's `far` through the air, so that the mirrored horizon meets the real one, and then gets the sky, dimmed by that. There what is shown brings its colour as light, white being 1 after the exposure, and a shown light makes `below · (1 − c) + c` of what is behind it.

*What the engine does more simply,* in codes of 255: the mist before a layer is asked at two places of it, exact for one density and .02 to .2 rms for up to six crossing ones (.7 at a depth of 5); everything is drawn as wide as itself and a pixel together, no thinner than 1.6 pixels, and a Cone and a Shaft begin over 1.6 pixels, which stands for the mean over the pixel; a lit thing behind a shown light of one hue, seen through glass, takes its luminance for all three channels. Mirrored rays leave densities out so far.

**Several at one place.** Each asks, at two places of what is seen of it, how much mist lies before it. Of a body that was walked through (a cloud, a shader in space) it asks all eight places that are known of that: what of the layer lies before, in and behind it, since a cloud's surface is as steep as a wall's, and two places would show a line where one of them goes into the cloud. How the layer counts along that way includes the mist that comes to lie before its far part, and of bodies that are walked apart the nearer hides its part of what the other would hide too. Where the shutter's steps read one walk by slabs, since they go past the body, two places do, and the steps make them many. Light asks the mist alone, since light dims nothing. So lamps in a haze cost one question each, however many they are.

## How it is made

- *In the frame's description* (`scene::Density` in `Scene3`): kind, light or mist, domain, colour, amount, and where it is at each shutter step. No `FrameSnapshot` holds one.
- *By the processor, for each frame* (`air.cpp`): a record of 32 bytes for each; a row of 64 for each and each moment, the line of sight in its own space as a function of the distance; and for each tile of 16 x 16 pixels one bit for each. All of it stands behind the view's own uniforms, so no pass, no node and no list that can overflow. A cloud of thousands of balls, or one whose places the GPU works out (`engine.rows`), will want the bits from a pass; that can replace this behind the same bytes.
- *In the shaders* (`air.slang`): `airSum(air, place, distance)`. Its callers are the pixel's opaque samples, flat cards, and the raster of see-through surfaces. Each module that asks has a twin without the question (`images_step::with_air`), and the twins' pipelines stand one behind the other. A frame without air uses the plain ones alone. In one with air, a view's resolve runs both, each over its own list of tiles of 8 x 8, which the processor writes.
- *Where the air shows light as it is before a see-through lit surface,* a fragment, which holds one kind, splits in two: the surface with less opacity, and right behind it the air's light. Together they are exact.

### Under motion blur

The open shutter is drawn from two views (the 3D picture's design, section 4): what stands in the picture at a quarter and at three quarters of it, between which each pixel finds what every moment shows it. **The views hold light as it leaves things, without the air.** The air is laid over afterwards, by how near the thing is that a read has found and by the moment it is found for. So a post that goes by a wall of its own colour has its edge where the haze between the two says, at every moment, and a pane or a post that passes through a cone of light cuts it where it stands then.

*How it is worked out* (`shaders/regions/air_over.slang`, `cpp/render/view3d/src/air_over.cpp`):

- **What each tile needs** (`engine.air.tiles`, tiles of 16 px). Nothing, where nothing is in its air: then none of the rest runs there and its kernels carry none of it. Else how often the air is asked while the shutter is open: as often as what lies there goes by more than its own softness, so an even haze is asked once and a ball of light, whose rim is steep, eight times on a way of its radius. Whether distances are told apart: four, where what stands nearest and farthest in the tile would show the air by a different amount at any of eight moments, else one. And whether parts of the shutter are told apart: quarters, or eighths where the air changes within a few px of an edge that moves too, and where an overlay changes, of which what goes by in the air meanwhile is seen as much as it lets through then.
- **What the air does at them** (`engine.air.over`): for a pixel, a distance and a part of the shutter the mean of the light that the air sends, of what it lets through, and of what it shows as it is, as *knots* that a read lies between. A knot also says in how much of its time light of both kinds meets there (scene light before what is shown as it is), since that can't be told from two means. Where all in a tile's air changes slowly over the picture it is asked at 41 places of the tile (the corners and middles of cells of 4 px) and laid between them, unless the middles show that this won't do.
- **Where along the way it is asked.** A pixel's own distances are asked for where they are, those within a hundredth of one another once, in their middle: what is read lies there, and before a post that stands in a halo's bright middle a hundredth of the distance holds a third of the light. The tile's ends, which are seldom read, take what the pixel has where it is as near as that.
- **What glows of it.** Bloom isn't in step with light: the look presses what is strong, so the glow of a streak's mean light is more than the mean glow of the point that draws it. So a knot also says how much stronger its light is while it is there than in the mean (its *swell*, the mean of the square over the square of the mean, in the last seven bits of the distance), and the glow is taken of two lights, each for a part of the time, that have that mean and that swell.
- **Who lays it on.** Where parts or distances are told apart, each read of a view takes the knot of its own nearness and moment (the kernels `.aired`). A texel on an edge says so (its nearness is stored below 0), and each of its samples has the knot of its own: a snowflake that fills a quarter of a pixel is not seen through the mist behind it. Where parts are told apart but distances have one air, it goes over a read's sum. Everywhere else the air goes over the sum of all, once a pixel. A tile in whose air all goes as one, and one where everything stands, are read as they are without air.
- **The lines in space**, which neither view has, take the air up to their own distance in each quarter of the shutter (`engine.air.before`), before the picture and the glow read them. What the air sends replaces only the share the stroke covers. Even for a stroke shown as it is, what the air sends as scene light stays light until the shutter's mean; developing it sooner made dark strokes in haze too bright. The distance in each quarter is that of the pieces the pixel sees then, weighted by how much of each comes through. A pane dims that share of the air too, but does not change how much of the background the stroke hides.
- **What still takes eight whole steps** (`shutter_refuses` says it): a frame with something moving in whose air lie cards that can only be read as pictures (they don't ask the air yet). A frame with a cloud or an author's volume is described at eight moments, since it is walked through at each, and its things are drawn from two of them.

*Measured* (`air_shutter_gpu_test`, 25 scenes of 640 x 360 with things that move by edges of the tiles, against 64 steps): .04 to .5 of 255 rms, and as near as the same scene without its air is in two views. Before, a frame with anything in its air took eight steps: .05 to .6, and its worst tile up to 6 codes where ours has 2.

*Limits of this first form.* What is seen through glass has the air of its view's own instant, so a small light that crosses behind a pane stands there twice instead of drawing its way. A card that isn't read as a picture is drawn at its moments with the air of its instant, and in a frame with air no card is read as a picture.

## Bodies that are marched: clouds, gas, an author's shader in space

*Settled 2026-12-25 with `C12-package-shaders`, the schema's owner and `Palladion-advisor`; the place, its reading and the walk's helper stand since the same day (`c12/bodies`), with clouds of soft balls in it; noise and light come next.* What a formula can't sum (a cloud that holds up in a film, the gas of an explosion, [a function of the author's](2026-12-25-shader-in-space.md)) is walked through in steps, by a kernel of its own and before the view is resolved. The whole question is what that kernel leaves behind for those who ask.

**It leaves the way the body fills up along each line of sight, and not one sum with one distance.** For each pixel, eight places along the ray, where the line between their neighbours would miss the most, so that a body that only shines has places too. For each place: the distance, the cover so far, and the light so far. Then `D(s)` and `C(s)` are known at any distance, by a search among eight and a mix, and a marched body answers what a haze answers: to a solid's four samples, to panes, cards and labels, and to other layers that lie in it. So:

- **Nothing jumps** when a pane, a plane or another cloud passes through a body. With one distance for the whole, it stands before the body in one frame and behind it in the next.
- **No edges have to be laid back.** The kernel knows nothing of the solids, its answer has soft outlines, and each sample of the full picture asks it with its own depth. Half size costs no halo round a solid thing.
- **One walk serves all ends,** so an author's function needs no form with several, and no `at`.
- **What rests needs no second walk:** the answer depends on the body, the camera and the lamps alone.

*How the eight are found.* The walk has ten or twelve places in hand. With each step that brings something it takes one more in and lets that one go which is missed least: by how far the mix of its two neighbours is off at its distance, the light by its square root, since the eye sees dark differences first, times the root of how far apart those two are. The marching helper does that for authors too, by a variable of its module's own. Where nobody reported, a closed formula, the kernel asks for the whole first, then for eight pieces, then halves the piece that adds the most.

*Between two places* a body is taken for an even mist: what it lets through falls as a power of the way, and its light grows with its cover.

*Measured 2026-12-25* on 1,500 rays of five kinds, a thing at any distance inside, before black, grey and white, in codes of 255 (rms; and what 99 of 100 stay under):

| | cloud | thin sheet in a haze | gap between two sheets | gas that shines | red, then blue |
|---|---|---|---|---|---|
| one place, as the first page had it | far over 40 | 65 | 62 | 52 | 43 |
| 8 at equal shares, straight between | 7.9; 30 | 13; 53 | 12; 37 | 19; 84 | 7; 25 |
| 8 by what is missed, 10 in hand, a mist between | 2.6; 12 | 2.7; 7 | 5.5; 24 | 4.9; 21 | 2.7; 8 |
| the same, 12 in hand | 2.3; 11 | 2.7; 6 | 5.2; 24 | 4.0; 16 | 1.4; 5 |
| 12 places, 16 in hand | 1.4; 6 | 2.5; 5 | 2.7; 8 | 2.4; 10 | .9; 4 |

What lies behind the whole body, or the sky, gets the end value itself, which is exact. *Later, if things inside a body show it:* the walk is given the solids' depth, ends there and keeps a place there, which makes a solid inside exact too and leaves out what no one sees; nothing that is stored changes.

*How it is stored:* a picture with the end values, RGBA16F, at the body's own size, which the sampler can mix; and 32 bytes a pixel for the eight places, their distances in 10 bits between the first and the last, the cover so far in 7 and the light so far, by its root, in 7, 7 and 6 as shares of the end's: this costs .1 of a code. The 32 bytes stand in a buffer, for the tiles of 8 x 8 alone that the body's box touches, which the processor knows and numbers. A thing before or in it asks the four nearest and mixes the answers; what lies behind it reads the picture once.

*Sets.* All clouds of the engine are one walk and one set. Each body of an author's has its own set, and the reading joins them by distance, as it joins the air's layers.

*Size.* An author's body is drawn at full size unless `detail=` says less, since a thread or a hard edge doesn't survive half; clouds at half. That is 40 bytes a pixel of the body's own size: at half size 21 MB at 1080p and 83 at 4K for a body that fills the picture, for each frame in flight, and as much less as it is smaller. *Later:* only the tiles in which something stands before the body's far end need the eight, which the raster's depth can say.


*Where it is in the code.* `shaders/package/palladion/body.slang` (an author's module of space includes it too): the form, `BodyTexels` that reads it, and `BodyWalk` for whoever walks (`begin` where the body begins, `met(s, grown)` with what has been met so far after each step that brought something, once more before a step that follows a gap, `end` writes the texel). `bodies.h`: the kinds, the form `bodies.v1` and the view's last port, "bodies", with a product for each body; `BodyArea` in `air.h` says where in the picture a body may show and between which distances, for the walk and for the reading alike. `TodayRoots::bodies` adds the nodes. To the air a body is one more kind of layer.

*Checked* against many small steps, 160 by 90, clouds of six balls: over nothing, with cubes and panes inside, in a haze with a glow, in each other, with the eye inside: .09 to .12 of 255 rms. One line of sight for 2 by 2 pixels: .5 rms there, where a ball is thirty pixels wide.

What it costs: the part of a body behind a wall is walked for nothing. A list of tiles that a solid shuts out, from the raster's depth, can leave that out later.

**Blur:** one walk in the middle of the shutter. A moment asks where the body was at the pixel then, each share by its own distance, so that a near cloud goes by faster than a far one behind it, by the ways of its node and of the camera. An author asks for more moments where something inside the function moves fast.

*The next thing here (designed 2026-12-28, not built): a walk that is read from another moment.* A still sky costs one walk for the whole film; one that drifts, or a camera that goes by it, walks anew for each frame, which on an L4 at 1080p takes 38 ms where half of the sky is clouds and 82 ms where .8 of it is, and eight times that for an open shutter whose steps are each walked. But from one frame to the next hardly anything of a cloud changes except where it is seen. So a walk is read where the thing was then, instead of made again:

- *One way of reading.* A line of sight at a moment t asks a walk that was made at a moment T for its own answer there: the place in that picture is found by the distance of what lies there (its mean by cover, which the walk stores beside the end value), by the camera's and the clouds' ways between the two moments, in two or three rounds as the shutter's reads find theirs. What comes back is the same form with its eight distances, so everything that asks a body (solids, panes, haze, cards) stays as it is.
- *The shutter:* one walk in its middle, read at each moment that the air is asked for. The frame can take its two views then like any other.
- *Films:* walks at moments of the film's own grid, every eighth frame or closer where things turn or grow quickly, and each frame reads the two about it and mixes them by time. A frame is still a function of its moment alone. What only one of the two saw (behind a tower that has moved on) is that one's.
- *Where it may not:* clouds of one walk that go different ways by more than their edges are soft (each texel stores the way of what it shows, and a walk is made closer in time where they part), and the eye inside a cloud.

What it should come to: a tenth of a walk each frame and some .3 ms for the reads. What to look at: the picture must be equally sharp between two walks as on one, and the light, which changes with the angle to the sun, must not pulse from walk to walk.

**A cloud** needs every size between its own and a droplet's: what gives a drawn one away is a size that is missing. It has nine, each about half of the one before, in three places. *Balls*, which a function of the script places, a named kind's by a width, a height and a seed (turrets that rise from one flat base, bulges on them, a storm's sheet down the wind); a ball also says how flat it is, how torn, how thin. *Its form*, a grid that is made once: the balls' common surface, which lumps with their halves and quarters move in and out, less where it faces down or has stopped growing, and torn there. *Billows* and what frays them, two looks into a tile of noise at each place that the walk visits. Lumps and billows stand on the surface below them: a place asks the noise not where it is but where the surface is nearest, so a furrow goes straight in and no crumb comes off, which three-dimensional noise at its own place gives all along the outline. Each size is as high for its width as the next, so that heads are round at every size. The form says below nothing how far it is to the cloud, and inside how far to where it is full, so that the walk stops where there is something to see: 30 to 70 places a line for a cloud over the whole picture.

**Its light** is told apart by how often it has been thrown. *A few times, from a sun:* the walk's own, by how much cloud lies on both ways and a table of the droplets' phase function, for they throw forward (mean cosine .84). *Often:* light without a direction, on a grid of its own. In the mist it spreads from cell to cell as heat does; from one side of a furrow to the other it goes on straight lines, told apart from the first by the air they have crossed; then each cell looks round once more. The first round takes the other side of a furrow to be as light as this one, on three grids from coarse to fine, so the whole cloud has its light at once and what the straight lines correct after it is small; without that, half of the light of a dense cloud was missing after two rounds. Traps that take the drama out: an empty cell that hands light on leads the sun round to the dark side; a white cloud loses nothing, so that a leak of a hundredth drains it (an evenly lit white cloud can't be seen: the test for it); and mist that is too thin. Light goes in for about six optical depths before it is thrown any way, so a head that is thinner than that is seen through and the cloud looks soft and grey. A billow has 48 of them in a fair-weather heap, 36 in a tower, 28 in a storm, whatever their size. The table of errors against paths traced to the end is in the [study](../ledgers/2026-12-25-clouds/README.md). The grid of how much cloud lies toward the sun also says how much of it reaches what stands under the cloud (not wired yet).

**Judged against photographs,** in motion, by three cases: a heap cloud before a blue sky with the sun behind it, its rim bright and its belly dark; a storm from above at the day's edge; a camera that flies through a thin layer. The closed form of many soft balls stays for far and small clouds, if it is told from the marched one only up close.

**A gas** is the same walk with the numbers of a sampled field in place of the balls, and a rule from numbers to light that is the author's own, free and steep: in the explosion light as the fourth power of the density gave threads where a proportional one gave fog, and its finest detail is a formula multiplied into the stored numbers.

## In Python

### A cloud, exactly

**Whose is what** (2026-12-26). The engine knows no kind of cloud. It knows balls of mist, by the rows of a `Table` as copies are (`CloudOf`, `package.fbs`): where each is and how large, and if a column says so how flat, how high its heads, how torn, how thin, how drawn out along the wind, how far it has come, and what life it has. What it makes of them is what every billowing thing needs and no script can do as fast: their common surface with heads on heads on it, its edges, the light in it, the walk, the meeting with solids, glass and blur. *What a cloud is like* is the author's: the three named kinds are functions in `python/palladion/three_d/clouds.py`, written with the words that an author's own function is given (`P.Puffs`: `puff`, `turret`, `shreds`, `life`, `lot`), so a plume, a mushroom, a ring or a kind that nobody has named is some lines of a script. The rows may be constants, a simulation's samples or a formula of the row and the time, so particles carry smoke. What stays the engine's for a reason: a life (`Age`), since a thousand balls that are born, rise and fray by a formula each would cost a frame a hundred times what the law does.
  *What it can't say yet:* a colour or a glow of its own for each ball (a nebula, fire: a column that the grid's second picture has no room for yet); a body whose numbers a simulation gives on a grid (a gas, the next user of the same walk and light); one that a shader says, lit as clouds are (`ShaderVolume` sends its own light today).

`P.Cloud(kind, at, width, height, color, seed=, wind=, density=, age=, detail=, opacity=, unlit=)` writes a `Density` of the kind Cloud and its table. A named kind's own space is a unit wide on z = 0, and the node's place, turn and size put it into the scene; a function's is the scene's. The largest heads are .16 of the cloud's width for a heap, .1 else, on those others half as wide, and so on, five sizes and a last unevenness. The first three are in the form that `cloud_shape.slang` makes on a grid, two and the unevenness are worked out where the cloud is looked at (`CloudShapes.look`, `shaders/view3d/cloud.slang`): the grid is part of what the cloud is, and a renderer that traces it reads the same one. The mist's optical depth over the cloud's width is `Strength` times 400 for a heap, 1000 for a tower and 1400 for a storm, whatever the size in the scene.

Six things make it look real, all found beside photographs (2026-12-26). *Heads stand on heads, not beside each other:* each size is put on the surface that the one before has made, square to where that faces there, for which the noise gives the way to a head's middle with its height. Added up along the first surface instead, the same heads give an outline of teeth. A head stands only on what is wide enough for it, so small balls keep their small heads. *A small cloud is thin:* one sees some twenty metres into a cloud, a fiftieth of a fair-weather heap and a five-hundredth of a tower. *What has stopped growing dries out:* its edge gets wide, and air eats holes into it as deep as that is, in several sizes, until rags are left (`torn`, one number a place, from noise over several heads, more often low on the cloud and in the wind's lee). A wide edge without the holes looks like a round thing out of focus. *It has a base:* flat, dark, a little ragged, with half as much of everything within half a head above it and only there; a side that leans over higher up has its heads. *A tower gets wider downward.* *Not every part is alike:* some domes are bare and others all small heads (`cloudBusy`, from noise many heads wide), or the outline has one size of bump all along.

What shows through a cloud's thin edge is partly the light behind it that the droplets threw forward. Thrown once or twice it is still that of about there, whatever that is: the page, a hill, a wall. So it counts as light that the cloud lets through, and the edge covers that much less. Thrown often it comes from all round, and is taken from the lamps' sky (`CloudLamps.round`); of the light that is only thrown forward a share 1 / (1 + t/2) is the first at the optical depth t. Whoever walks knows nothing of what stands behind, and needn't: added as the page's colour, which it first was, it gave every cloud before a hill or a wall a pale blue rim.

`Age` is how far its life has come. Each part (a turret, a foot, the ice) is born, rises more and more slowly and frays away at times of its own, by a second lot of the seed; at 1 all of them are as the words name them, so a cloud of which no one says an age is that one. A turret younger than full grown stands lower in the base by what it still has to rise, and its heads are smaller; old, it is torn, thin and shrinks. The noise goes with what rises (`Ball::moved`, for each cell in a third picture that only a frame with such a cloud has), so heads are carried up and don't swim over the surface, and new ones come out as it grows. The grid is the box of all ages, so that its cells stand still. A frame's cloud is as old as at the shutter's opening.

Settled with C3 and C5 so far: `strength` for what adds, `opacity` for what covers, `glow=True` as an object's own word as in 2D, `P.Halo` for light round a bare point, `unlit=True` for a colour as given.

A foggy street:
```python
for x in range(-20, 21, 8):
    self.add(P.Light(at=(x, 4, 5), glow=True, beam=True))
self.add(P.Haze(half_at=40, color="#2a3040"))
```
A planet with its atmosphere:
```python
planet = P.Sphere(ORIGIN, 2, glow=P.Glow(color=P.BLUE, size=.4))
```
Light through a church window:
```python
self.add(P.LightShaft(window, direction=(1, 0, -1), length=12, color="#ffd9a0", strength=.4))
```
Clouds that a camera passes:
```python
self.add(P.Cloud("congestus", at=(0, 40, 3), width=20), P.Cloud(at=(-20, 60, 3), width=9, seed=4))
self.play(self.camera.animate.move_to((0, 0, 40)))
```

## Order of building

1. The sharp frame: ball, halo and haze, seen through by solids, glass and cards, also in a frame with shadows (`engine.lit3d`).
2. Blur, in every step of the shutter; then in its one view, on `c12/one-view`. The cards at moments follow `C12-cards`' branch.
3. The package's node, its evaluation, the SDK.
4. Cone, beam, shaft. *Done 2026-12-25, with 1 to 3 but for the one view.* Then the place for marched bodies, and clouds in it.
5. Bands in dark gradients on 8-bit outputs (with C4); nothing crawls in motion.
6. Metal. Then glass balls and ellipsoids; the air's grid, for things that shade a shaft, with 3d-light.

## Asked for by the science films

From `science-animation`'s shots, 2026-12-25. Times are an L40S's; an L4 takes three to five times as long.

- **Balls of a molecule** (before the clouds): 4,516 atoms over 55 px across, 574 residues at 55 to 35, 160 balls at 35 to 25, 64 at 25 to 15; closer in, 16 balls and a skin never pass. Coarser sets come out 2 to 13% too bright, which one number for each corrects; a hard swap shows, one spread over four frames doesn't. Leaving out what is hidden matters more than fewer balls: of 4,552 placed, 385 are seen. By rays against boxes with the hit by formula .23 to .5 ms, mesh-shader squares with the depth by formula .5 to .7.
- **Lines of light, stars and the aurora** are `C12-lines-3d`'s (2026-12-25).
- **Gas in motion** (`s1` of theirs, judged blind): 256 cells a side, 36 moments and 8 bits can't be told from 512, if a coarser grid is made of the mean of the *light* in a cell and not of the density: the rule is steep, so the mean of the density loses the threads. Where the camera passes close, a small finer field inside the large one, with a soft change between them. Moments first, flow second: with 12 moments, carrying by the flow in one straight line looks worse than mixing in place, so leave room for two or three short steps along it.
- **Mist** (`C5-cinematic-3d`, the storm and the candle room, by eye): it is missed for its shape and place, thicker in the trough and lit by the lantern beside it; its own shadow hardly. So light on mist from lamps near it comes before shadow in it.
- **Gas from a grid** of 512: mixed once a frame into one of 256, and one reading a step, 4 ms at 1080p; 8 bits are enough, and a grid of 128 shows.

## An author's own

`2026-12-25-shader-in-space.md`: a package's shader says what a ray meets between two distances. To the air it is one more kind of layer, whose light, share let through and place its own kernel has put down for the pixel; `C12-package-shaders` builds that. A solid by a formula, which that page leaves room for, and the balls of a molecule are to share one kernel. The light that an atmosphere has only where the sun reaches it waits for this too, or for a halo that knows where its light comes from.

## Accepted when

- Every form, alone and together, before and behind solids, glass and cards, is within 4 of 255 of many small steps at any pixel and 0.4 RMS, on both GPUs.
- A frame without air has the bytes and the time it had.
- A glow over the whole picture costs at most 0.05 ms sharp and 0.3 blurred at 1080p on an L4. (2026-12-25: the first layer .31, each further one .05; a lamp .12; a frame has .68 without. What the first one pays is the long way that its tiles take, four samples read and four pictures written. *Later, expected −.25:* where a frame has neither glass nor blur, the finish asks the air itself.)
- A solid's edge, a pane and a card that pass slowly through a marched body show no jump from frame to frame.
- The four scenes above, written by an author who has read only the guide, look right without tuning.

## What is open

*As of 2026-12-28, when new work paused. In the order in which it is worth taking up; each with what it brings.*

**On branches, each with a draft pull request that says how far it is**
- `c12/kept-walks`: a drifting sky, or a camera that goes by it, reads its walk from a moment that was walked before. 38 to 82 ms a frame on an L4 at 1080p are to become a few.
- `c12/smoke`: the gas of a simulation (`P.Smoke`), through the same place for marched bodies.
- `c12/air-one-view`: the air over one view of the shutter in place of two (`c12/one-view-54` is what it stands on). To be joined with both newest heads first.
- `c12/lit-in-air` (`C12-cards`): cards that are read as pictures, in a frame with something in its air: knots for each tile and card. Until then such a frame takes eight steps. Lines in space the same way: `c12/air-lines` (`incremental-animation`).

**The picture**
1. *What gave our skies away to fresh eyes* (the clouds' ledger, last page): detail on the face and not on the outline; flat dark bases at one height; shreds, veils and a second layer; whites that are white. Then stratus, cirrus and fog as kinds, and "overcast".
2. *One air for sky, light and distance.* The clear sky's light by direction in the walk of clouds and mist, from the tables that the sky, the blue of far things and a planet's rim have, with one check against measured radiance at noon, late afternoon, sunset and the blue hour. `air_light.py` of the clouds' study is the definition.
3. *Light that meets the air on its way.* Solids that shade a haze that shines (shafts between trees, a post in a cone), clouds that shade a haze, mist lit by the lamps near it, clouds lit by what the ground sends on. A coarse grid of the air's light, asked by all kinds, does all four.
4. *Through glass and in mirrors:* the air at a read's own moment behind a pane (a small light that crosses there stands twice now), and clouds' shadows in what a mirror shows.
5. Balls and ellipsoids of glass and of matter by a formula; no bands in dark gradients on 8 bits.
6. *Bloom on the streak itself.* What a finish takes away at a pixel is what the pixel's mean light glows, and what is spread is the mean of what each instant's does. For one small halo that crosses a third of the frame within a shutter the light beside its way is right (its sum 916 for 893, where 636 were before the swell) and the streak a few codes too bright, on a bench that draws without a look (`glow_gpu_test`); it is so for solid lamps too, since before. With a look, as films have it, nothing of it was found: 12 scenes of points and halos, weak to strong, up to 8 times a walk's speed, are equal or nearer to eight steps than before, but for the 8 px about the strongest points, where eight steps draw eight dots and the views a streak. The cure is the finish's: to be told what glowed at a pixel, in place of working it out from the mean.
7. *A hard rim about a lamp's halo by whole steps:* the hangar scene around frame 36, by eight plain steps; the two views have none there (`C9-reference-hardening`, on the 55th's tree fdf74d3b6f). Not looked into; it shows where a frame still takes whole steps.

**Speed**
1. An author's volume is walked for the whole shutter by 1 to 8 walks; the walk itself is what costs (316 ms for one picture of the science film's body). Which steps share one is by parallax alone: a formula that draws by the ray's direction and not by a place, in a thin box that a quick camera goes by, is dragged along with its box (`served_by_one`, `kWithoutPlace`). Rare, and the cure, to know which of the ray's numbers a formula reads, is `C12-package-shaders`'.
2. The air's answer by a kernel of its own where only it is needed, so that surfaces with authors' shaders don't each carry it.
3. `engine.air.over` where something marched fills the picture (an author's fog, a sky): 40 to 56 ms of a frame of the river film at 1080p on an L4. A tile with a body asks for every pixel, as a body is taken to change from pixel to pixel (`AirShutter`'s `needs_`, soft 1): one walked at a quarter of the picture is as smooth as its texels. And a third set of places along the distance (`air_over.slang`, `nodesOff`): where the air is straight between two distances, no pixel asks it itself.
4. What a read of the shutter lays over its texels holds 17 vectors a pixel, 10 of them for what is shown as it is, which most frames have none of: a constant of the pipeline like `kLines` leaves that out, code and registers.
5. Sparse forms for clouds; cells of their light by their size in the picture.
6. *A light scene is dearer by the views than by its eight whole steps.* On an L4 at 1080p, ms of the card: a night train (the camera pans, everything moves, a pane, mist shown as it is; sharp 2.4) 17.6 by eight steps and 126 by the views, of which the look-up's picture is 91 and `engine.air.over` 17; without its air 7.6 and 34. A propeller in a hangar (sharp 2.5) 17 and 35; without air 12 and 11. Scenes that cost more gain as meant: a church window 22 and 12, street lamps 98 and 41, asteroids 75 and 32. Two things follow. Where eight sharp frames cost less than the look-up alone, take them: `incremental-animation` has it on its list, since the choice is made before anything is drawn and needs a cost that a description can tell. And the look-up with air costs two to three times the one without: item 4 is the first thing to try.

**On a Mac** a frame with something moving still takes whole steps: `engine.shutter`'s implementations are Vulkan's. Nobody has run the clouds' newest kernels there.
