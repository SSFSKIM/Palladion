# A lamp in a drawn world: light on everything that stands there

> **Parent:** [one camera for everything](2026-12-23-c4-one-camera-design.md) (`C4`). It joins three pieces: [layers](2026-12-24-c4-world-layers-engine-design.md) and [planes](2026-12-24-c4-leaning-layers-design.md) in the world (`C4`), [light between drawings that stand apart](2026-12-28-c2-plane-light.md) (`C2`, on `c2/plane-light`) and [drawings in the light](2026-12-26-c12-drawings-in-the-light.md) (`C12-cards`). Status: a proposal with stills, 2026-12-28. No engine code is written. Binding once agreed: the meaning, the question and its answer, the order. The passes are provisional.

## What it is for

A drawn world has a floor, walls, a ceiling, people at their distances, a camera and a lens. It has no light. Whoever draws a room at night paints the light into it: the clockmaker's room has 25 painted shades, four sheets that darken a wall each, nine shadows laid on the boards by hand, and rims on the cat. The moment the lamp moves, or the cat gets up, all of that is wrong, so in such films the lamp doesn't move and nobody walks past it.

With this an author adds a lamp, and it lights what stands round it: near things more than far ones, a table throws its shadow over the floor and up the wall, the moon lays the window on the boards and over whoever crosses it.

**The primitive: how much of this lamp reaches this place of the world,** one function, asked by whatever is drawn there. A floor, a wall, a figure, a sheet of a 3D scene and a painter's lit face ask it alike, and each makes its own of the answer.

What it opens: day, dusk and night on one drawn set, by its lamps alone; a lantern through a market, a torch through a forest of thirty layers, a campfire with people round it; a stage with its spots, a theatre of paper, a comic's hard black shadows; headlights over a street; a door that opens and lets a bar of light in; the sun wandering over a room in a time lapse; a paper, a map or a chart that lies under a desk lamp, with its curves and letters standing off it; a sundial. Animated drawings are lit as drawings at rest are.

## The stills

The clockmaker's room at 4 s, drawn by the engine with the film's camera, lens, shutter and finish. For the lit ones every painted light, shadow and rim was taken out of the script and each thing given the plain colour it has by day. The light was worked out exactly on each plane, by rays through the other drawings' cover (`examples/clockmaker/light.py`, `share.cpp`, branch `c4/world-light`), and laid on the drawings before the engine took them.

![The room as its script paints it](../ledgers/c4-light-in-drawn-worlds/painted.jpg)

*Painted by hand, as the film has it.*

![One lamp and a moon, nothing else](../ledgers/c4-light-in-drawn-worlds/plain.jpg)

*Plain: one lamp, one moon. The bench's shadow goes over the floor and across the cat, whose lower half is dark: the bench's far corner lets the lamp by only a hand's breadth above the floor there. The window's bars lie on the boards and the rug; the crossbar is faint, since it is seen at a slant, 4 pixels high before the lens softens it by 14. The wall behind the lamp is dark, as it is 4 m away.*

![The same room, directed](../ledgers/c4-light-in-drawn-worlds/directed.jpg)

*Directed: the lamp and the moon, and three helpers that only name what they light.*

![The directed room with a faint and with a strong flame](../ledgers/c4-light-in-drawn-worlds/faint-strong.jpg)

*One number apart: the flame's `strength`.*

In motion (`examples/clockmaker/swing.py`, 6 s): the lamp hangs from a beam and swings, its flame burns up from an ember and goes three times as strong at the end. The bench's shadow slides over the boards, the walls take turns, the lamp's own shadow runs over the plan on the bench, and nobody drew any of it.

The words that the directed one uses, all of them the 3D scene's:

```python
key = P.Lamp(flame, color="#ffbf7c", reach=1.7, exclude=cat)                          # it burns where the flame stands
moon = P.Lamp(direction=(-.5, 1, -1.25), color="#5989ff", strength=1.6)                # through the window, past its bars
scene.add(key, moon,
          P.Lamp(flame, color="#ffbf7c", reach=1.7, only=[cat, bench_front], casts_shadows=False),   # else the bench's shadow cuts the cat in two
          P.Lamp((-1.5, 1.35, 5.9), color="#ffbf7c", reach=.95, only=[back, left], casts_shadows=False),   # warmth on the wall behind
          P.Lamp(direction=(-.35, 1, -1.5), color="#89bcff", strength=1.9, only=cat, casts_shadows=False))   # the rim on its back
scene.light["fill"].set(color="#26345f", strength=1)
key.animate.set(strength=.23)                                                          # the faint one; 3.3 the strong
```

## What is there already, and serves as it is

