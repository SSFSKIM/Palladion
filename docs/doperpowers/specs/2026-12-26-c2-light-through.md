# Light through a window, behind leaves, into a hollow: what an author writes (C2)

Child of `C2`, beside `2026-12-24-c2-light-authoring.md` (the words of a lamp) and `2026-12-24-c2-form-light-design.md` (the engine). Written by `C2-shapes-svg`, 2026-12-26, before it was built; built the same day on `c2/light-through`, and brought up to that. The engine's half is `C2-rigs`' branch `c2/own-shadows`: a flat thing takes a lamp's light by its picture (`FormCaster.picture`).

## Purpose

Light in films has a shape. A window lies across a room and bends over the man who stands in it; blinds stripe a face; sun comes down through leaves that move. Nothing in the frame has to show the window. Today a lamp of ours reaches everything alike, and only the parts of a figure stand in its way.

**The primitive:** a drawing of any kind stands between a lamp and all that the lamp lights, and light goes through where it is, or where it isn't. It opens windows, blinds, foliage, a grille, a lantern's cut sides, a slit, a cloud's shadow over a town, water's net of light on a wall, a projector's slide, a curtain of rain. What bounds it: the drawing is as flat as paper and at one distance; what a wall and a floor get is two lamps' or two drawings' work; coloured glass came after the first build (below).

## Scripts

```python
# 1. The moon through a window, on a wall and on the man before it.
panes = P.VGroup(*(P.Square(.9, fill_opacity=1) for _ in range(6))).arrange_in_grid(3, 2, buff=.15).apply_matrix([[1, .25], [0, 1]])
moon = P.Lamp(direction=(-.8, .5, .5), color="#7fa4ff", through=panes)
room = P.Rectangle(width=14, height=8, fill_color="#6b5a4a", fill_opacity=1)
room.set_light(moon, form=P.Flat(-1.5))              # a wall, a unit and a half behind the man
man.set_light(moon)
scene.play(moon.direction.animate.set_value((-.3, .5, .7)), run_time=6)       # the light wanders through the room

# 2. Blinds that close over a face.
gaps = P.VGroup(*(P.Rectangle(width=8, height=.22, fill_opacity=1) for _ in range(12))).arrange(P.DOWN, buff=.2)
street = P.Lamp(direction=(.6, .2, .6), color="#ffb45e", through=gaps)
face.set_light(street)
scene.play(*(g.animate.stretch(.05, 1) for g in gaps))

# 3. Sun behind leaves in the wind.
sun = P.Lamp(direction=(-.4, .8, .6), color="#ffe2a8", behind=leaves.copy())   # an SVG of a branch, a group, anything drawn; the leaves are seen too
for k, leaf in enumerate([*leaves, *sun.behind]):
    leaf.always.rotate(.12 * X.sin(1.7 * P.time() + k % len(leaves)))
girl.set_light(sun)

# 4. A lantern that swings: its bars go over the walls.
flame = P.Lamp(wick, front=.6, reach=5, behind=bars)
cellar.set_light(flame, form=P.Flat(-2))

# 5. A mouth, a niche, a pot's opening.
niche.set_light(flame, form=P.Hollow(.8))
pot.set_light(flame, form={"#3a2418": P.Hollow(1.2)})       # the dark ellipse is its opening
```

## The words

