# Light that drawn things give: lit floors, screens, the sky (C2)

Child of `C2`, on `2026-12-26-c2-ground.md` (planes in the space that the picture shows), which left it as "what a bright patch gives back to the room". Written by `C2-shapes-svg`, 2026-12-27, before it is built, after a trial in numpy on frames of the engine's own (`~/.local/share/c2-given-light/`); read once from outside, which made a surface one drawing, gave the pictures their order, put wide light into the shade, and refused the four numbers a place had for a figure.

## Purpose

A dark room with one window is lit by a patch of sun on its floor. The wall behind it glows, a dress beside it is red from below, the far corner stays blue. Today our patch is a bright drawing on a floor, and all that the lamp doesn't meet has the one flat colour of its shade: the wall is even from corner to corner. In the same way a television, a neon sign, a fire and a sunset are drawn bright and light nothing, and under a grey sky, where no lamp is, a figure has no form at all.

All of these are light from something wide. A lamp of ours is a point or a direction.

**The primitive: light that comes from what is drawn.** A picture that stands somewhere in the space shines, by its colours, on whatever is lit there; so does the sky, or a room's unseen walls, from wherever nothing stands. At each place that is worked out as how much arrives, in which colour and from which way, and the thing there takes it by its form and its brush marks as it takes a lamp's.

What it opens: rooms lit by a window's patch, with the floor's colour on the wall and under a chin; a screen's film on a face, changing with it; neon on a wet street; a fire that is drawn and lights the camp; a lit doorway; stained glass that colours the air of a church; overcast days, dusk and shade under trees, where all form comes from the sky; the soft dark under whatever stands or lies on a table, from every side at once. It is what most of a painted background's light is.

What bounds it: a red dress doesn't colour a white wall yet. A vault shines as the flat pieces we make of it. A window can light a table but won't be reflected in its varnish, and a sign gives a glow but no glint. Even a thin bright line throws a shadow with a soft edge.

## Scripts

```python
# 1. The dark room. Nothing is said: what is lit on one ground gives light to all that is there.
ground = P.Ground(-2.6, horizon=.9)
P.VGroup(wall, floor, rug).set_light(sun, form={BOARDS: ground, RUG: ground, PLASTER: ground.wall(-1.1)}, casts=girl)
girl.set_light(sun)
scene.play(sun.direction.animate.set_value((.2, .7, .4)), run_time=6)        # the glow goes with the patch
rug.set_light(gives=.3)                                                      # by hand, as share= is: how much this one gives back

# 2. A film on a television, on the face of a boy who sits before it and on the floor.
screen = P.VGroup(red, blue)
tv = P.Lamp(picture=screen, away=ground.wall(-1.1))
P.VGroup(floor, wall).set_light(tv, form={BOARDS: ground, PLASTER: ground.wall(-1.1)}, casts=boy)
boy.set_light(tv)
scene.play(red.animate.set_opacity(0), blue.animate.set_opacity(1))          # on him as well

# 3. A neon sign over a wet street.
neon = P.Lamp(picture=sign, away=street.wall(.4), strength=2)                # a halo on the bricks behind it; gap=.15 for a wider one
house.set_light(neon, form=street.wall(.4))
pavement.set_light(neon, form=street, casts=walker)
walker.set_light(neon)

# 4. A grey day: no other lamp at all.
day = P.Lamp(sky=("#c9d6e6", "#8f9aa6"))                                     # from above, and from the horizon
field.set_light(day, form=meadow, casts=[cow, barn, tree])
cow.set_light(day)

# 5. Evening: the sun behind her, the sky blue above and orange on the side where it goes down.
dusk = P.Lamp(sky=[(P.UP, "#5a78b8"), (P.LEFT, "#ff9a5a"), (P.RIGHT, "#6b6f9a")])
girl.set_light(sun, dusk)
```

## The words

