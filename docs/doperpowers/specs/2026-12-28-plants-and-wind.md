# Plants, and one wind for the whole scene

Design page of `C5-cinematic-3d`, 2026-12-28. Status: proposed; the grower exists as a trial beside [a stress-test shot](../ledgers/2026-12-28-c5-stress-shots.md) of a wood after rain ([plants.py](../ledgers/2026-12-28-stress-shots/plants.py)), nothing of it is in the SDK. It follows [modelling by script](2026-12-28-modelling-by-script.md), which leaves plants to libraries and generators, [rows on a surface](2026-12-26-rows-on-a-surface.md), [copies with forms of their own](2026-12-28-copies-with-forms-of-their-own.md) and [bending](2026-12-25-bending.md).

## What it is for

Nearly every exterior in the films we stand beside is full of plants: a wood, a meadow, a garden, a field of corn, ivy on a wall, a pot on a sill. An author has none of it today. A generated model is one lump of a few thousand triangles whose leaves can't move, can't be counted and can't be had a second time a little otherwise; a library has a few dozen kinds, each as it was scanned.

What is missing are two general things: **a plant said by how it grows**, and **a wind that everything in the scene can read**.

## A plant is axes that bear axes

One rule makes all of them. An axis has a length and a way that it takes: up, towards its own upper side, down by its weight, a little astray. It has nodes, and at each stand one, two or several axes of the next order, at an angle to it, turned about it by so many degrees from node to node, as long as an outline along it says. An axis has a stem, a blade, or both. A leaf is only the last axis: a midrib that bends as any axis does, with a flat half on either side.

