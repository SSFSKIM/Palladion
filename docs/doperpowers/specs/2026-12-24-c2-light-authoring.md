# Lighting a drawing: what an author writes (C2, author's half)

Child of `C2`, beside `2026-12-24-c2-form-light-design.md`, which has the engine's half and every formula. Written by `C2-shapes-svg`, 2026-12-24, before it is built. `C2-rigs` gives the forms a rig knows.

## Purpose

An author draws flat shapes in flat colours, says where a lamp is, and has a lit painting whose light moves with the lamp and the figure. One word must be enough for any drawing: a bird, a pot, an imported SVG. Everything the word decides can then be said by hand. Tried in numpy on three flat drawings (a bird, a pot with leaves, a head) under a lamp with a moon, a sun with a blue sky, and two neon tubes: the one word gave a painted look for all nine, with nothing typed for any of them.

## The words

```python
flame = P.Lamp(candle, front=1.5, reach=4)                       # follows the candle, that far in front of the picture
moon = P.Lamp(direction=(-.8, .5, .3), color="#5989ff")          # far: where its light comes from
fox.set_light(flame, moon)                                       # a shape, a group, an artwork

scene.play(candle.animate.shift(2*P.RIGHT), flame.front.animate.set_value(.6))
scene.play(fox.light.more.animate.set_value(.3))                 # the light comes further round, as when he steps up to it
```

- The first lamp is the key. It gives three borders, from shade through a warm seam into light and hot light. Each other lamp gives one, under the key's.
- `front`, `reach` and `strength` of a lamp are trackers; its colour is set and animated as any colour. A lamp is seen only through what it lights: draw the flame yourself.
- `shade=` is the colour of what no lamp reaches. `edge=` is how wide the borders are and `grain=` how rough. `fox.light.more` and `fox.light.edge` are trackers: `more` moves all the borders of a part at once, in the form light's own measure (-1 to 1).
- `set_light(None)` takes the light away. A part of a lit group can have a light of its own, or none: an eye, a flame.
- A fold, a blush or a wash drawn as a shape of its own is lit with what it lies on.

By hand:

```python
form = P.Form(P.Ball(skull, .5), P.Capsule(chin, nose, (.2, .08), height=(.3, .5)), P.Dent(left_eye, .12, .1), melt=.06)
face.set_light(flame, moon, form=form, palette=P.Palette(shade="#46263f", seam="#b23f1e", light="#ea8a42", hot="#ffc684"))
```

- A piece's place is a point or an object (a joint, a mark), and pieces that name one place share it. Radii, heights and `melt` take numbers or trackers.
- `form=` on a group is one form for all of its shapes.

## What the one word decides

**The form.** A shape's outline is swelled: the height is the root of the solution of `lap u = -4` with 0 on the outline, which is a ball for a disc and a smooth cushion for anything else. In a group, each shape has the group's whole outline swelled, and a share of its own on top: with its own alone every part is a separate cushion, and with the group's alone a wing has no edge. The share is .45 for a part whose swell is .3 as high as the whole's or more, and falls smoothly to nothing at .06, so that lips and eyes take the light of the face they are on. A limb of a rig has the capsules of its bones.

**The colours** come from the shape's own colour `b`, at each place of a gradient or a picture that place's, the lamp's `E` and the shade's `A`, all in linear light:

    shade  A (b + .16 s)       seam  .42 E^2.06 (b + .08 s)
    light  .9 E (b + .08 s)    hot   min(2.4 E^1.7 (.88 b + .12 s), 1)     another lamp   .7 E (b + .5 s)
    s = min(1, Y(b) / .05)^2