- **Lit surfaces give light back by themselves** to what else is lit in the same room: `gives=1`, on what is lit or on a part of it afterwards, as `share=` is said; a number or something that follows a value; 0 for none. 1 is not what a surface of that colour would give back of the light *as it is drawn*: a drawing holds the sun's patch under white, where in a real room it is ten times and more too bright for the eye that sees the corner. With the drawn light alone the glow is hardly seen (trial: a wall goes from .038 to .045). So 1 stands for four times that (palladion-architecture-design's choice after the trials).
- **A room is a `P.Ground`** with its walls and levels: what is lit on these, who stands on it, and whoever else is lit by a lamp that lights them, by the rule by which a window's light finds him already. Another ground is another room, a copy of a room too.
- **What isn't drawn** of a room gives light too: the walls beside us and behind us, the ceiling. `P.Ground(closed=.5)` says how much of the light they send back, from every way in which nothing drawn stands; by itself .5 for a ground on one of whose walls something is lit in the film, 0 for one without, as a field. It is one number for the whole film, so nothing jumps as a wall fades in. It is what lights the floor beside the patch.
- **`P.Lamp(picture=screen)`**: a lamp that is what is drawn there, with its colours, its size and its place, now and as they change. At `strength=1` it is 16 times as bright as it is drawn (a drawing has no more than white for a lit paper and a neon tube alike, and at the drawn brightness a television was hardly seen on the floor before it), and shines alike to all sides, as a flame, a sign and a window do in a drawing: so a man who is drawn beside a fire has its light on that side though both are drawn at one distance. Seen from far away in front, a part of area A and radiance B has intensity B A, as much as a lit surface does, but to all sides without the cosine of the light's own surface. At contact, distance in the denominator is held at the width of the sheet's transition, independent of the resolution of the sum. Thus bringing a sign close doesn't give it unbounded power, and making the sum finer doesn't brighten it. It stands in the picture's plane, `front` before it, on the ground it is said to stand on (`stand_on`), or at a wall (`away=`). What shines at a wall, however it came there, hangs a little before it along the wall's normal, though it is drawn where it was, and so lights that wall round itself: a fifth of the mean width of its lines (twice the area by the length of the outlines, in the room's units, as it is drawn when the lamp is first given to something; of lettering by its size), at most .1, by which a neon tube keeps its shape in a halo about as wide as it is and a television gets a rim. As wide as the lines, which was tried first, the tube melted into its halo. `gap=` says it otherwise and can be animated; with 0 it is in the wall, which stays dark. One that stands free before a wall is left where it is. The word is kept free for a panel of solids that shows a picture (C3's class).
- **`P.Lamp(sky=...)`**: light from all round, as far as nothing stands in the way: one colour or a pair (above, at the horizon) for the half over the ground, or pairs of a way and a colour, mixed between. From below comes what the ground gives; where there is no ground, half of the horizon's.
- **Wide light is what a shade is made of.** It brightens what no other lamp reaches, by the surface's own colour, and the borders of light that a lamp draws lie over it as they do over the shade now. So a sun stays the key wherever it stands in the list; a sky or a glow has no border, and `edge=` and `torn=` have nothing to do there, while brush marks turn it as they turn every light. A figure under a sky alone is modelled by it softly from its own colour, its `shade=` under it.
- `casts=`, `shadow=` and `clear` work as they do. What stands in the way of wide light takes the part of it that it covers.

## The engine

**`WideLight`**, a definition that `FormPaint`s name. It has

- *surfaces*: a plane with the rows by which its drawing is seen (`FormCaster.stands`, the same Form), **the nodes that are lit on it, all of them, as one drawing in their paint order**, and `closed`'s number. One surface is one drawing: a rug hides the boards under it, whatever it gives itself; cutting a floor into a hundred paths changes nothing but the paths.
- *pictures that shine*: nodes, a plane, a strength;
- *a sky*: colours by ways;
- *stoppers*: sheets, by their pictures, as `FormCaster` has them.

**The package.** `FormPaint.wide` names a `WideLight`. On such a paint `LightGain` (1 by default) is how much of it arrives, held between 0 and 1; e.g. a mouth takes less of the sky. It does not attenuate the direct lamps or change the light they give the room. Its one list `gives:[WideGiver]` holds a union in each entry (`kind`: `WideSurface`, `WidePicture` or `WideSky`); this keeps each tag with its value, which the package's canonical encoder requires. A red dress, a lampshade, a world layer or the lit side of a solid can then join it without changing the record. `stoppers:[WideStopper]` is separate. Where something stands is always `stands`, the Form of one Plane as for FormCaster, its map into the drawing, both in the WideLight parent's space. `on_layer` instead, for a layer in the world, and `WideSky.light`, a Light node for a 3D sky or photograph, are reserved and refused by name.

`WideLight.values` is one expression as for a Form, indexed by scalar output. `factor` names the 4 in `given`; `closed` alone is a constant on the record. The surface lists `nodes` and a `gives` index per node. The picture lists `nodes` and one `strength` index. A stopper lists `nodes` and takes `much` and `clear` from its sheet. The sky's `ways` index runs of six outputs (direction towards the light and linear RGB); one is an even sky, otherwise include directions below the horizon too. A key follows the evaluated numbers, not the time or the expression that gave them.