| What is said of an order | It decides |
|---|---|
| `count`, `each`, `at`, `turn` | how many nodes, how many at one, on which part of the parent, turned by how much: 180° two rows, 137.5° a spiral |
| `length`, `outline`, `vary` | how long, of the parent's length; how that changes along the parent; how one differs from the next |
| `angle`, `rise`, `curl`, `furled`, `astray` | how it stands off, turns up or hangs, rolls, coils at its tip, wanders |
| `faces` | what the upper side of a leaf looks to: the parent's tip, the parent's own upper side (a fern's feather), the light |
| `width`, `tip`, `sides` | its stem |
| `blade`, `fold`, `wave` | its leaf: an outline, how far the halves are folded up, how the edge waves |

`FERN`, `BIRCH`, `CORN` and `GRASS` are four settings of two to four orders each, and no code. When the wood wanted a herb for its shade and broken twigs for its path, `SORREL` (three heart-shaped leaves on a stalk) and `TWIG` were three lines each. `seed` is another one of its kind, `age` from 0 to 1 how far it has grown: fewer nodes and shorter axes. The numbers of a tree follow Weber and Penn, "Creation and Rendering of Realistic Trees" (1995); how leaves stand, Prusinkiewicz and Lindenmayer, *The Algorithmic Beauty of Plants* (1990).

**What it opens:** crops, garden plants, palms, reeds, house plants, seaweed; hedges and ivy with a surface to follow; feathers, corals and frost, which branch by the same rule; a plant that grows before the camera, since `age` is a number.

**Where it caps:** flowers and fruit are organs of their own at the end of an axis, a mesh or another kind, and need a place in the rule. A crown that fills the room it has (branches that turn away from each other's shade) needs competition for light or space, as in Palubicki and others, "Self-organizing tree models" (2009); the rule above gives a tree that stands alone. Roots, knots and the flare of an old trunk are `P.Union` and `P.Relief` on top.

## What a leaf is

A thin sheet with real outlines, few triangles and no holes: its light through it is a property of the sheet (`translucent=`), not an opacity, so that a ray need not ask each triangle. It has a midrib and veins in its picture, darker from behind where they are thick, and two sides: the upper dark and smooth, the lower pale and dull. Its wetness is a coat over it and drops on it by `P.Rows.on`.

A leaf has at present one look for both sides. **Asked for:** a colour and a roughness for the other side of an open sheet, which cloth with a lining, paper, playing cards and feathers want as well.

## How a thousand stand on a ground

`P.Rows.on(ground, ...)` with `gap=`, `clear_of=` and a `where=` that is a map of numbers gives patches and clearings. Three things beyond it are wanted of a wood, and of any planted ground:

- **What a copy is follows its distance.** Near the lens a fern is 350,000 triangles, each feather cut; ten metres away 30,000 with toothed feathers; in the background a few hundred. Today an author makes three kinds and sorts them by hand for one place of the camera. The grower can make the coarser ones itself: the last order drawn as one blade with its outline cut.
- **The same plant twice is seen.** Four makes of each, turned and sized, are enough beyond three metres; `which=` in the rows does it.
- **Edges:** a path is trodden, moss lies where it is wet, and dead leaves gather where a bank ends. That is a map on the ground that both the ground's look and the rows read.

## One wind

`P.Wind` blows on cloth and on smoke. Nobody else can read it, so a meadow beside a flag sways by formulas of its own, at another moment than the flag.

**What is missing is one word: how the air goes at a place and a time, as a formula.** `wind.at(place)` gives a velocity as an expression, from the field that cloth and smoke are blown by: the stated velocity, and lumps that travel along with it. With it are scripts and no features:

- a row that leans: `turn=lambda r: P.turn(x=..., z=P.OUT + .1 * wind.at(r.place))`;
- a fern near the lens that bends along its length, by `bent_by`;
- drops and pollen that drift, mist and shafts that thin out, water that is ruffled where a gust falls on it (`P.Sea` reads its wind already, as one number for all of it).

And it needs a **gust as a thing that is directed**: one that begins at the lens at 1.7 s, goes into the picture at 4.6 m a second and is over in a second. `gusts=` gives lumps by chance; a shot needs one on cue. A gust said by a place, a time, a width and a strength, added to the field, would serve a door that slams, a train that passes and a rotor just as well.

**A plant's answer to it** isn't the wind itself. A stem leans with the mean and swings about that at its own pace, the thinner the faster: a birch's trunk at .3 a second, a fern's frond at 1, a blade of grass near 2, and leaves flutter on their stalks above that. One number for each order, which the grower knows from length and width, gives all of them; an author says how stiff the kind is.

## Costs

The wood has 44 birches within 44 m and 110 beyond, each a copy of one of four trees of about 500,000 triangles; 620 ferns of 33,000; 2,600 tufts, 2,400 herbs, 34 saplings; some 25,000 fallen leaves, pebbles and twigs; and 4 ferns of 400,000 near the lens that bend. Its package takes 34 to 50 s to build and is 280 MB.

One frame of 1920x1080 by itself, everything made from nothing, took 6.7 to 18.6 s on an L4 that others used too.

**In a film**, measured by the film-speed work: 24 frames a second, blur of eight steps, the camera still and the gust going by, on an L4 alone, by the 55th's landing d88adff3c8 and by `c12/air-blur-54` ae964370fc. The package is the 54th's, so its leaves let no light through and the four near ferns are left out. Milliseconds of the card a frame; repeats lie within 5 %.

| | 55th's landing | with `c12/air-blur-54` | most memory of the card |
|---|---|---|---|
| mist and wind | 2,692 | 634 | 15.3 GB, 8.4 GB |
| wind, no mist | 611 | 609 | 8.0 GB, 8.1 GB |
| mist, everything held still | 14.8 | 14.8 | 4.6 GB, 4.5 GB |
| mist and wind, without blur | 277 | | |
| mist and wind, without light | 209 | | |

- **The mist's price is gone with `c12/air-blur-54`.** Before it, a frame with haze under an open shutter is eight whole pictures, each with its own light. With it the haze costs 24 ms.
- **The wood's own 609 ms:** the sky's light on the leaves 332 (`sky_light` 146, `sky_mirror` 101, `sky_now` 70); drawing the leaves 198, five times a frame, since the blur wants the opening and the closing of the shutter and what lies under each; the sun's shadows 51; all the rest 28.
- **Nearly all of it is paid because something moves.** A frame in which nothing does is shown again. What the camera alone costs, without wind, is the next thing to measure (the package is built, `w1-54-walk`): near 634 ms, and the sky's light asked for anew in every frame is the whole matter; far less, and it is what moving copies cost. The measuring itself is in [the crowd's study](../ledgers/2026-12-28-3d-picture-study-crowd.md), sections 6 and 7. It goes by `c12/air-blur-54` at 72e2691e62 or later: the head measured above can lose a card where a cloud lies in the air with another light or mist.

So what would help any planted ground most is the sky's light on leaves: they are small, thousands of them share a pixel's neighbourhood, and each asks for its own. After it comes drawing them fewer times for the blur.

## Questions to others

- `C5-3d-content`: is `Kind` with its `Order`s a word of the SDK (`P.Plant("fern", seed=3, age=.8)`, and `P.Plant(my_kind)` for one's own), and does it stand beside `P.Terrain`?
- `P3-simulation`: can the field that `P.Wind` blows by be said as an expression, so that rows and bends read the very same numbers?
- `C3`: the words.
