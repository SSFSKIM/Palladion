# Notes, as it happened

## The plan and the first pictures (26 December)

- `out/` gives a bare python script no way to know where it should write but the `--out` that the runner adds. I read it from `sys.argv` in `art/room.py`.
- No PIL on the machine that runs the scripts, only numpy. I wrote the PNG by hand (zlib). Nothing in the guide says which packages are there.
- **A picture standing in the world.** I wanted a blurred workshop behind the pot. `P.InWorld(P.ImageMobject(...))`, which is the natural reading of "puts a flat thing into the scene itself", stops: `PAINT_UNSUPPORTED: node 8 (Path2D)'s fill paint is an image on an in-world card, which is not drawn yet`. An `ImagePaint` on a 3D surface is lit by the lamps, and I want it to shine by itself, with a window brighter than white. Way round: a surface shader of eight lines that samples the picture and returns `.emitting(...)`. The guide has no word for "a 3D thing that shows its picture as it is".
- **No lens blur with solids**, as the guide says. So the room is blurred when it is made (a disc by Fourier transform, in linear light), and looks right.
- `P.VGroup(cylinder, torus)`: refused, "You can try adding this value into a Group instead". Clear, the guide only ever shows VGroup.
- `P.Sphere(.16)`: `TypeError: center: a point of 2 or 3 numbers`. `Cylinder(.35, 8)` and `Circle(.5)` take their size first, `Sphere` its centre. `radius=` it is.
- `P.SolidOfRevolution(profile, angle=...)` with a polygon of about 100 corners made the pot at the first try: whole, half open, with its cut faces. With a `material=` that tells a cut face from a skin by the direction it looks in the thing's own space, the cut is fresh clay by itself. Very good.
- `scene.image(...)`, which I need for the first picture of a clip, wants a `model`, and neither the guide nor the docstring names one. I leave the choice to whoever buys it.
- **See-through slices.** I wanted the discs as blue glass, so that one sees the wall behind them. With all twelve `P.Cylinder(..., opacity=.6)` standing in the opened pot the engine dies on the one frame, each time I tried it (3 of 3): `palladiond pid ... went away while running job frame; not run again: it was the replay of a run that palladiond pid ... went away running`. No line of my script is named. One disc see-through and eleven solid draws in 20 s. Twelve equal cylinders, see-through, in the same pot and light draw too, so it is not the number alone; I did not find the cause. The case is `faults/glass_slices/scene.py`. In the film the discs are solid, which reads better anyway: they stand out in front of the half wall. For the water and the glass cylinder I'll need two or three see-through things at once and must test that early.
- A disc made with `P.SolidOfRevolution` and a broken edge (four points) reads far better than `P.Cylinder`: the edge catches the light. `Box` has `bevel=`, `Cylinder` has none.
- `P.Curve3D(..., stroke_width=)` is refused; its word is `thickness`, a radius in the scene's units. Lines throw shadows by default: the axis drew a dark wedge on every disc until `casts_shadows=False`. The guide says neither.
- `scene.camera.roll = -90°` lays the pot down without touching its light. At the first try, and it is just what the film needs.
- At the edge of the cut wall, on the right, there are single bright pixels in a row (still 2, near the shoulder). Not yet solved.
- The first draft of the gap's rings was yellow, which is the radius's colour in this film. They will be rose.
- A run took from 10 to 240 s for the same kind of picture; the machine is shared.

## Building the film