**Three pictures of a surface**, all in linear light, with groups, clips, masks and fades as they are drawn, each once:

- *how much is there*;
- *its own colours*, each lit form in it by the surface under its lights, before a shade is put on it;
- *what its lamps give it*: at each lit form `max(lit - unlit, 0)`, a channel at a time, times four and `gives`. A red lamp over a blue shade takes blue away and gives none.

**The order, which has no circle [binding].** (1) The frame's values, forms and places. (2) The pictures above and those that shine, *drawn as if no `WideLight` were there*, and so in every picture, mask, blur and layer inside them, which are other pictures than the film's own and their keys must name that difference, even when the same drawing is also kept for the film. (3) Light goes on, a fixed number of times. (4) The fields. (5) The film. So a screen that shows a boy whom it lights shows him to the room without that light.

**What goes on.** At a surface, `sent = given + gives' x own colour x arrived`, `gives' = min(gives, 1)`, `arrived` at first from what shines and from the sky, then from what the other surfaces sent the time before, three times over (the fourth added .5 % in the trial). The four is in `given` alone, once.

**What arrives at a place `P`** is a sum over all ways, and each way is filled by the first of: a stopper or a surface, as far as it is there; what shines; the sky and the unseen room, whose light is `closed` times `U`, and the sky's times `1 - closed`:

    U = the sum of what the surfaces send, each part of them by the angle it fills as seen from the room's middle, over 2 pi

seen from the place before the horizon on the picture's plane, the origin of the room (the WideLight parent's coordinates). That is finite for a floor that goes on for ever, the same however a surface is cut up, and goes to nothing as they fade.

**[binding] What is meant for a form** with the normal `n` is `1 / pi` times the sum of `max(n . way, 0)` over all that arrives. The surface shows its own colour times that, more than its shade.

**[binding] A sheet at its own plane.** A picture or stopper that contains the receiver is left out for it. A sheet stops light in full only from a little off its plane; within a width `w` of it it goes smoothly from one side to the other. The light a picture sends sideways is still there when the receiver crosses its plane: only the component normal to the sheet turns through zero. The transition width is a physical width, not a sampling cell: twice the covered area divided by the length of the outline (about the thickness of a tube), capped at .06 of the longest drawn side, with the sheet's crisp width as a floor; otherwise raising the resolution raises a sign's brightness at contact. So nothing jumps as a walker passes before or behind a sign, and nothing lights or shades itself.

**[binding] A glow never outshines the drawing that gives it.** The extra light of pictures alone rolls off towards their drawn colour, channel by channel. The lamp's strength controls the reach of the halo. The sky and lit surfaces are not dimmed by this rule.

