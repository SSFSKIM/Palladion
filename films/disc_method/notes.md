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

## The second pass: my list, the commissioner's, and a viewer's (26 and 27 December)

What was changed at the root:
- **The mathematics has a place now.** From 1:36 to 6:12 of the draft everything hung in the dark. There is a bench beside the wheel now, of old planks (`plates/wood1.png` in a shader), with a low warm lamp, real shadows and the workshop dim behind it. The draft said "tip your head" and rolled the camera; now the pot itself is lifted over and lies down on its side, and later it stands up again, so there is one upright world.
- **Writing has a band across the top,** two lines at most, 54 to 80 points, and a line leaves when the next one needs its place. The bodies have the lower part of the frame.
- **The four sides** keep both axes, the 4, the 2 and the curve's name through every turn. In each case the distance from the line to the curve is drawn and named, and where it is a difference so is the rest of it. x = y² is said and written. The voice and the writing say "the x-axis", "y = 2", "the y-axis", "x = 4".

How each fault was found (seconds of the draft unless said otherwise):

| second | fault | found by | what I did |
|---|---|---|---|
| 9–14 | clay seems to stand still, an upright seam | viewer; cause by a still | The sampler stops at a picture's edge and does not repeat it: half the pot wore one smeared column. `turn - floor(turn)` cured both. I had taken the seam for the photograph's own. |
| 15 | the distance to the axis looks painted on the wall | viewer | the point sits on the lip now, one sees the bar across the opening |
| 27–35 | nothing moves, words without picture | viewer, me | a box round the pot while "a box" is said, then the pot opens |
| 36–42 | widths drawn outside | viewer, commissioner | one line across the opened inside glides up, with one number |
| 46–50 | "slice" and none is there | viewer | two level cuts close on each other until they are one |
| 68–80 | where does 32 come from | viewer | 6 cm is marked, and the radius there, 5.66 cm, said and written |
| 85–94 | label touches the curve | viewer | moved |
| 88–95 | bands on the ring | viewer; still | sharp normals from the thing's own place, not from pixel differences |
| 104–112 | f(x) longer than its disc | viewer | the disc in the graph has the radius at its left face |
| 118–184 | small figures, two typefaces, "1, 000" | viewer, commissioner | one typeface; the line's numbers are my own |
| 128 | wall wiped away | viewer, commissioner | half the pot stays to the end and steps back when the rings come |
| 143–155 | all rings slide at once | viewer | three groups, each on its own words, one ring after the other |
| 171–177 | still under "and so on" | viewer | a fifth cut, 192 discs, and the camera goes round slowly |
| 179 | rings don't close | viewer | they go back home and get thin until nothing is left |
| 192–202 | empty and still | viewer | the camera moves, the wall bends at once |
| 205–222 | 576 missing | viewer | written and said |
| 219 | frames touch the figures | viewer | no frames; the two thirds light up |
| 236 | four terms, then 2880 | viewer | 5184 − 12672 + 8640 + 1728 is written |
| 242 | 320 π breaks up on its way | viewer; motion | it does not travel any more |
| 248–270 | late start, no y-axis, jump of the body, black | viewer | the pot rises on "to be filled", the body drains away and the discs come in, 0, 12 and y stand there, and the next scene begins with the same pot |
| 275–282 | "four sides", nothing happens | viewer | each side lights up |
| 282–362 | no labels, no axes, x = y² unsaid | viewer, commissioner | see above |
| 292, 312 | curve in dashes on the steps | viewer; motion | the curve steps a millimetre off the body while it is there |
| 296–362 | results without a step | viewer | the square multiplied out in between |
| 317 | a blue spike | viewer | the turned sheet is taken away when the body is whole |
| 341 | box at the edge | viewer | the camera follows |
| 347 | too short to think | viewer | four seconds of silence and "stop the film here, if you like" |
| 365–375 | two integrals on each other | viewer, commissioner | four bodies in a row, over each its radius and its dx or dy, no integrals |
| 375–412 | vessel cut off, water bulges, stiff jet, spoon | viewer, commissioner | whole vessel; water cut by the plane of the clay; rings on the surface; a spoon with a bowl of 5 ml, a handle, and water that gathers at its lip |
| 399–403 | "the litre is gone" when it is gone | viewer | "And there the litre ends", said beside the empty vessel, which leaves after it |
| 415–426 | gold line off the wall; dx on standing pots; formula in pieces | viewer | the line follows the outside; dy; it comes whole |
| second pass, 0:36 of the last scene of the four | rods of the next picture stand in this one | storyboard of the second pass | they grow with it |