- **`through=` and `behind=` belong to the lamp.** Its light comes only where `through` covers, and doesn't come where `behind` covers. Both may be given: a window with a tree before it. A window is said by its panes, leaves by themselves, so nobody has to draw the opposite of what they mean.
- **What is given stands at its own place, and light goes through it there** (said so with C3, that it holds for solids too). In a picture that place is the picture's plane: it is drawn where its light falls, as the lamp stands when the film begins. So an author places the patch of light, which is what a shot is about, and not a window somewhere outside of the frame. The rest follows. On a form it bends over what is nearer or farther, on a wall behind it lies farther along, and as the lamp moves it wanders.
- **How far away it stands** (`away=`) decides only how fast it wanders as the lamp moves: half of the way to a near lamp, as far as the drawing is wide for a far one. It is for pictures, where a thing has no depth of its own; a lamp for solids refuses it and names the drawing's place.
- **How soft its edge is** (`soft=`, a tracker of the lamp's) is a share of how thick its shapes are, .12 by itself, on the picture's plane, and wider on a wall behind as that lies farther from the drawing; the edge of a cone's light can be said by the same word. Leaves are crisper than a window in units, and alike beside their size.
- **A hard edge** (`soft=0`) is as sharp as a drawn shape's, in a window of any size. A picture that is sharper than a thousandth of its size has cells of its own space as large as what the frame's pixels read of it asks for, between .71 and .84 of a pixel (`place_coverage`): its edge is then a little over a pixel wide, and a slat as narrow as a pixel keeps its light as it moves. The cells' size goes in steps of a quarter of an octave, so a camera that comes nearer has the picture made anew once in a while and not on every frame. One picture takes 2^24 cells at the most, in colour half of that: of a larger one what the frame reads is made, and what fills a frame of 2160 lines has cells up to a whole pixel, in colour up to 1.4.
- It is the lamp's from then on, as a mask is its layer's: `lamp.through` and `lamp.behind` move, grow and fade by the ordinary means, and it isn't seen. What should be seen too is given as a copy. Panes that fade out let no more light through, and leaves that fade out let it by.
- What is left of a lamp's light in the dark part is nothing: the shade's own light and the other lamps are what one sees there. A shadow of `set_light(shadow=.9)` is another thing, and unchanged.
- `P.Lamp` for solids will have the same two words with the same meaning (3d-light's lamps cast a real one's shadow already, and what is given here is the one that isn't in the scene).

**`P.Flat(height=0)`** is the form of a wall, a floor, a sheet of paper: level, so high over the picture or behind it. Without it a rectangle swells like a cushion, and the light through a window lies on it as on one. Its borders are calm unless its stuff is said: brush marks are as large as what they are on, and a wall's would tear up what falls on it. A wall that is lit in one group with what stands before it is no part of that body.

**`P.Hollow(depth)`** is the form of an opening: what is drawn goes in there, so deep, with a floor that is round. Two things follow from the depth and the opening's half width `w`, and nothing is typed for them:

- its rim throws its shadow into it, from the side of each lamp (its own outline turned over, `depth` above the floor);
- light from all round, and a lamp's as far as it is a broad one, comes in only through the opening: `w^2 / (w^2 + depth^2)` of it reaches the middle of a round one's floor, and for any other shape what the opening is of all that the place there looks out on. That takes the place of a number an author would guess for `set_light(share=)`, which counts instead where it is said.

What lies wholly on a hollow and is drawn after it in the same drawing is in it, and takes both from it.

**A mouth.** Tried on a laughing head under a lamp that goes round it: the lips' shadow alone leaves the inside too light when the lamp looks into the mouth, and the shares alone (.4, .5, .7 for the inside, the tongue and the teeth) leave out the shadow that the lower lip throws on the tongue. So the shares stay the numbers that are said, and the depth follows from each by the formula above turned round, by half of how wide the mouth opens: each part takes the lips' shadow from that high. Not in a drawing seen from the side, where the mouth is open to the front.

**A thing that capsules can't hold** needs no word. A part or what `casts=` names throws its shadow by up to eight capsules in its outline. Where these leave more than a little of it bare, or fill what is open in it, as with a fern, a railing, a hand with spread fingers or a wheel, it throws its own picture instead: where the capsules differ from it by more than .35 of its area (a triangle's by .23, a hand's with its fingers spread by .4, a fern's by .8). It lies .04 of its size over what is under it. A limb of a figure keeps its capsules, since they bend with it.

## Coloured glass (`c2/glass`)

`through=` with a drawing of several colours is what an author will try first (palladion-architecture-design). No field of the package: a caster that names a `lamp` and is `inverse` may name a picture that isn't tinted, and its colours filter that lamp.

- At a place the picture gives a colour `c` and an alpha `a`, premultiplied and encoded. As without colours, `a` of the light comes through; and of what comes each channel is less by `g = c / a`, the glass's own colour there. Several such things one after another multiply.
- **What is less is what the lamp adds, not what is there without it:** a lit place is mixed from its shade to its light, and glass takes `g` of that mixing, red, green and blue each. So red glass turns a wall red where the lamp falls and never darkens its shade, for a light by the paint's own colour, for one by a palette and for one that adds alike. (The first design multiplied the lit colour; under red glass that made a blue wall darker than its shade.)
- The picture is drawn with its colours, each lit form in it by its surface alone, as in one that is tinted; so it may be of the user itself. Its blur mixes in linear light, so that red beside green meets in yellow and not in mud. Alpha alone keeps the cells and the read it had. Which of the two is one bit of the flat thing's words.
- In Python: the picture is tinted where all that is drawn is one grey throughout, white among them (a pane's own white is no colour, and black panes are panes), and has its colours else, as where a colour is animated or a paint fills it. `behind=` is always tinted.
- **What stands higher than the drawing** (a head that pokes through its blinds, as `away=` is less than the form is high) takes the pattern straight from above, where before it took all the light and a hard line lay round it: for a thing that takes one lamp and stands above 0, a place's way to it is never less than nothing. An opening's rim, at 0, leaves alone what comes out of it.

**The primitive:** a lamp's light has a picture. It opens stained glass, a slide or film projector, stage gels and patterns, light under water in its colours, a lantern of coloured paper, the glow of a screen on a face. What bounds it: glass takes light and gives none, one drawing is at one distance, and a thing's own cast shadow has no colours yet (a bottle that stands on the table: it would be a caster that is no inverse, with a word for how clear it is).

## Not in the first build

- An edge that grows softer within one deep form: each figure and each wall has one softness, by how far its middle lies from the drawing.
- One drawing that breaks over a wall and a floor. Two lamps, each with its own drawing.

## What must be true at the end

- Each script draws, on both GPUs and on the CPU, alike; every number and object in it animates, and each frame is right when drawn alone.
- As the lamp stands at the beginning, the patch on a `P.Flat()` is the drawing given, to within its soft edge.
- A lamp with neither word costs nothing, and one with them one read of a picture for each part it lights.
- The mouth, the niche and the pot are looked at beside `share`'s pictures; palladion-architecture-design has the pictures and the default's say.