| | what it does | here |
|---|---|---|
| `C4`'s layers and planes | each drawing's plane in the world, its order, its blur, the shutter; kept pictures | says where a place of a drawing stands; stays as it is |
| `C2`'s lit drawings (`fox.set_light(lamp)`) | a painter's light on one figure: form, borders, brush marks, shade in its own colours | stays, for whom an author asks it. It takes the scene's lamps where it is given one, and nothing plain on top |
| `C2`'s light between layers (`c2/plane-light`) | that figure's lamp and its shadows go by the planes in the world; casters are pictures of a drawing at several blurs | the arithmetic between two planes (`space_between`), and the rule for a caster, are used as they are |
| `C12-cards`' sheets (`c12/lit-drawings`) | the light on a flat drawing in a 3D scene: asked at the corners of 8 x 8 tiles, by rays; pixels ask for themselves where that isn't enough | the same question and answer (below), the same places; another way to answer, since here no rays and perhaps no solids are |
| `engine.map` (views; `C12-cards`' step 4) | a drawing as a texture with smaller copies and its cover | what a caster is read from |
| `P.Lamp` | one lamp for solids and drawings | the word |

## The words (`C3`, 2026-12-28)

1. **`scene.add(lamp)` lights the world of the scene, solid or drawn.** A lamp that is only given (`fox.set_light(lamp)`) lights that drawing. A drawing with a light of its own keeps that. No script of the set or of the authors' adds a lamp to a drawn scene today, so no film changes.
2. **Where it stands is said by the drawn world's words:** `lamp.stand_on(ground, at=, above=)`, `lamp.at_distance(4)`, or `P.Lamp(bulb)` for a bulb that stands there. A far one needs none. A lamp at a place without a distance, added where there is a drawn world and given to nobody, is refused with these words.
3. **What no lamp reaches is the scene's `fill_light`,** 1 for as painted, 0 for black; its colour is `scene.light["fill"]`'s. What it is when nobody says one is chosen by looking at a room, a street at night and a day scene: about a quarter to a third.
4. **`strength=1` is a well exposed picture:** where the lamp lights fully, a drawing looks as it is painted.
5. **`only=`, `exclude=`, `casts_shadows=False`, `diffuse=`** as in 3D. For what gives light itself, a flame, a screen, a window's view, `unlit=True`.
6. What is flat, a title, a caption, is no part of the world and is never lit.

## What the light is (binding)

At a place `P` of a drawing whose plane has the normal `n` on the side that is seen:

    seen = c · (fill + Σ lamps  E · face · through)  +  sheen · Σ lamps E · through

- `c` is the drawing's own colour there in linear light, its layer finished: text, pictures, blends and groups are mixed first, as they are flat, and lit once. **Paths never multiply the work of light** (`C12-cards`' rule 2).
- A near lamp: with `x = strength · (reach / |L − P|)² · face`, `E · face = colour · x / (1 + x)`. That is the law of a lamp on a drawing as it is (`C2`: half as strong at `reach`), read as light that falls off with the square of the distance and an eye that holds the bright parts. So what is next to the lamp comes near its painted colour and never clips (without the hold the bench's top would be fifteen times white), and a stronger flame reaches farther through the room: the two last stills are `strength` .23 and 3.3. A far lamp has no nearer places: `E = colour · strength`.
- `face`: **a surface and a picture of a body are not the same.** A floor, a wall, a table top, a turned door has its plane's normal, `max(n · l, 0)`. What stands upright in the world is a picture of something round, and takes `(1 + n · l) / 2`, which is what a round thing shows of such a lamp on the average: a lamp beside it lights it by half, one straight behind it not at all. By the plane's normal alone everything beside a lamp is black, and a figure goes out as it walks past one. **Nobody has a form without being given one**: this average is all that a plain drawing gets, and walls and floors never more than their plane.
- `through` is the share of the lamp that is seen from `P` past the other drawings: of the disc of a near lamp, or the angle of a far one. A drawing takes what its cover takes, and by channel where it is glass.
- `sheen`, 0 unless said: a lacquered floor takes a little of the lamp in the lamp's own colour. Without it moonlight on red boards is grey, as in the first still, since those reflect no blue.
- The primaries are those of 3D light (Rec. 2020), so that a lamp looks the same in both kinds of scene.

**The order.** A drawing's picture is kept *without* the lamps' light, for layers, planes and planes kept from a key eye alike. The frame multiplies: picture, light, then the layer's own brightness and opacity, then what lies over it. So a lamp that flickers, a caster that walks and a sun that wanders cost the light and no drawing. The light is never in a content's name.

## The question and its answer (binding, with `C12-cards` and `C2`)

*Asked:* a list of places, each with its position, its two sides (the piece of the plane that it stands for), the thing's number and the moment (`light_places.v1`). *Answered:* each lamp's share, and the width of the narrowest shadow's edge that was met (`placed_light.v1`). Who asked doesn't know who answered.

**The second way to answer: flat casters, without rays.** From `P`, a lamp's disc covers on a caster's plane a disc of the lamp's radius times the share of the way at which that plane lies. The caster takes the mean of its cover over that disc. It is read from the caster's map: a few filtered reads from the copy whose texels fit, laid along the disc's longer side where the plane is met at a slant. The place's own two sides widen the disc, so a corner asks for its whole tile.

- It has no grain, needs no structure to be built, and runs on a Mac without rays.
- The narrowest edge's width is known and not found: it is the disc's width, carried back to the place. It is said only where a caster takes a part of the lamp, and is 0 where it takes all or none, or tiles far from any edge would send their pixels to ask.
- **Several casters:** the shares are multiplied. That is right where their edges have nothing to do with each other, and too dark where one's edge lies along another's: a figure of two layers with one outline doubles its half shadow. So the parts of one thing (a group that stands as one, a table's top and its front) are one map where they share a plane, and casters whose planes lie closer together than the disc is wide there are laid over one another first, each at its own place in the disc (`1 − (1 − a)(1 − b)` read by read, not map on map: under a near lamp two planes 20 cm apart are met at different places). Without that, the room's floor is off by .004 of the lamp on average, and by up to a quarter over 2 % of it: where the shadow's edge of the bench's top and that of its front fall together.
- **It doesn't shade itself**, nor what lies in its own plane. What stands on a plane begins its shadow at its foot. What the lamp stands in lets it by (`C2`'s `free`): the glass, the hand that holds it.
- **A card is thin from the side.** A lamp straight above a figure, or beside it in its own plane, sees an edge and gives no shadow. A figure that is drawn round throws one all the same, by a stand-in that no camera sees (`C12-cards`' step 4 has built that kind of thing for rays: it casts and isn't drawn): `C2`'s few round limbs, or one disc for a jar. The dark under the lamp's own belly in the directed still is such a disc, at half cover. Until there is a word for it, an author paints a contact shadow as today, a soft shape by `lay_on(bench)`, and it stays under whatever lamp.

Solids in the same scene (step 2 of the camera's order) answer by rays, and the two shares are multiplied.

## How the frame does it (provisional)

One node, `engine.world_light`, between the descriptions and the laying, and one line in each of the two that lay (`engine.world2d`, `engine.planes2d`).

1. **Corners.** For each layer that is lit, the corners of the frame's tiles of 8 x 8 under which it has cover, at the middle of the shutter. Each takes `E · face` for every lamp in closed form and asks for the shares.
2. **Pixels.** Tiles whose corners differ by a quarter, or that met an edge narrower than twice the tile, ask at each pixel (`C12-cards`' rule; their trial had no pixel off by more than 5 codes in 17 scenes).
3. **The light picture** of a layer: three numbers a corner in a texture that the device filters, and the pixels that asked beside it.
4. **Laying:** the layer's colour at a read, times the light at the same coordinate of the frame.

- **The lens.** A soft layer is laid from a copy that is blurred before it is lit. So its places ask over the disc of the lens too: the light is softened by the same lens, and the product stands for the blur of the product. On the room's floor, where the moon's bars, the bench's edge and the boards' own seams lie over one another, that is off by .06 codes of 255 on average and 8 at the 99.9th percentile for a disc of 34 cells, 4 for one of 17. With light that isn't softened, 52 and 37.
- **The shutter.** A layer that moves is read where the middle of the shutter shows it, plus its way (`world_lay.slang`'s own coordinate). The light picture is read at that coordinate too, so light and shadow move with the layer that they lie on. That is right for a camera that travels past a lit world. Where a *lamp or a caster* moves during the exposure, a layer's places ask at up to eight moments and keep the mean, as light: a shadow that sweeps over a wall is smeared along its way, and a flicker is averaged. Left out: a shadow that sweeps over a layer that itself is smeared differently; both means are taken by themselves.
- **Which side:** of an upright layer the one that faces the camera; of a plane the one that is seen now, so that a door that has swung round is lit on its back.
- **Nothing is made where nothing is said:** a scene without an added lamp has no such node, and its bytes and time.

## What it costs

*Counted in the room,* on the exact shares: its 15 lit layers cover 1.34 screens. At 1080p that is 46,000 corners, and 128,000 pixels ask for the lamp and 74,000 for the moon; at 4K 180,000 corners, 302,000 and 185,000 pixels.

*Not measured yet, only worked out:* `C12-cards`' rays ask 483,000 pairs of place and lamp, the hardest of a view, in 2.5 ms on an L4, 16 rays each. A disc past three casters is about a dozen filtered reads; I take a third of that time. For the landscape of 18 layers whose times are known (1080p: 1.7 ms on an average frame with 2.8 screens laid, 5.9 on the busiest with 7; 4K 21.8 and 58):

| on an L4, one lamp | places that ask | to ask | to read while laying | together |
|---|---:|---:|---:|---:|
| the room, two lamps, 1080p | 290,000 pairs | .5 ms | .1 | **.6 ms** |
| the room, two lamps, 4K | 850,000 | 1.5 | .4 | **1.9** |
| landscape, average frame, 1080p | 370,000 | .6 | .1 | **.7** |
| landscape, busiest, 1080p | 930,000 | 1.6 | .4 | **2.0** |
| landscape, average frame, 4K | 1,000,000 | 1.8 | .5 | **2.3** |
| landscape, busiest, 4K | 2,600,000 | 4.5 | 1.5 | **6** |

None of these times is measured. Per lamp, the first column of time again; a layer out of a lamp's reach isn't asked. A caster's map is made when its drawing changes and not when it moves: 1.3 MB of cover with its copies at 1024 x 1024. The first step of the building order replaces this table.

**Why not a light in each drawing's paint** (`C2`'s way, which needs no new node: every plain drawing gets a `FormPaint` with the plane's form). It is the right thing for a figure, and the wrong one for a whole scene: each shape carries its light, so a street of 1,700 stones under two lamps and four casters goes past the 16,384 pictures a pass takes; the light is in the content, so a flickering lamp draws every wall again; and text and pictures have no such paint.

## Where its structure caps a film

- *Flat things have flat light.* A figure has no lit and dark side unless its author asks for a form. That is the same slot as `C12-cards`' step 5 (a normal in the picture) and `C2`'s form: `cat.set_light(...)` is there today, and gives the rims in the painted room. **A form for what is lit plainly, swelled from its outline, is wanted next,** by a word of the author's: in the directed still the cat, the jar, the cup and the clock have one and the bench's front has rounded edges, and that is a good part of why it looks better than the plain one.
- *Light goes one way.* A bright floor gives nothing back to who stands on it, and a wall nothing to the next: `C2`'s given light is that, for lit drawings. The second lamps of a film's lighting artist stand in for it, as in the script above.
- *No light in the air.* The glow round the flame is a drawing (`glow=True`). A shaft of light through a window needs the lamp's share along the camera's ray, which this question answers for a place in the air as well; not planned here.
- *A shadow is as sharp as the caster's map,* 1024 cells along its longer side to begin with. So the edge of a wall 16 wide is soft by 5 cm, and light would come through as a line along its foot: what stands on a ground has its cover held on below its lowest row (`C2`'s `_sunk`).
- *Cards have no thickness.* Light from straight beside or above, and contact, come from a form or a stand-in that somebody gives, or from nothing.
- *A drawing that is painted in light* (the market's paintings, with their sun) takes a lamp badly: a lantern may add to it, but its painted shadows stay.

## Does the 3D scene's word serve as it is?

| what the painted room has | word | serves? |
|---|---|---|
| warmth on a wall far behind the lamp | a second lamp, `casts_shadows=False, only=[wall]` | as it is |
| the cat taken out of the bench's shadow | `exclude=cat`, and a lamp for it alone | as it is |
| the glow in the air round the flame | `glow=True` on the drawing; the finish's bloom. `P.Halo` and `P.Haze` are 3D's | drawings have their own |
| the moon's rim on the cat's back, the light on the bench's edge | a form on a flat drawing | `set_light`'s for one figure; for the plain light open, above |
| the dark under the lamp's foot | rays give it for a round belly, none for the flat card | a stand-in: open |

## Order

1. **The answer by discs** as a kernel of its own over given places and maps, against `share.cpp`'s rays on the room and on a figure of two layers; its time on an L4. The table above is replaced, and the rule for several casters settled.
2. **The node, the light picture and the line in the two that lay,** sharp frames, layers and planes; the SDK's word.
3. **The shutter and the lens,** with the room's film: the camera's travel, the moth's shadow, a figure that walks past the lamp.
4. **The plain form:** normals swelled from an outline, with `C12-cards`' step 5.
5. Solids beside drawings: shares multiplied, one lamp for both.

**What must be true at the end.** A scene without an added lamp has its bytes and its time. Against rays through the same planes a still is within 2 codes of 255 on average and 6 at the 99.9th percentile, softened layers included. Nothing jumps as a figure passes a lamp, as the camera passes a layer, or where a tile's corners hand over to its pixels, looked at in motion. A shadow begins at the feet and has no step where floor meets wall. The lamp's flicker redraws no kept picture.