Of the viewer's rows one is only half answered: the glass vessel still leaves by itself (399), to the side instead of upwards. A hand would need another filmed shot, and the eye is on the water by then.

New stumbling blocks:
- **A photograph is not repeated beyond its edges in a shader**, and nothing says so. It cost the draft its clay.
- `P.Line3D(..., unlit=True)`: `TypeError: Solid.__init__() got an unexpected keyword argument 'unlit'`. The guide speaks of "a thing with `unlit=True`" but the solids have none. A small `glow=P.Glow(...)` makes a thin line bright on its dark side.
- An action in a `Succession` can't have a `run_time=(2, 9)`: `AnimationBuilder's run_time is elastic, and a member of an animation group has a fixed length: put elastic content in a Sequential`. Good message.
- Setting the opacity of `camera.label(...)` texts with `FadeOut` and later `FadeIn` of the same ones ended in `FINISH_INVALID: node 1 (FrameFinish) states paint_rank, which a finish does not have`, with the last line of the script as its place. I give those labels an opacity by a value instead. The case is `faults/label_comes_back/scene.py`, twelve lines.
- `SHADER_SOURCE: "Pool" compares or clamps what is no number (NaN) ... pow of a negative number ... in line 60`: exact, and right.
- `.power` of a lamp can be multiplied by a value after `aim`; that is how the light goes over from window to evening. The guide shows no way to dim one lamp.
- **The filmed wheel's speed.** I measured it from the drafts (`tests/spin.py`, the wheel unrolled and laid over itself): both turn the same way as mine; `leave2` ends at 24 degrees a second, `back3` begins at 32. The drawn wheel went 37. It takes the clips' speeds now, `LEAVES` and `RETURNS` in `film.py`; new clips must be measured again.
- `--lint` and `--strict` had nothing to say, in any scene. All of the above was found by eyes.
- The coordinator tells me that the round shading at the folds of a `corners=True` table and the gap in "1, 000" are the engine's own faults and will be mended.
- **A trap of the runner:** it brings back all of `out/` from whichever machine it used. Stills from the one machine overwrote the new whole film with an old one that still lay there, and I judged that for a minute. I emptied the other machine's `out/` of videos and keep a copy of what I look at.

### Last corrections, each with what found it (seconds of its scene, second pass)

- hands 0:14, the point on the lip crept to the back while its distance was named, and the bar pointed away from the viewer: motion. It starts elsewhere now.
- slice 0:33, "5.66 cm" ran over the pale clay: storyboard. The number alone.
- slice, stacks, cone: the curve and the pale cut face became the same yellow under the low lamp: still. The cut is darker there.
- stacks 0:15 to 0:27, the curve broke into dashes where the covering discs reach over it: storyboard. Those discs do cover the curve, so it goes while they stand.
- sides, a green knob in place of an arrow's tip (a glow on the cone): storyboard. Only the rod glows.
- sides 1:42, plates of the coming bodies stood there as bare lines, then their axes without them: storyboard, twice.
- sides 0:22, stray wedge of the radius while the body turns: motion. The radius goes before the turn.
- cone 0:45, the long integral touched the right margin: storyboard. Smaller.
- **another 0:13, found by thinking, no tool shows it:** the wheel's angle followed the scene's clock, so with real speech the picture before the second clip would have been another one than the clip was made from. It counts from the clip's own start now: `RETURNS*X.time(since=clip)`.

### Sound, by numbers only

Mean level of each file with its gain: wheel -49 dB, pour -40 dB, ticks and clacks -48 dB, spoon -42 dB, and the spoon falls in silence. Speech usually stands near -20 dB, so the noises are 20 dB and more below it. Nobody has listened to them; that waits for the real voice.

### What still isn't good

- slice 0:51: the front of the upper disc and the front of the ring round it make one tall rose wall; one sees the difference only at the left end and on top.
- cone 0:36 to 1:06: one body and thirty seconds of algebra over it; the camera's slow walk is all that moves.
- sides 1:42: for a quarter of a second the bench is empty, between the graph and the four bodies.
- pour 0:30: the empty vessel leaves by itself.
- another 0:06: the formula has a dy for the standing pots; that it would be dx for a lying one is left to the viewer.

## The third pass: the real voice (27 December)

The takes are bought; the timings below are theirs. `tools/when.py` lists where each take begins, the rest before it and where a noise falls.

| scene, second | what was wrong | found by | what it is now |
|---|---|---|---|
| hands 0:08 | the filmed wheel ends at 110 degrees a second and mine went on at the speed of an earlier try | measured, `tests/spin.py` | the drawn wheel takes over at 110 and runs down in eight seconds, as a wheel does when the hands are gone; the point on the lip stops at the front right, a second of rest, then "A point ..." |
| slice, before "Its area" | half a second between a picture that is new and the word about it | `tools/when.py` | half a second more |
| slice 0:51 | upper disc and ring made one tall rose wall | me, second pass | of the excess only the back half of the ring stays, and one rose rectangle on the cut plane, beside the blue one |
| stacks, before "Now cut thinner" | too near the sentence before it | `tools/when.py` | 0.7 s more |
| cone 0:15 | the cone's algebra over a cone that does nothing | me | on "up to twelve" it is empty and fills to twelve |
| cone 0:26 | "a third of the base times the height" had no base and no height to look at | me | the cylinder round the cone, in wire: its rings on "base", its lines on "height" |
| cone 0:30 | the third grew when it was named, and stood on the bracket above it | storyboard | grows by a fifth, not by a half |
| cone 0:38 to 0:57 | thirty seconds of algebra over a body at rest | me, commissioner | the radius walks along the empty pot while the formula comes; at "squared" it is one disc; then x counts from 0 to 12, the pot fills up to there, and the four terms count with it until they are 5184, 12672, 8640, 1728 |
| cone 1:04 | "a litre and a teaspoon" was only written | me | the last millimetre at the rim slides out: 5.3 cm3 of the 1005.3 |
| cone 1:09 | the voice said "die" for dy | commissioner | "d y" in the take, `cue("d y")` in the script |
| pour 0:00 | the vessel came over the writing | commissioner | it comes from the left and leaves to the left, and never crosses a figure |

Stumbling blocks:
- `--strict` stopped a label that counts x beside the pot's rim: `TEXT_PAST_FRAME`. Right, and the first thing `--strict` has found in this film. The number stands on the empty right side.
- A sound file that isn't there yet stops the build, so with files made from the storyboard's times there is a circle: build with the plain noises first (`tools/mix.py raw`), then mix.
- Rose, blue and clay are close in lightness in the small sheets, where the colours are reduced. The videos have no such steps.

### Sound against the voice

`tools/mix.py` lays each noise at its place under the voice, presses it down where someone speaks, and measures both every tenth of a second. The voice stands at -17 to -18 dB. All noises together, where someone speaks, are lower by at least: hands 17.3, slice 24.6, stacks 18.3, cone 24.9, sides 18.8, pour 16.8, another 16.7 dB; in the middle 20 to 28. Loudest where nobody speaks: the pouring, -22. I read these; I cannot hear them.

### After looking at the whole film (first encoding of this pass: `out/work/third.mp4`, 7:31)

| second | what was wrong | found by | what it is now |
|---|---|---|---|
| 6:37 | the vessel's post went through the standing pot on its way from the left: one saw it inside the bowl | motion, two pictures a second | the post is on the left; nothing crosses the pot any more, coming or leaving |
| 0:08 | the filmed wheel is blurred by its speed, the drawn one sharp: at the join all its scratches appear at once | motion, single pictures round the join | encoded with a film camera's shutter; the scratches are drawn out alike on both sides |

- **The shutter draws a black line.** With `--shutter-angle 180`, which the guide calls the finished video's default, a line one pixel wide and black stood round the wheel, on the build machine and on the GPU. It comes where a thing moves by itself in front of a surface whose material is an `IPaintedSurface`: my photographed room and table. The case is `faults/shutter_black_edge`, a plate, a wall and six lines of shader. `--shutter-steps 8` beside it takes the line away. The coordinator has drawn the case on the engine that lands on 27 December: clean with `--shutter-angle 180` alone, so the master needs no way round, and `film.py` has none.
- On the build machine (llvmpipe) the wheel has single dark specks in stills, on the GPU it has none.
- The first try of the whole film ended with "Connection closed by remote host": the machine had gone for a moment. The second went through.

Second encoding, with the shutter (`out/work/fourth.mp4`, 7:31, 720p; 19 minutes of the shared card, where the one without a shutter took under three):

| second | what was wrong | found by | what it is now |
|---|---|---|---|
| 6:40 to 6:55 | the millilitres count by 67 a second; with the shutter two last digits stand in one another in most pictures, and without it nobody could read them either | motion, pictures side by side | they count in tens |
| 7:05 | the last drops of the spoon were as loud as a word, 0.1 s each at -18 dB | the encoded sound, every tenth of a second; `tools/mix.py` had not shown it, it measures 0.4 s | 7 dB lower |

These two are newer than the film's encoding.

### What still isn't good

- (7:21 to 7:31 were stripes then; the shot is in since the last pass.)
- 0:08: the drawn pot shines a little harder at its left than the filmed one. One sees it when one waits for it.
- 3:57 to 4:00: the four terms run up to thousands within three seconds; they are there to be seen growing, not to be read on the way.
- 5:09 to 5:17, and at the next line again: "r =" waits eight seconds for its other half. Meant as time to think; a viewer has to say whether it is felt as that.
- 6:18: for a quarter of a second the bench is empty, between the graph and the four bodies.
- 6:58: the empty vessel leaves by itself.
- Nobody has listened to the noises. All I know of them are levels.

## The last pass: a second stranger's list (27 December, `../viewing/disc2/faults.md`, 27 rows)

Eight new takes, 1,154 characters. Seconds are the stranger's.

| seconds | what was wrong | what it is now |
|---|---|---|
| 70–77 | 5.66 is the radius at 6 cm, the line lay at 7 cm and ran into the clay | the slice's front half is swept away like the pot's; the line lies on its lower edge, under it 5.66, beside it the 6 cm |
| 81–92 | "radius from below: 100.5 cm3" | "disc with the radius from below:", and its volume under it. The cut slice also shows the leaning wall beside a straight edge, which the round front had hidden |
| 104–110 | "a slice at x", and no x | the 6 under the slice becomes x |
| 139–157 | the rings' fit is believed, not seen | a light line on both edges of each ring; the camera goes round so that one looks at the flat rings' faces; and "Why a third? At the lip, the pot widens once more", with the lip's curve lit |
| 213–223 | a bare "=", and why 6 | V stays; the 6 is drawn on the base |
| 224–243 | the pot's formula falls from the sky | three takes with rests instead of one. "It wasn't measured, it was chosen, so that its square is friendly." The picture is smaller, so three lines have room; f, V with f squared and V with the ninth stand together; the integral stands beside its antiderivative; that one stays to the end |
| 251–255 | a teaspoon is what? | "1 litre and a teaspoon (5 ml)" |
| 296–303 | formula on the axis | the camera stands farther off for that side |
| 298–377 | dx on a long arrow | the arrow says "along x", dx stays a slice's thickness |
| 311, 361 | "Of the two, root x lies below the curve" | "The whole height is two. Up to the curve it is root x. What remains is the radius" |
| 321–327, 371–377 | root x to integrate; no step to compare with | "x to the one half", said and written; after the result the antiderivative stands there for three seconds, in both |
| 348–361 | which region? | it is there while the question is asked |
| 371–378 | the dome cut off below | the camera stands farther off |
| 295–370 | gold on blue | darker blue |
| 399–404 | "faster in the neck" too early | a sentence of its own, said when the water is there |
| 423–427 | the stream from the spoon, its handle | the water gathers at the lip, goes over it as a broad film, draws together, falls, and its end falls after it; the handle has a neck; the water has the pot's blue |

Left as they are: the whole body in the half pot (it is the volume that is meant); the fine false patterns on 96 and 192 discs at 720 lines (to be looked at in the master); the four numbers that can't be read while they run; the flat glow of the firing; the curve outside on the last pots; that the region has to reach the line, said once and not in the last sentence.

### What came up while the last pass was drawn

| scene, second | what was wrong | found by | what it is now |
|---|---|---|---|
| another 0:08–0:12 | the second filmed shot begins with its wheel at rest and is at about 100 degrees a second after one second; the drawn one went 32 into it | `tests/spin.py plates/back1.mp4` | the drawn wheel turns at 110 and runs down to rest in the 3.6 s before the shot, at the angle the shot was made from; its noise does the same |
| slice 0:28 | the cut slice was hollow while its front half was swept away | motion, two pictures a second | it has two cut faces, one of which goes with the sweep |
| stacks 0:27 | the photographed wall's end came into the picture when the camera walked round | storyboard | the wall goes with the camera |
| cone 0:57 | the signs between the four running numbers jumped with every new digit | `--strict`: `JUMPS` | every number has its place, the signs stand still |
| slice 0:48 | a label past the frame | `--strict`: `TEXT_PAST_FRAME` | smaller |
| pour 0:38 | the spoon's new handle had two sharp corners beside the bowl | motion, eight pictures a second | narrower there, and a little inside the rim. Newer than the 1920x1080 film |

- `P.Curve3D(..., glow=...)`: `TypeError: Curve3D.__init__() got an unexpected keyword argument 'glow'`. `Line3D` and `Sphere` have it.
- A clip's first picture is a file of its own that the package needs: `LOCK_BLOB_MISSING ... (conditioning-frame)` when only the clip was copied to the machine. The message names it exactly.
- `out/requests.json` holds the last scene that was built, not the whole film, and it lists takes that are bought already. I took the list of new takes out of the script instead.

## The sound, heard for the first time (28 December)

A model that hears listened to the finished film, and what I had made out of numbers in numpy didn't hold: a kiln like static, water like a spray can, a spoon like a cartoon, a drone under every pause, whooshes and pings over the words. All my measuring had been of loudness, and that was right; loudness says nothing about what a noise is.

All of it is thrown away. `sounds/rec/` has recordings made with `make_sound`, `tools/sound.py` and `tools/uses.py` cut them, set their level and lay them; `tools/eng.sh 'bash tools/parts.sh'` does that on the build machine and brings back the whole mix in parts for a listener.

What came of the takes, by a listener:
- good at once: the pot on wood, the closing piano.
- good at the second or third: the pour (the first splashed and glugged, the second changed its tone three times; "the familiar sound of a vessel filling up" got it), three piano pieces asked for in the closing one's words, a small spoon.
- **never good: the potter's wheel.** Three takes: breathing and squelching, a waterfall, an electric shaver. There is no wheel in the film now, the piano opens it. Nobody has missed it so far.
- the stacked clay discs: cardboard with four good blows in it; three of the blows close the three rings.

A long, even noise with no shape of its own is what this tool does worst; one short event, or a thing everybody knows by name, is what it does best.

Where a noise falls on a word, the picture was moved by a few tenths so that it falls beside it: the pot touches the bench before "Its axis", the rings close in the pauses of their sentences, the pot stands between "stand" and "On the page".

Six new takes of speech (354 credits by the lock files): "the edge of a disc", "f of x, squared", "d x" as two letters, "Now integrate:" between dx and x squared, and the cone's question alone with a beat before "The same." The captions come out of the engine as spoken; `tools/captions.py` writes them as one reads them.

### Three listenings to the whole mix

| what the listener heard | weight | what I did |
|---|---|---|
| the teaspoon: too big in every take, at last "bloops" when it was only real drops | 3, three times | it is silent now. A spoonful slipped into a full pot is hardly heard in life either, and the piano comes in on "Full to the brim" |
| the litre: too loud, too thick, cut off; the drops after it like a video game | 3 | only the recording's upper half, 5 to 10 dB lower than at first, one loudness from beginning to end, ending as the last water lands; no drops |
| the kiln like wind, the rings like dominoes | 2 | left out |
| the pot on the bench, a double knock | 2, then 1 | another recording, one blow, once; standing up it is silent |
| the piano: eight seconds here, four there, over the algebra of the four sides | 2 | four stretches only: the opening, the closing of the gap, the four bodies with their sentence, the end; dry where one reads formulas |
| its last chord cut by the film's end | 2 | first it began 1.6 s earlier; that was still hurried, see below |
| a chord alone at 0:58 (my own idea after the second listening) | 1 | taken back |
| "About:" is flat, "pi, times f of x, squared" in small steps | 2, then 1 | left. The formula stands on the screen as it is said, and a third take would be no surer |
| six silent seconds after "eight thirds of pi" | 2, then "clean" | left: the antiderivative stands there to be read |

**What the tool's own loudness numbers can't tell:** I had put real drops at -37 LUFS, 17 dB under the voice, and they were the most disturbing thing in the film. A clear pitch in a silent room is heard at any level.

A last short listening, to the film's own sound (0:00-2:00 and from 6:25): pot and pour right, the piano leaves well both times, "I would release the film as it is", one thing of weight 2: the last chord still hurried. So the piece now begins a phrase earlier in itself, its last notes come behind the last word, and the film ends with four dark seconds in which they ring out (`dark()` in film.py). Another model that hears, asked about the ending alone: "Release it as it is. I wouldn't move the piano."

### Blue in the wet clay (found when the film was done)

Blue lines low on the wet pot (0:08, 7:46), a blue patch on the wheel where the pot had stood (0:20). Not there on the 51st's engine. Since the 52nd, what is polished mirrors the things beside it, and a thing that wears a shader of its own is mirrored in its plain `color`: I had never given one, and the default is blue. That was my guess at the cause, and only the cure is proven. In a small scene, a chrome ball over a floor with a one-colour shader and no `color=`, the ball mirrored the right brown, as the guide says ("or the mean of the material's colours"). So it is something about these materials, which carry photographs. Every solid with a material now has a `color=` near its own (`CLAY`, `WOOD`, `IRON`, `FAR` in look.py).

I had looked through sheets of this film three times on the new engine and not seen it: on a picture 250 dots wide the lines look like a shadow. After a change of engine, compare one large picture of each scene with the same one from before.

### The last list (tenth version, watched whole by a model that sees and hears)

- **"The hands hold still." was spoken before a hand was in the picture.** I had set the words by the clip's start and never looked at where the hands are. In the bought clip they touch the pot at 3.3 s and go on settling until the seventh second; the words need six seconds more than that. Waiting for them made the film stop, and the opening's clip, which begins with this one's last picture, laid behind it by a dissolve, showed double fingers. Now `tools/come.py` makes one shot of both (`plates/hands_come.mov`): the return a little faster at first, then over into the opening's resting hands, the fingers of both drawn at the same place while the one fades into the other. The words begin 4.9 s after the wheel starts. The viewer: no mend of weight 3 or 2; a faint double edge on the right fingertips for a sixth of a second, seen only picture by picture.
- **A clipped breath after "One teaspoon."** lies in the bought take itself, at its very end. `sounds/spoon_tail.wav` is that breath turned over and laid on it, which takes it out to nothing. `tools/tail.py` looks through all takes for such an end; this was the only one.
- **GOES_THROUGH** (a lint of the 54th): looked at in `sides` and `stacks`; both are meant, and say so in a comment.
- One run failed because other programs held the card's memory (`cannot fit with its permanent holdings`); the same command went through the next time. `film.mp4 is an earlier run's` stands in its log: look for that before judging a film.
