# Light that drawn things give: lit floors, screens, the sky (C2)

Child of `C2`, on `2026-12-26-c2-ground.md` (planes in the space that the picture shows), which left it as "what a bright patch gives back to the room". Written by `C2-shapes-svg`, 2026-12-27, before it is built, after a trial in numpy on frames of the engine's own (`~/.local/share/c2-given-light/`).

## Purpose

A dark room with one window is lit by a patch of sun on its floor. The wall behind it glows, a dress beside it is red from below, the far corner stays blue. Today our patch is a bright drawing on a floor, and all that the lamp doesn't meet has the one flat colour of its shade: the wall is even from corner to corner. In the same way a television, a neon sign, a fire and a sunset are drawn bright and light nothing, and under a grey sky, where no lamp is, a figure has no form at all.

All of these are light from something wide. A lamp of ours is a point or a direction.

**The primitive: light that comes from what is drawn.** A picture that stands somewhere in the space shines, by its colours, on whatever is lit there; so does the sky, or a room's unseen walls, from wherever nothing stands. At each place that is worked out as how much arrives, in which colour and from which way, and the thing there takes it by its form and its brush marks as it takes a lamp's.

What it opens: rooms lit by a window's patch, with the floor's colour on the wall and under a chin; a screen's film on a face, changing with it; neon on a wet street; a fire that is drawn and lights the camp; a lit doorway; stained glass that colours the air of a church; overcast days, dusk and shade under trees, where all form comes from the sky; the soft dark under whatever stands or lies on a table, from every side at once. It is what most of a painted background's light is.

What bounds it: what gives light is flat, a picture in a plane. Light goes on between flat surfaces and falls on figures; a figure gives none back in the first build, though nothing stands against it (it is a picture in a sheet). It comes softly: a mirror's image and a glint are other things. Edges of its shadows are as soft as what gives it is wide, and no sharper than a cell of its picture.

## Scripts

```python
# 1. The dark room. Nothing is said: whatever is lit on one ground gives light to the rest.
ground = P.Ground(-2.6, horizon=.9)
P.VGroup(wall, floor, rug).set_light(sun, form={BOARDS: ground, RUG: ground, PLASTER: ground.wall(-1.1)}, casts=girl)
girl.set_light(sun)
scene.play(sun.direction.animate.set_value((.2, .7, .4)), run_time=6)        # the glow goes with the patch
rug.light.gives.set_value(0)                                                 # by hand: how much this one gives back

# 2. A film on a television, on a face and on the floor before it.
tv = P.Lamp(picture=screen)
P.VGroup(floor, wall).set_light(tv, form={BOARDS: ground, PLASTER: ground.wall(-1.1)}, casts=boy)
boy.set_light(tv)
scene.play(P.FadeTransform(screen[0], screen[1]))                            # red goes over to blue on him as well

# 3. A neon sign over a wet street.
neon = P.Lamp(picture=sign, away=street.wall(.4), strength=2)
pavement.set_light(neon, form=street, casts=walker)

# 4. A grey day: no lamp at all.
day = P.Lamp(sky=("#c9d6e6", "#8f9aa6"))                                     # from above, and from the horizon
field.set_light(day, form=meadow, casts=[cow, barn, tree])
cow.set_light(day)

# 5. Evening: the sun behind her, the sky blue above and orange where it goes down.
dusk = P.Lamp(sky=P.Sky(...))
girl.set_light(sun, dusk)
```

## The words