- **My own slip:** on the first rough run of `stacks` I passed `--storyboard --every 3`, though the order of work says not before the first complete draft. I deleted what it made without opening it, and look at sheets, strips and videos until then.
- `P.Copies(lambda r: P.Cylinder(material=my_shader), ...)`: `NOT_DRAWN_YET: ... wears a package's shader below Copies, and only surfaces of the engine's own material can be copied yet`. I wanted the plates as copies in one glassy material. Way round, and better: a whole stack is one `ParametricSurface` whose profile is read from `X.SampledTable(..., corners=True)`, with four entries a plate. Its radii can go from one stack's to the next one's by a value.
- With `corners=True` such a surface is still shaded round at its folds: the rims of the plates looked like beads. The guide says "folded at each entry". I work the sharp normal out in my shader from `at.flatNormal` and the changes of `at.own` and `at.position`. That took an hour's thought and shouldn't be needed.
- A shader is looked for beside the file whose line makes it, so a test in `tests/` can't name `shaders/x.slang`. It works when a function in `look.py` makes it.
- **The drawn pot into the photograph.** `ISurfaceMaterial` with `Tex2D` fields gave me the photographed clay, wheel, room and table. A `Tex2D` hands back the picture's own numbers, not linear light: first everything was pale. `linear(...)` round each sample cures it. The guide says colours are linear but not that samples aren't.
- The room and the table are an `IPaintedSurface` with `shown(...)` and `lamps = 0`: the photograph appears exactly as it is, whatever the scene's look. The table is cut out of real1.png by projecting it back from the first camera, so it is in register with the clip.
- The pot's dark reflection on the wheel is worked out in the wheel's shader: the mirrored ray is followed until it meets the pot's own formula. There are no reflections of things in the engine that I found.
- `P.SolidOfRevolution` with a live angle always starts at +x. I want the wall to end at the left profile, so I turn the whole solid by PI minus the angle. Works.
- A `ShaderMaterial` thing can't fade in, so plates come by growing, or by a value that makes their radius 0. A tracker set with `run_time=0` is a good switch.
- `P.FadeIn` of several 3D rods and 2D labels in one call: fine.
- `.until(cue)` with a run_time range: I could not take a share of the way between an action's `.start` and its `.end` (for twelve ticks, evenly), so that action has a fixed length instead.
- A run on the GPU machine took 8 to 30 s of drawing for a scene of a minute, the same video on the processor 19 minutes. I look at motion from the GPU machine now. The waiting line was between nothing and ten minutes.
- An image model gave the photograph, the video model the hands. Both were made by the commissioner.

## The first complete draft (26 December, 21:20), 7 min 16 s, start to end

Seen only as a 720p video cut into stills, and as sheets; no lint, no strict, no storyboard. The stray storyboard of one scene is described above.

- **The brim.** The pot's lip was a round roll that stood 2 mm higher than where the curve ends, so a full pot looked not full. The rim is now highest at its inner edge: full is full.
- **Mirrored pots.** The scene of the litre looks higher than was photographed; the room is mirrored there and hung pots upside down. It is dark up there now.
- **The seam of the clay photograph** went once round with the pot as an upright line. Another part of the picture takes over near it.
- The number line writes "1,000"; `P.NumberLine` and `P.DecimalNumber` do that by themselves.
- `P.Readout(...)` with a number whose range is wider than its value leaves room at its left; placed by `aligned_edge=P.LEFT` it stands right.
- Changed against the storyboard: the rings come before the thinner slices, because then one sees *why* the gap halves; 96 slices in place of 120, so that every plate is cut in two each time; the four bodies wait out of sight and come back together, since standing round the box they were in each other's way; the cone has no glass cylinder round it, the two framed thirds say it; the water comes from a glass jar with a tap over the pot, not from a bottle, because both levels can then be read off.

What isn't good yet, by its time in the film:
- 0:42 to 0:50 and 3:13: a sentence begins over a picture in which nothing moves.
- 1:30: the line that says "volume" is close to the right margin.
- 1:35: the close-up of the leaning wall is large and empty, its two lines of writing could stand nearer to what they name.
- 5:02: the scene of the four lines begins on an empty page; the pot is gone by a hard cut.
- 5:00 to 6:40: the four turns take the same time each. The later ones should be faster.
- 6:30: in the last picture of the four the formulas are small for a phone.
- 7:00: the spoon is a grey half ball, without a room to mirror.
- 7:10: the formula stands on a dark plate over the wheel.
- The two filmed shots are striped plates here.
- Sounds are in, nobody has listened to them against speech.