*Advisory, how it can be made.* What arrives is smooth, so it is worked out in few places of each plane or sheet, once for all that lies in it, and read between them. On a plane, whose normal is one, a place keeps a colour. On a figure's sheet it keeps enough numbers a colour for every normal that faces us: six for a half sphere (Habel and Wimmer's basis) are off by a few hundredths of the light for one small lamp, for two from opposite sides and for an even sky. (Four, the light and its mean way, were tried first: they can't tell two patches on both sides from a sky.) What is sent is summed in cells of a small copy of the drawing, which are small near us and large at the horizon. A cell is a four-cornered plane of one light: its sum has Lambert's closed form (a term for each side), exact however near the place lies, so that the corner between a lit floor and its wall has no dark line. A stopper is read from its blurred copies as wide as the cell is seen from there. The sky is a few dozen cones, each read as wide as it is (with thin ones, smudges were seen on the wall). For a room of three surfaces, 256 cells each, and fields of 128 by 72 places: some 10 million sums a frame, .1 to .2 ms on the L4. The same arithmetic on the CPU, Vulkan and Metal.

### In the renderer

The regular picture raster starts the three pictures at 32 cells along the long side. A surface gets at least eight along the other: a short strip below the horizon can represent a great depth. Only the indirect light of the three exchanges is worked out more coarsely (up to eight cells a side); geometry and visibility are reused when only the lamps move. The unseen walls take the solid angle of each fine cell as two spherical triangles: a centre sample times area fails when the origin is close to a sheet. The last gather is a shared GPU product for each receiver (`engine.field2d`). The same source serves the inline path and the CPU, where it runs lazily. Distant cells are grouped at their light's centroid. Figures keep the constant, vector and symmetric quadratic moments of the clamped cosine, rather than a mean direction. A plane keeps one RGB. Visibility between cells uses the sheet's bilinear mask, not a cone-filtered one: watch for detail lost on thin stoppers.

`WideLight.DISABLED_RoomIntegral` compares interior samples of a room with a lit patch and a round receiver to a plain integral on 320 × 80 and 320 × 120 cells, with extra subdivisions near the corner. Maximum errors in 255ths: wall .751, floor 1.379, figure 1.373. This is a simpler room than the picture with the rug and the window; blockers have separate tests. The panel test compares with 400 × 400 cells: .175 of 255 on a plane, .0091 of the light on a figure between two panels.

Near a crease or a picture held just off a wall, neither a whole source cell nor a single bilinear span of the receiver describes the light. The gather descends into a finer crop of the same direct picture, again where lit cells approach the receiving plane. The receiver uses nested grids there too. Where grids meet, samples on the finer edge interpolate the same chord as the coarser one. The base cells still carry the broad return from further exchanges. When the finer crop has no lit cells at the crease, one subdivision on the receiver suffices. Where a surface ends against another, a grid point beyond the fold takes the limit from the lit side rather than a sample underneath the floor. For a sign it is the footprint of the receiver in the room that decides which lit cells are near, not a fixed number of rows of the sign. Both changes matter when the camera turns.

The graph names a field by the room and receiver, including placement, extent, omissions, gain and paint. Moving just a receiver leaves the other fields available; moving a light or stopper changes the room. In a two-receiver test the first frame, a repeat, a move of one receiver and a move of the light issue 2, 0, 1 and 2 gathers. The places pass installs the field address for this recording only. On a plane without a picture or sky, eight workers take contiguous groups of complete roots of the cell tree; the CPU combines the same partial sums in the same order.

Each dispatch takes a range of probe sites, with the same bound for a field kept on the card and for one drawn within a layer or a card. Pricing includes the longest walk and the total work: the rows of the source trees that a probe can reach from anywhere (nodes of a level are disjoint pieces of one plane, so no more of them open than fit into the disc that one opens from; of 71,816 rows of a lampshade a hand from its wall that promises 4,710 where 3,249 are walked), a check against every other sheet at each, the sky's ways once at each and at sixteen subangles for the few cells of a sheet that can fill .012 of the view, and the second evaluation where a site lies on a grid join. The gather counts as it goes and is held to that price, by the sheet's worker for the rows and by the sheet for the looks at sixteen angles, on both executors alike: past it the walk of that sheet ends, or the sky is asked one way. So the bound of a dispatch holds whatever the numbers of a drawing are. The estimate is what keeps the count from ever being met in a room that is drawn: a plane's row counts for its direction alone, and packed places count from amid what is drawn, so a room far from its layer's origin, or a normal of any length, costs and gives the same. A single site beyond the budget is refused before recording. A source cell's need for more detail is judged by its own extent and distance from the receiver, even if the receiver's probes are already closer together than that distance.

The gather keeps the picture energy E and its energy-weighted mean drawn colour B. Above half the headroom H from the receiver’s shade to B, the channel that would add x instead adds H (1 − H / (4 x)). This keeps the value and slope at the join. On a solid wall the albedo and shade are known. On patterned receivers a sheet mean stands in for the paint (white if unknown), so a bright part of the pattern can exceed the estimate. For a figure, the quadratic approximation to the clamped cosine peaks at 17/16 when a normal looks straight at a ray. The shoulder allows for that peak when estimating x, leaving the unsaturated moments alone. No extra words travel to the card for this shoulder.

At 4K the angled-fold line test, with the patch edge sliding within one source cell, differs by at most .73 of 255 from a direct integral. The .04-wide line facing a wall at .05, .10 and .20 differs by at most .46 from its analytic solid angle. On the drawn room at frame 72, before the shoulder and holding the broad return fixed, direct sums on 2048 × 768 wall cells and 1024 × 736 neon cells gave .24 across the crease and .41 across the visible halo (all three distances).

A tile covered by one opaque form with a solid under its wide light can still go straight to a lit kernel. A far lamp can prepare its border colour there; the *result* of a whole plane is never constant when a room lights it. The CPU placement test on one build host (three paired runs of eight changed frames after the first, medians before → after contact refinement): with the light away from the join, 1.63 → 1.90 ms; the window room, 1.47 → 2.13 ms; with a moving thin sign, 2.48 → 4.55 ms. Repeats took .16–.18 ms. This is the host's placement and exchange, not the cost of shading the film's pixels.

On an L4 at 1080p (19 laps), dividing the walk on a plane cut the median time for all changing fields from .382 to .309 ms. The whole coverage node went from 1.109 to 1.037 ms; a repeat took .730 ms, against .637 and .638 ms without the room light. Measure the gathers with one pair of timestamps (`coverage2d.field_group`), not by adding the individual pass times: independent receivers overlap, and a timestamp that waits for all commands between them serializes their work.

The check with 31 laps, dark / lit / dark (coverage node medians in ms, Vulkan front path on an L4 at 2040 MHz, 1080p): .633 / .730 / .633 when repeated and .636 / 1.040 / .641 when alternating two lamp positions. The light adds .097 and .401 ms respectively; .310 ms of the latter is the gather. These are GPU times, not the time to prepare the room on the host. To repeat, write the pair with `PLD_WIDE_PAIR=1` and `PLD_WIDE_FRAMES` in `WideLight.DISABLED_Frames`, then run `PLD_N5_ARM=front pld-n5-compose-times` with `:1080:repeat` or `:1080:alternate=room1.wire` and the corresponding dark brackets. Check the clock throughout: in the 2160p portion of this run it fell as low as 210 MHz between frames, making a subtraction across the three arms meaningless.

For 4K, shorter separate brackets held the clock through each comparison. Nine laps each, same fixture and GPU: 1.954 / 2.382 / 1.956 ms on a repeat (+.426), 1.955 / 2.619 / 1.957 ms with a moving lamp (+.663, including .312 gathering). The next gain is in shading the pixels, not in keeping more fields: on a repeat, the levels pass alone rose from 1.336 to 1.705 ms, .369 of the .426 ms. Try sharing the plane's interpolation weights across a tile, checking the result against the CPU along the fine edges as well as in the interior.

The sheet raster turns with the vanishing line and clips there before laying out the grid. A light’s bounds take the group fades into account: the bounds are averaged over the last code of relative opacity, so the reach of a distant part falls continuously to zero without shrinking a whole picture that fades as one. At a corner one cell can hide almost half the sky. The gather integrates the missing sky over subdivisions of the angle itself, not the colour along the ray to the cell’s centre (a dashed line below a wall before this change).

## What must be true at the end

- Each script draws, on Vulkan, Metal and the CPU alike; every number and object animates, and each frame is right alone.
- **Against a real one:** script 1's wall, floor and figure are within 2 of 255 of the sum over all ways with 100 times as many cells; a figure between two patches, one beside a single small one, and one under an even sky within .04 of the light. No cell, ring or row of dots is seen in a slow move of the lamp or of who stands there, at 4K.
- A patch that touches the wall's foot lights the wall without a gap; one that is made larger, or moved, changes the light in proportion.
- The light is the same with the floor in one path or in a hundred, with a clear part added to a surface, and with another room beside it; and it goes on evenly as a surface, a screen or a walker fades, and as one walks past before and behind a sign.
- A man under a sky alone has form; the ground under his shoes is darker, and under a box that lies on it.
- A film with no lit ground, no such lamp, has the same bytes and the same time. A room as in script 1 costs no more than .3 ms at 4K on the L4 over the same without.
- palladion-architecture-design has the pictures and agrees to `closed` and to the default being on, and has chosen four.

## Left for later, and kept possible

- A paint per row of `Copies`: the field a figure reads must follow its row's placement in the room. Today all rows share one prepared paint, so a receiver under `Copies` is refused. All rows can shine as one picture, with one share; selecting a prototype as a giver is refused. A scene view in a giver is refused too: a picture's own raster can read an image or a film but not what another camera draws.
- A surface that changes as one shape gives its light on the way too: the picture that is bent has the same three pictures made of what is in it. Each drawing in it keeps its own share and plane (`WideSurface.within`), whatever carries the picture; what lies on another plane is no part of this one's. The room is that of its ground in the layer where it is drawn, begun by what lands there if nothing was lit on that ground before. Its places in the room are those of the drawing at rest, for what it takes as for lamps.
- Figures as givers: a red dress on a white wall.
- A form that isn't flat as a giver (a vault, a lampshade): it is cut into planes.
- The haze that `set_glow` draws round a sign, in the light the sign gives: by itself that is the sign's own colours, and `strength=` says the rest.
- Air: a shaft of light between the window and the patch, glow round a sign in fog. The field is worked out over surfaces; over sheets that stand in the air it is the same sum.
- Between layers of the world: a room is what is painted on one ground in one layer ([what is refused there](2026-12-28-c2-plane-light.md)). Drawings on C4's planes, and solids and drawings that light one another: a giver is a picture on a plane in space, whoever drew it.