- **Lit surfaces give light back by themselves**, to whatever else is lit in the same space: `set_light(gives=1)`, a tracker (`floor.light.gives`), 0 for none. 1 is not what a surface of that colour would give back of the light *as it is drawn*: a drawing holds the sun's patch under white, where in a real room it is ten times and more too bright for the eye that sees the corner. With the drawn light alone the glow is hardly seen (trial: a wall goes from .038 to .045). So 1 stands for eight times that, a number for palladion-architecture-design's eye beside 1, 4 and 16.
- **What isn't drawn** of a room gives light too: the walls beside us and behind us, the ceiling. `P.Ground(closed=.5)` says how much of what falls on the room they give back, spread evenly over all that nothing drawn fills; .5 by itself where a wall of that ground is lit, 0 where there is none, as outdoors. It is what lights the floor beside the patch.
- **`P.Lamp(picture=screen)`**: a lamp that is what is drawn there, with its colours, its size and its place, now and as they change. It stands where it is drawn: in the plane of the picture, on the ground it is said to stand on (`stand_on`), or in a surface (`away=ground.wall(...)`), and shines to both sides. It is `strength` times as bright as it is drawn. The same word is kept for a panel of solids that shows a picture (C3's class).
- **`P.Lamp(sky=...)`**: light from all round, as far as nothing stands in the way: one colour, a pair (above, at the horizon), or a `P.Sky`. Without a ground it is above us in the picture.
- These are lamps in every other way: first in the list or not, `strength`, `share=`, `shade=`, strokes. A figure lit by one alone is modelled softly by it. A border of light that a painter would cut (`edge=`, `torn=`) comes back as what shines is small and near, and there is none under a sky.
- `casts=` and `clear` work as they do. What stands in the way of wide light takes the part of it that it covers.

## The engine

**A lamp of a third kind, `FormLampKind.Wide`**, lists what shines and what stands in its way:

- *givers*: a `SoftPicture`, the plane it lies in with the rows by which that is drawn (`FormCaster.stands`, the same Form), a gain, and for light that goes on a second picture, the surface's own colours;
- *a sky*: colours by how far a way points up, and `closed`, the share of the givers' mean that comes from where nothing is;
- *stoppers*: sheets, as `FormCaster` has them, by their pictures.

**A picture of a node may be of one part of it**: as now, all of it; *its base*, each lit form in it by its surface alone; or *what its lamps give it*, in linear light: what it shows less what it shows where no light is, the light of lamps of this kind left out. The last breaks the circle: light goes on by the sums below and never by drawing a thing twice.

**The field.** For a lit thing `T` and such a lamp, each place `P` of the sheet or plane that `T` lies in has, for each of red, green and blue,

    E = sum over givers, over their area:  B cos' V / (pi r^2) dA  +  the sky's part          D = the same with the way to it

`B` what is given there, `cos'` how it is turned to `P`, `V` how much of the way is free. On a plane, whose normal is one, it is the light that arrives, `cos` in the sum and `D` not needed. On a form with the normal `n`, with `d = |D|`, `s = d / E`, `h = (1 + n . D / d) / 2`, `p = 1 + 2 s`, `a = (1 - s) / (1 + s)`:

    light = E (a + (1 - a) (p + 1) h^p) / 4

which is the even light of all round for `s = 0` and `max(n . D, 0)`'s square root of a border for one point; in the trial it is off from the sum itself by .02 of the light at most places of a figure beside the patch. `n` is read as every light reads it, by the strokes. The surface shows `base x light` more than it did.

**Light that goes on.** Before that, the givers that have colours give to one another: what arrives at each, times its colours, is given again, three times over (the fourth added .5 % in the trial).

*Advisory, how it can be made.* The field is smooth, so it is worked out in few places and read between them; what is given is summed in cells of a small copy of the picture, the drawing's own cells, which are small near us and large at the horizon. A cell is a four-cornered plane of one light: its sum has Lambert's closed form (a term for each side), exact however near the place lies, so that the corner between a lit floor and its wall has no dark line. A stopper is read from its blurred copies as wide as the cell is seen from there. The sky is a few dozen cones. For a room of three surfaces, 256 cells each, and fields of 128 by 72 places: some 10 million sums a frame, .1 to .2 ms on the L4. The same arithmetic on the CPU, Vulkan and Metal.

## What must be true at the end

- Each script draws, on Vulkan, Metal and the CPU alike; every number and object animates, and each frame is right alone.
- **Against a real one:** script 1's wall, floor and figure are within 2 of 255 of a sum over 100 times as many cells and ways, and no cell, ring or row of dots is seen in a slow move of the lamp or of who stands there, at 4K.
- A patch that touches the wall's foot lights the wall without a gap; one that is made larger, or moved, changes the light in proportion.
- A man under a sky alone has form; the ground under his shoes is darker, and under a box that lies on it.
- A film with no such light has the same bytes and the same time. A room as in script 1 costs no more than .3 ms at 4K on the L4 over the same without.
- palladion-architecture-design has the pictures and the say on `gives`, `closed` and the default being on.

## Left for later, and kept possible

- Figures as givers: a red dress on a white wall.
- A form that isn't flat as a giver (a vault, a lampshade): it is cut into planes.
- Air: a shaft of light between the window and the patch, glow round a sign in fog. The field is worked out over surfaces; over sheets that stand in the air it is the same sum.
- Drawings on C4's planes, and solids and drawings that light one another: a giver is a picture on a plane in space, whoever drew it.