This is a lamp shining on a colour with a little sheen; the seam is the lamp's colour taken twice. What is nearly black has no sheen (`s`, by its luminance `Y`): an eye, a line or a boot stays the darkest thing in the figure. The numbers were fitted to the painter's own palettes for skin, cloth and a dark cloak in the scholar's shot: twelve colours, off by .034 on average in OKLab, about what a painter's hand varies. A lamp of another colour then needs no new palette. `P.Palette` replaces them for one shape of one colour. The engine works them out (`FormPaint.base`, `FormLight.on_base` on the engine's page), so the package has the lamp's colour once, whatever it lights, and a lamp that changes colour is one clip.

**The strokes** are one image of brush marks made in the SDK for each body, all its stuffs alike. The marks are flat dabs, about three times as long as wide, each of one number for the grain, and run along the outlines near by (their structure tensor, an outline counting the less the farther it is, about with the fourth power of the distance; where nothing is near, as a hand slants). So round the end of a limb they turn with it from half the limb's width on, though its two sides are longer, and on a large body the marks round each fold and limb go with that. The largest are about four times as long as wide: where a whole mark lies on one side of a border, that is what leaves a few lit strokes well inside the shade. What later marks leave of one is never narrower than a five hundredth of the brush's size (`THIN`): a sliver would be a line of the light at a middle far off. Folds and lines that are lit with a body are parts of it, and have its marks. They were laid along the form's lines of one height at first, with fine hairs for the grain: borders looked like fur, with a fingerprint's swirl where the form is round. The hairs are left as `stuff="fur"`. A mark of which later ones leave but a speck goes to the marks beside it, as slivers do, and so does a place that none has covered. At its rim a mark is of its own number alone, without what its bristles add.

**What is painted on a head** (eyes, brows, a mouth) is lit by the heights of all the head, not by a cutting of them over the place it had when it was lit: a mouth that opened past that place was level there, and a straight edge of light stood in it.

The brush is as large as the root of the body's size times the figure's: a hand is painted with a smaller one than the coat, but not one as much smaller as it is. The image has 1400 pixels to that size, or as many as a 4K frame shows of it where that is fewer: in the largest that the film shows of it, its own size and the camera's taken together, where plays begin and end, between them, and evenly over the film (`light/largest.py`, once every clip is written); and in a `P.View` as much larger as that enlarges it. A size that can't be known then, one that a spring moves or that is another object's box, counts as the film begins and as the script's plays leave it, under the nearest frame the camera had at the end of a play. The engine reads it between its pixels, so that thin lines appear between two marks on a steep form: fewer pixels draw them wider, and 480 showed at 4K. Where borders are torn it is read at the pixel a place lies in, so that a mark ends where it ends, and 640 then showed as steps on the marks' ends.

Such an image is stored as it is, four bytes a pixel: 23.6 MB for a body that fills a 4K frame, and the scholar's film grew from 109 to 131 MB. Its rows' differences packed by zlib are 4.3 MB, without loss. What that needs is a resource that a container holds packed and that is unpacked where the package is opened, so that every reader has the bytes it has now: a flag and the unpacked size in the container's table (`container.h`, `container.py`, `pld-ir`), no change to the schema of the nodes, and 20 ms a body when a film is opened. Smaller still would be the marks themselves, 10,000 of about seven numbers for a body, laid down as the package is opened; but that is the SDK's drawing of them a second time in the engine, to the bit.

**A stuff** (`stuff="skin"`, "hair", "cloth", "fur") is how wide the borders are, how rough, how far they go along the marks, and how much they end in whole ones (`FormPaint.torn`, the engine's page). The numbers are the painter's in the scholar's shot: marks shift the light by .20 on skin, .72 on hair and .80 on cloth, and the light's border is .30, .24 and .20 wide. Without one it is between skin and hair, which does for a coat and an arm. Skin tears half as much as cloth and hair do. `edge=`, `grain=`, `brush=` and `torn=` are factors on it; where borders are torn whole, a mark's number counts for .45 more, so that they break up as far as they did when they were soft. `stuff=`, `palette=` and `form=` may each be one for every colour of a drawing, so that a man of six stuffs is one body with one image.

**A far lamp that isn't the first** also gives a thin edge, where the form turns away from who looks (the engine's `rim_from`, `rim_to`), its colour the lamp's other light a little brighter: `.98 E^.95 (b + .54 s)`.

## Where a form lies

A group is one body, as it stands when it is lit. A part that will move in front of the rest is lit by itself.

A form is in the coordinates of what `set_light` was called on. Typed places stay on it as it moves; a place that is an object is taken into those coordinates at every instant. A shape inside a group has the group's form through its own fixed place in it, so a part that an author moves inside a lit group takes its piece of the form along.

## The shadow of one part on another

`shadow=` is how much of the near lamps the parts take from one another (the engine page's section 4). It is .9 by itself (palladion-architecture-design, 2026-12-25, for the owner to turn round): without it a figure is lit in pieces, in a flat style too. What an author would have to say for it is found:

- **Who throws one:** the members of what is lit, each as one, on what was drawn before it. A head doesn't darken itself, for its shapes are one thing. A member of one shape that lies wholly on what is below it is a marking and throws none, nor does what is as thin as a line. `casts=` says it by hand, and may name what isn't lit with the drawing: a staff, or an arm that is lit by itself.
- **On a figure:** each limb, a head with all that is drawn on it, and whatever else goes by itself is one thing. Its capsules are of its whole outline and bend with it, cut into pieces where a limb bends, and it lies on whatever it is moved before: the engine measures how high that is under each capsule at every instant (`FormCaster.lies`). A sleeve before the chest, then before the face, has the right shadow on both, with nothing said.
- **With what body:** the fewest capsules in each outline, up to eight, that leave nothing bare thicker than .22 of its thickest. A bar is one, a bent arm three. More of them fill it better and look worse: one that only fills a corner throws a finger beside the limb's shadow. Coarser, a wrist lets light through.
- **How high:** a part lies on the form of what is under it, on the highest within its own thickness, and is as high over that as its outline swells. On the common swell of the whole drawing an arm is sunk in the coat and throws nothing; where the coat ends a neck would sink with it, and throw a torn edge.
- **How far:** 3 of the thickest radius, which in a drawing reaches into the dark side; shorter, a lit strip is left between the two. Its edge begins crisp and grows by a quarter of the way.

A lamp that a hand holds is let by the hand and by what else it touches; the engine does that.

## How much of the light reaches a part

`mouth.set_light(share=.4)`: the inside of a mouth, a cave, a room behind a window, what is under a cloak. A form says how a place is turned to the lamp and `casts=` what stands before it; neither says that a part lies in a hollow, into which little light finds its way from any side. In the flat drawing that is a dark colour, and light undid it: an open mouth was as bright as the cheeks.

- It is said of the part, not of the light: with no lamp named, before or after the figure is lit, and kept when it is lit anew. `Face` says it of its own mouth, .4 inside, .5 for the tongue and .7 for the teeth (tried at .35, .6 and 1 on the boy's face with a lamp passing).
- What is said of one shape and what is said of a figure or a group are two numbers, and count one times the other: a face under a hood keeps the dark of its mouth.
- It is a factor on the gain of every lamp, as if each were weaker there: hot light goes first, then the light, the seam last. A factor on how much each covers would only have made all three thinner.
- The shade is darker too, down to `HOLLOW` = .4 of itself where none of the lamps' light comes: what lights a shade comes from all round, and a hollow sees little of that. Without it a mouth on the dark side was as light as the cheek.
- Above 1 it takes more light than the rest, and the shade stays.

A later form could work the share out: a hollow of a depth that the author says, whose own rim takes the lamp from the near side and leaves the far wall lit, moving as the lamp moves. It needs one more reading of the shape's own picture of heights where the way to the lamp leaves the hollow, in the engine. For eyes' sockets, arches, windows and caves that is worth having; for a mouth the number does.

## Not yet

Refused by name, or left flat with a warning in a lit group:

- **Text**, and a shape that turns into another (after `c3/core-shape`).

## What must be true at the end

- Each script above draws, on both GPUs and on the CPU, and each number that a tracker holds animates and is right in a frame drawn alone.
- The scholar's parts, with his palettes and forms typed by hand through these words, are the engine page's own picture of him.
- A drawing nobody here has seen, under a lamp of an unusual colour, looks painted after `set_light(lamp)` alone. The held-out shot judges it.
