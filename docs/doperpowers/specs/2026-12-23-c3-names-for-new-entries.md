# What an author writes: rules and names for new SDK entries

For sessions that add entries to the Python SDK: C2's paints, groups, effects, SVG and shape operations, C2-rigs, C5-3d-content, C4's outputs and second camera. Kept by C3. The authors are agents who know Manim well and have only [the guide](../../authoring.md) and the docstrings.

**How to settle names.** Write the scripts first: four or five real scenes as an author would want to write them, with no comment on how it works. Send C3 that page and nothing longer. Names under "By area" are advice where they aren't marked as agreed; the rules are not advice.

## Rules

Each has cost us wrong pictures or stuck authors when it was not kept.

1. **One word in the plain case, and the picture is right.** `card.set_shadow()`, `P.Model("robot.glb")`. An option exists where a good author would want another picture, not where the engine has a parameter.
2. **Manim's name where the thing is Manim's**, with its arguments and defaults. Where ours differs on purpose, the docstring and the [coverage table](../ledgers/p1-c3-coverage/) say how. Manim's name never stands for something else.
3. **Every visible part is an object.** It can be named, moved, coloured, faded, morphed, copied and read like any other. Parts are reached by name with a subscript, as in charts and graphs: `people["ill"]`, `f.vertices["B"]`, `art["left arm"]`. An unknown name is an error that lists near ones.
4. **A quantity an author would animate is one of the object's own:** the same word in the constructor, as attribute, in `.set(...)` and in `.animate`. It takes a number, or a value that changes (`x.value`, `P.time()`), without a second spelling.
5. **What Python reads and what is drawn come from one source.** A read after a play answers for that moment or is refused by name. A second computation of the same thing "for the reads" has been wrong every time.
6. **Never a wrong picture in silence.** What an entry can't do is refused at the author's line, by the name the author wrote, with what to write instead; that advice is run as a test. A scene that is right is never refused because something elsewhere in the film could have mattered.
7. **It survives what every object goes through:** `copy()`, a group, `Transform` both ways, `FadeIn`/`FadeOut`, an area it is placed in, a frame built alone (`to_wire(at=)`), a script edited and built again. Random scenes against an independent calculation find what listed cases don't.
8. **The guide teaches it in the same change,** in the place where an author looks for the task and not under its own heading for the feature. The guide's code runs as a test.
9. **A word that has been on `main` and in the guide goes on working** when a better one takes its place, silently and outside the guide: an older script never breaks over a name (`P.quaternion` beside `P.turn`). Before a landing the public names of `P` are compared with those on `main`.
10. **The core is for any 2D or 3D film** (the owner, 2026-12-27). Rule 2 holds for the mathematics kit, whose words are Manim's. A word of the core is chosen for animation and visual effects in general, and Manim's is taken there only where it is the good one.

## Words that are taken

| Word | Means |
|---|---|
| `color`, `opacity`, `fill_*`, `stroke_*` | as in Manim; every colour in the SDK takes the same forms |
| `radius`, `width`, `height`, `size`, `buff` | scene units; `font_size` alone is in points |
| `offset` | a shift |
| `mix="oklab" \| "srgb" \| "linear"` | the space in which colours are mixed |
| angles | radians: `30 * P.DEGREES` |
| `run_time`, `start`, `end`, `until`, `fade_out` | seconds; `scene.play(...)` and `.at(...)` place things in time |
| `gain`, `gain_db` | decibels |
| `at` | a place or a moment of the thing it belongs to |
| `within` | the area or axes a thing belongs in |
| `side`, `align`, `direction` | Manim's directions (`P.UP`, `P.UR`) |
| `key` | an object's own name, which an edit keeps |
| a capital verb (`Create`, `Rotate`) | an animation; an object is a noun |
| `kind="..."` | one of a few variants of one class; a small class each only where they share nothing |
| `P.clip(x, a, b)` | a number held between two others (Manim's), so no function named `clip` cuts shapes |
| `cap_style`, `joint_type` | the ends (`"round"`, `"butt"`, `"square"`) and corners (`"miter"`, `"round"`, `"bevel"`) of a stroke |
| `set_order(...)` | an object's place among those that lie over and under it; `z_index` is Manim's number for the same |
| `attach_to`, `detach` | goes along with something that isn't its group |
| `frames_held` | how many frames a drawing is held |
| `at_distance`, `stand_on` | puts a drawing into the world and leaves its look as it is (`stand_on(ground, at=)` alone sets his size too) |
| `lay_flat`, `lay_on` | puts a plan on a plane, one unit drawn being one unit there |
| `strength` | how bright light that adds is, 1 as it comes; `opacity` is for what covers |
| `delay`, `speed`, `loop`, `drawings`, `time` | a thing's own time: seconds later, how many times as fast, seconds a round, pictures a round is held to, any formula of the scene's time |
| `place`, `turn`, `size`, `shown`, `which` | a copy's own, one row each, in `P.Rows` |
| `turn` | how a thing stands turned in space: an angle about z, `P.turn(...)`, or a 3 × 3 matrix. On a head it is the angle to its side |
| `from_samples(fps, samples, ...)` | what was worked out elsewhere, moment by moment: rows, a field, a mesh, strands. Moments come first in each array, and `velocity` says what happens between them |
| `only=`, `exclude=` | which things something is for: a lamp, a view |
| `Shader...` | made by an author's shader, and named by what comes out: `ShaderTexture`, `ShaderEffect`, `ShaderMaterial`, `ShaderVolume`, `ShaderField`, `ShaderRows` |
| `...Paint` | goes wherever a colour goes: `ImagePaint`, `VideoPaint`, `FieldPaint`, `ViewPaint`, `ShaderPaint` |
| `specular` | how much of the light is mirrored, 1 as it comes: a surface's and a lamp's |
| `reach` | what a limb does (rigs), and how far beyond an object an author's shader draws |
| yes and no | what the thing does: `casts_shadows=False`, `numbers=True` |

Settled for 3D light (schema 41): `Light(kind="rectangle" | "directional" | "sky" | "fill", ...)`, `angular_size`, `lamp.aim(point, illuminance=)`, `casts_shadows`, `Scene(look=, fill_light=, default_lights=)`, `Surface(normals="smooth" | "flat" | array, crease=)`. For sound: `scene.add_sound(file, at=, time_offset=, gain=)`.

## By area

**Paint, effects, groups, artwork, shapes from shapes** have their own page, C2's (`2026-12-23-c2-sdk-entries-design.md`, on the branch `c2/sdk` until it lands), agreed with C3 on 2026-12-23. In short: a gradient or an image is a colour and goes wherever a colour goes; a shadow, a glow, a blend mode or a blur is a property of an object, a word when it is made and a `set_...` after, and is not counted in its box; `P.Layer(...)` is a group drawn as one picture, with `clip=` and `mask=`; `fox["arm"]` is a part of an imported file; `P.Outset(shape, .15)` grows a shape, since `offset` is a shift everywhere.

**Rigs.** Bones are named parts too: `fox["elbow"].animate.rotate(40*P.DEGREES)` turns what hangs from it. What pulls a limb to a place is a relation and reads like the others we have, `always` for one that holds: `fox["hand"].always.reach(door.live.get_left())`. A spring is a way to follow a value, not an animation, so it must give the same frame when that frame is drawn alone.

**Drawn timing.** Holding a motion on twos or threes, as animators do, belongs to the object that is drawn so and not to the scene or the play: `fox.set(frames_held=2)`. The camera and everything else stay on ones, and what follows the fox follows where it is drawn.

**A time of its own** (words settled 2026-12-24; one record in the package for a layer and for a copy, the interface ledger's row "Time of its own"). They are the object's own as `frames_held` is: in the constructor, in `.set(...)`, from a moment on by a line after a play or `P.Do(walker.set, speed=.5)`.

```python
walker = P.Layer(body, arm, leg, loop=1.2, drawings=12)       # comes round every 1.2 s, in twelve pictures
friend = walker.copy().set(delay=.4)                          # the same, .4 s later
ghost.set(speed=.5)                                           # half as fast
clouds.set(time=lambda t: 3 * X.sin(t / 3))                   # to and fro: any formula of the scene's time
crowd = P.Copies(walker, P.Rows(place=spots, delay=lags, speed=paces))
```

- `delay` and `speed` are read first: at the scene's `t` it is at `speed * (t - delay)`. `loop` brings that round, `drawings` holds a round to so many pictures, and `frames_held` counts frames of the film instead. `time=` stands for all of them and is refused beside them.
- **A speed changed in the film goes on from where the thing is:** after a line at `t0` it is at `u0 + speed * (t - t0)`, where `u0` is what it showed then; nothing jumps. `walker.animate.set(speed=0)` slows it to a stop, by the sum of its speed over the time. A new `delay`, `loop` or `drawings` counts at once, since there the jump is what was asked for.
- `delay` is the word an action has too (`.delay(.4)`), and means the same: this much later.
- In `P.Rows` a copy may have a `delay` and a `speed` of its own; `loop` and `drawings` belong to what is copied. Fifty walkers in twelve drawings cost twelve outlines, so the guide shows `drawings=` first where it shows a crowd.

**3D content** (agreed with C5-3d-content on 2026-12-23). Manim's solids by Manim's names and sizes, and `P.Box(width, depth, height, bevel=)`, of which `Prism` is Manim's spelling. A solid made from a shape is a noun, since a capital verb is an animation: `P.Extrusion(outline, depth)`, `P.SolidOfRevolution(profile, axis=, angle=)`. `scene.camera.project(point_or_object)` is the live point of the frame, by which 2D words and arrows stand beside 3D things. **Many copies as one object** (2026-12-24, 2D and 3D alike): `P.Copies(what, rows)`, where `rows = P.Rows(place=, turn=, size=, shown=, which=, ...)` holds arrays with a row each or formulas of the row; further columns are the author's, read in `P.Copies(lambda leaf: P.Dot(color=leaf.tint), rows)`. `field[17]` is one copy's place, followed. (`P.Table` is Manim's table of cells.) A picture's holes: `P.ImagePaint("leaf.png", alpha_cutoff=.5)`. Proposed: `P.Model("robot.glb", height=2)` with parts by name and its own motions as animations, `scene.play(robot.motion("walk", run_time=3))`; the material words are the surface's own (`roughness`, `metalness`, a `color` that takes an image).

**Things made by script** (palladion-reference-sources, 55th). A solid is worked as one works a thing, and what comes out is an ordinary mesh:

```python
cup   = P.Difference(P.Rounded(P.Cylinder(.5, 1), .03), P.Cylinder(.45, 1).shift(.1 * P.OUT), bevel=.01)
arm   = P.Union(chest, P.Tube([shoulder, elbow, hand], (.05, .04, .03)), inner_radius=.03)    # grown on, not stuck on
stone = P.Weathered(P.Relief(P.Sphere(radius=.3), "rock", seed=2), "stone", growth=.4)        # worn at its edges, dirt in its hollows
coin  = P.Relief(blank, lambda r: .002 * P.noise(r.place, .01, "cells"))                      # a relief of one's own, in metres
land  = P.Terrain(400, 400, 70, "mountains", rain=.7, seed=3)                                 # land(x, y), land.point_at(x, y)
```

`P.Union`, `P.Difference` and `P.Intersection` are C2's words for shapes and take solids too. `inner_radius=` rounds where things meet inwards, `bevel=` where a cut leaves an edge, `finest=` is the size in metres of the finest thing that the mesh shows. `P.Extrusion(shape, along=, size=, turn=, up=, crease=)` takes its shape along a way. What a `P.Weathered` says of its use, `wear`, `dirt`, `dust` and `growth`, are numbers from 0 to 1 and are animated.

**How large a thing in space is** (55th). Of what stands in space `height` is along z and `depth` along y, when it is made and after, as a person says of a box; a group with one solid in it is in space. Of a flat drawing `height` stays its up in the picture.

**Things made for a project** (C6-3d-assets, settled 2026-12-26). In the file that `palladion.json` names, `P.project.person(id, words, ...)`, `.creature(...)` and `.thing(...)` say what is to be made; a scene uses it as `P.Model(P.project["cup"])` or `P.Figure(P.project["nurse"])`. `size=(w, d, h)` is the room it may take and `height=` its exact height; a creature needs `body=`; `parts=`, `made_of=`, `places={"hook": (0, 0, .3)}`, `references=`, `front=`, `origin=`, `picture=`, `mesh=`; `based_on=` takes over what isn't said again. What a script builds itself is an imported function that returns a group.

**Numbers on a grid** (built): `P.Field(heights, y=(-90, 90), x=(-180, 180))`, its axes in the array's own order, read as `relief(u, v)` in any formula; `P.Field.from_samples(24, dict(heat=t, velocity=v), ...)` over time. **A field is called, whoever made it,** an array, a shader or a simulation: `swing(x, y)`, one part `swing(x, y)[1]`, the mean about a place `swing(x, y, width=.3)`; `spectrum.mean(a, b)` along one axis. Land is a surface of one: `P.ParametricSurface(lambda x, y: (x, y, .01 * relief(x, y)))`. Its picture is `P.FieldPaint(field, palette=, color_range=, steps=, lines=, shown=, missing=)`, which goes wherever a colour goes, and `axes.plot_field(field, palette=)` on axes (C3-maps). [The page](2026-12-24-sampled-field.md#what-a-script-says) has the rest.

**What a field is between its samples** (settled 2026-12-28 with C9 and gpu-driven-rendering; built, for the landing after the 55th; [the rule](2026-12-24-3d-light-definition.md)). It belongs to the numbers and not to who reads them: a smooth curve through the samples in every formula, colour and surface, `corners=True` for numbers that go straight from one to the next (a roof, a measured profile with kinks), `smooth=False` for ones that hold until the next (classes, a mask). Said once, where the numbers are given, `P.Field(heights, corners=True)`, and the same for a table's columns.

**Solids cut open** (2026-12-24; built): `heart.cut_by(P.HalfSpace(P.RIGHT))` on a body that says `inside="#a33a3a"` (below; it takes the place of `cut_color`). What is given is the region that goes away, a half space or an ordinary box, ball or cylinder; it goes along with the body unless `goes_along=False`; `leave=` names parts that stay whole. [The page](2026-12-24-solids-cut-open.md#what-an-author-writes) has the rest.

**One lamp for drawings and solids** (2026-12-24, agreed with 3d-light; built). What kind it is follows from what is said of it:

```python
key  = P.Lamp((-3, -4, 5), size=(2, 1), aim=clock)              # an even panel
sun  = P.Lamp(direction=(-.8, -.5, .6))                         # far away; angular_size= makes its shadow's edge soft
bulb = P.Lamp(candle, radius=.03)                               # a small ball (with the local lamps, later)
spot = P.Lamp((0, 0, 4), radius=.05, angle=30 * P.DEGREES, aim=stage)   # a cone (later)
scene.add(key, sun)                                             # lights the solids; fox.set_light(lamp) lights a drawing
key.set(strength=.6 + .1 * X.sin(9 * X.time()))
panel.mirror_in(face, distance=3)                               # stands where the camera sees it in that face
```

- `strength=1` lights what it is aimed at, or else the middle of what the camera first sees, as a well exposed picture wants. It is measured once and is a power from then on: a lamp that moves away lights less. `power=` in lumens or `illuminance=` in lux says it in units. It casts shadows unless it says `casts_shadows=False`: without them solids seem to hover, and nobody guesses why (one placed by `mirror_in` casts none unless it says so). `color` and `beam` are as agreed.
- **`strength` is how strongly it burns now** (2026-12-26): 1 as it was made, 0 off, a tracker, and beside `power=` or `illuminance=` it multiplies them. The same word on every lamp, the sky, the fill and the environment; no `level=` beside it. `lamp.strength = P.stops({0: 0, 1.2: 1})`.
- **Light that has a shape** (2026-12-26, C2 builds it for drawings): `through=panes` lets it come only where they are, `behind=leaves` not where they are; what is given is the lamp's, and isn't seen. It stands at its own place and light goes through it there: in a picture that is the picture's plane, so an author draws the patch of light; in space the drawing's own place, on the wall or a window's distance before it. `away=` says how far off a thing is that has no depth, so only for pictures. `soft=` is how soft the edge of the light's shape is, a cone's too. `P.Flat(height)`, `P.Hollow(depth)` are forms beside `P.Ball`. Coloured glass will be the same `through=`.
- The package's `Light(kind=)` gets no name in `P`. The sky and the light from all round are the scene's: `P.Scene(sky=, fill_light=, fill_reach=)`.
- `scene.camera.sharp_between(near, far)` sets focus and aperture by two distances, points or objects; `--at 2 --measure-exposure` prints the `camera.exposure` that a frame wants (C4, 51st).
- **Motion that comes in as data** has the form of the crowds: `motion = P.Rows.from_samples(24, dict(place=p, turn=q))`, then `wheel.move_to(motion[3].place)`. A mesh that bends: "Shapes by samples", below.

**A small ball of light, and a cone of it** (settled 2026-12-27 with 3d-light, who has it on `c5/lamp-ball`; not in the 55th). `P.Lamp(place, radius=.03)` shines all round and `P.Lamp(place, radius=.05, angle=30 * P.DEGREES, soft=.2, aim=stage)` in a cone: `angle` is from rim to rim, `soft` the share of it, 0 to 1, over which the light falls off, and `angle` beside `size=` is refused. `strength=1` is along the axis. A lamp whose place is an object, `P.Lamp(candle, radius=.03)`, stands in it and isn't shut in by it; `stands_in=lantern` names another such thing, `stands_in=None` none.

**Light in a drawn world** (settled 2026-12-27 with C4; the lamps among drawings that stand at their distances are in the 55th, the rest is being built). `scene.add(lamp)` lights the world, whatever in it is solid or drawn; there is no `scene.set_light`. A lamp is placed as everything there is, by `stand_on(ground, at=, above=)`, `at_distance` or `P.Lamp(bulb)`. What no lamp reaches is `P.Scene(fill_light=.3)`, its colour `scene.light["fill"]`'s. `strength=1` shows a drawing as it was painted where it is fully lit. `unlit=True` is for what is light itself: a flame, a screen, a lit window.

**What gives light, and lines in space** (2026-12-25, from an author's Earth shot; built; the lines on Linux first).

```python
wire = P.Curve3D(f, color=P.BLACK, emission=P.YELLOW, emission_strength=4)   # light of its own; a picture too
globe = P.Sphere(2, color=P.ImagePaint("earth.png"), unlit=True)             # its colour as written, no light on it
arc  = P.Curve3D(f, stroke_width=4)                                          # as wide on the screen wherever it stands
track.pointwise_become_partial(track, 0, share.value)                        # as far as the ship is
```

Lines in space are `C12-lines-3d`'s layer: `thickness=` and `stroke_width=` are both in its record.

- `emission_strength=1` is as bright as white paper in full light, and above 1 it is what blooms. It is light, so the look develops it. `unlit=True` is the word for the very colour written, as a flat card has it: no lamp, haze, look or shadow on it. In `P.Copies` a row has its own.
- `stroke_width` is the unit of every other stroke and stands in place of `thickness`, which is in scene units. No width is given in pixels: a preview and the film would then be different pictures.
- The plain `P.Curve3D(f)` is a drawn line, its colour exactly as written and as wide on the screen everywhere, as Manim draws one; with `emission=` it is light, and with `thickness=` a thing: a round tube, lit, with a shadow. `P.Line3D(a, b)` stays Manim's cylinder unless `stroke_width=` is given.
- `motion_blur=` is a thing's own share of the shutter: 1 as filmed, 0 sharp. The same word as in `x.at_distance(..., motion_blur=)`.

**One camera, and layers at a distance** (C4's page `2026-12-23-c4-one-camera-design.md`). `scene.camera` has `look_at`, `distance`, `azimuth`, `elevation`, `fov`, `focus`, `aperture` and `frame`; to these come `at`, where it stands, in place of the distance and the two angles, and `roll` (`P.Camera(at=(0, -10, 2), look_at=ship)`; a move between two `at` goes straight, a move of the angles goes round), and `turn=` for a camera that comes as data (C4, 51st or after); `P.Camera(...)` is another one, and `page.area("inset").place(P.View(camera))` shows the scene through it. `hills.at_distance(90)` lays a layer out and keeps its look; `figure.animate.move_to_distance(12)` moves it, and it grows. The word is `distance`, since Manim's `depth` is an extent along z. What has no distance is flat, so `hills.at_distance(None)` takes it out of the world again, where it is seen. A thing on the glass is `fix_in_frame()`.

**A camera that is directed by the picture** (2026-12-25, from the cinematic study's shots; built by C4).

```python
camera.set(look_at=ship, seen_at=2*P.LEFT + P.UP)                  # the ship stays at that place of the frame, however the camera travels
scene.play(P.MoveAlongPath(camera, way), run_time=6)               # Manim's word; the way is any curve, the pace even for the eye
scene.play(camera.animate(picture_speed=.25).set(at=(4, -6, 3)))   # a quarter of the frame's width a second, in place of run_time
scene.play(camera.animate(run_time=6).set(at=end), camera.animate(run_time=2).set(look_at=door).delay(1.5))   # eyes arrive before the feet
```

`seen_at` is a point of the frame, its middle unless stated, a number of the camera's own like the others (it is animated, and takes an area's middle). Pace is the motion of the picture at the distance of what is looked at: `run_time` under the play's `rate_func`, or `picture_speed` at its fastest, from which the time follows. It is the rule of the zooms and distances (by ratio, even for the eye) for a whole way. How a glance and a travel overlap needs no word: two moves of one camera, each with a time of its own.

**Drawings on planes** (agreed with C4 on 2026-12-24; C4's page `2026-12-24-c4-leaning-layers-design.md`; built, 54th). One rule: `at_distance` and `stand_on` never change what is seen; `lay_flat` and `lay_on` take a plan and put it there in true size; a card turns by Manim's `rotate`.

```python
houses.at_distance(left=6, right=60)            # as seen: a wall
road.at_distance(bottom=3, top=80)              # as seen: a floor or a ramp painted in perspective
floor.at_distance(below=1.6)                    # as seen: a level floor painted in perspective, 1.6 under the eye (above=3: a ceiling)
shadow.at_distance(on=square)                   # as seen, on the square's plane
square = paving.lay_flat(below=1.6, near=2)     # a plan: its bottom edge 2 ahead, its up away from us
cover.lay_on(square)                            # a plan, in the square's own drawing
boy.stand_on(square)                            # upright, at the distance of the ground under his foot
girl.stand_on(square, at=(3, 12))               # at a place of the plan, in her own size
ground = P.Ground(below=1.6)                    # a plane that shows nothing, to stand and lie on
scene.play(door.animate.rotate(80 * P.DEGREES, axis=P.UP, about_edge=P.LEFT))
```

`square.point_at((3, 12))` is where a spot on it is seen, which a label, an arrow or the focus can follow; `get_center()` and the other reads of a plan count in the plan's own drawing. `foot=` of `stand_on` is the point that touches the ground, `at=` a place of the ground's plan.

**A ground** (agreed with C2 and C4 on 2026-12-26; built, 54th). One class, two ways, not mixed: `P.Ground(below=1.6)` in the world, seen by the scene's camera, and `P.Ground(-2.6, horizon=.9, eye=10)` (or `tilt=`) in a flat picture, seen by the painter's eye. `ground.wall(y, turn=)`, `.level(h)` and `.under(foot)` are further planes of it. `girl.stand_on(ground, foot=shoe)`, or `foot=[left, right]`, says which part touches and moves nothing; `at=` is a place on the ground and moves her.

**Clear drawings** (built, 54th). `bottle.set(clear=.8)` is a share, on drawings and on parts of artwork; with `casts=bottle` a lamp throws its shadow in its colours. The look is that of `opacity`; what bends light is a solid's `clear=`, below.

**Light and mist that fill space** (words agreed with C12-densities and C5 on 2026-12-24; built). `glow=True` or `P.Glow(...)` is the object's own word in 3D as in 2D, on a lamp too; `P.Halo(radius=, color=)` is light round a bare point; `P.Light(..., beam=True)` and `lamp.set_beam()` show its light in the air; `P.LightShaft(window, direction=, length=)`, `P.LightCone(at, to, radius)`; `P.Haze(half_at=40, color=)` covers half of what is 40 away; `P.Cloud(points, radius=)`. `unlit=True` gives a surface its colour as written.

**Shaders an author writes** (agreed with C12-package-shaders on 2026-12-23, for the 49th). `P.ShaderPaint("look.slang", "Hatch", gap=.25)` is a paint and goes wherever a colour goes (C3-maps, on its way; not yet on letters and in 3D), `P.ShaderTexture(...)` is numbers over a picture, which other shaders read (as a fill: not yet); `P.ShaderEffect(..., reach=, reach_unit="frame" | "pixels", values={...})` changes a picture, on an object, a layer or the camera (`scene.camera.add_effects(...)`, `remove_effects`; one put back takes its old place). `effect.value("name")` is animated like a tracker. `P.ShaderSampler(smooth=, wrap=)` says how it reads an image.

**A shader that draws in space** (agreed with palladion-architecture-design on 2026-12-25; built; [the page](2026-12-25-shader-in-space.md)). `P.ShaderVolume` is an ordinary object that stands among solids; a solid by formula beside it, later, is `P.ShaderSolid`.

```python
nebula = P.ShaderVolume("nebula.slang", size=(4, 4, 2), density=.3).move_to((0, 3, 1))   # its own space: 0 is its middle, in scene units
air = P.ShaderVolume("air.slang")                                                         # no size: everywhere round the camera
waves = P.ShaderVolume("waves.slang", size=(18, 8, 3), unlit=True, moments=8, detail=.5, casts_shadows=True)
```

Of every shader's constructor only its own parameters are taken; any other keyword is a value of the shader's (of a `ShaderVolume` also where the name is one that means nothing on a gas), and one named as a parameter goes into `values={...}`. **Where an author's names and ours share a call, the author's win:** a keyword that the shader declares as a field is that field, also when a word of ours comes to bear the same name later. Only where `values={...}` already gives the field is the keyword ours.

**Footage** (2026-12-25, for C7, which builds it; [the page](2026-12-25-footage.md)).

```python
lake = P.VideoMobject("lake.mp4", width=14)                       # begins when it comes on screen, with its sound
bird = P.VideoMobject("bird.mov", trim=(2, 5.5), speed=.5, loop=True, sound=False)
wall = P.Box(4, .1, 2.2, color=P.VideoPaint("lake.mp4"))
scene.play(lake.animate.set(speed=0))                             # held; speed=1 goes on from there
scene.play(shot)                                                  # what scene.video gave: fills the frame while it plays
scene.add(P.VideoMobject(shot, width=4))                          # or stands there
```

What the author writes decides, and never what else is in the scene. `lake.end` is a point of the timeline (`P.FadeOut(lake).at(lake.end - 1)`), `duration` a number. `time=` with a number goes to that second of the file and plays on; with a value it takes over.

**Video with an alpha** (built, 54th). A file that has one needs no word. `P.VideoMobject(file, matte="dancer_matte.mp4")` takes it from the brightness of a second video of the same size, `premultiplied=True` says that the colours are multiplied already; the same on `P.VideoPaint`, where `alpha_cutoff=` is as on an `ImagePaint`.

**What a film claims** (agreed with C8 on 2026-12-25; built; [the page](2026-12-25-what-a-film-claims.md)). `source=` (a name, a `P.Source`, a list) and `unit=` where numbers and pictures come in; `scene.claim(sentence, "measured" | "computed" | "interpolated" | "staged" | "not established" | "left out", source=, model=, about=, value=, valid_for=, outside=, changed=, checked=)`; `scene.sources()` for the credits.

**Maps and globes** (2026-12-25, for `C3-maps`, which builds them). `P.Globe` and `P.WorldMap` are one class; what is animated are its quantities, and there are no verbs beside them.

```python
earth = P.Globe(radius=3, look_at="Korea")
scene.play(earth.animate.set(look_at="Brazil"), run_time=3)
scene.play(earth.animate.set(projection="equal earth").place_in(page.area("map")), run_time=4)      # it unrolls
world = P.WorldMap("equal earth", color_by=emissions, palette="viridis", color_range=(0, 20), ground=P.FieldPaint(t2m, palette="inferno"))
```

`zoom`, `tilt`, `roll`; `earth["Korea"]`, `earth["Asia"]`, `earth.point_at(P.Place("Seoul"))`, `P.Place(lat=, lon=)`, `earth.route(a, b, height=)`, `earth.label("Brazil")`, `region=`, `language=`, `borders_by="Korea"`, `borders="my.geojson"`. `P.FieldPaint(field, palette=, color_range=)` is the flat picture of a field and goes wherever a colour goes (C3, after the field).

**Lands and projections of an author's own** (2026-12-26, C3-maps, on `c3/maps-lands`). `P.Lands(source, name=, only=, fit_coast=False)` is a file of GeoJSON or TopoJSON or `{name: outline}`, longitude first; areas of one name are one land. `parts = world.lay(P.Lands(...))` puts them over a map (`parts["Silla"]`, `.borders`, `.coast`, `.others(...)`), `P.WorldMap(lands=...)` in place of the countries, `P.WorldMap(region=P.Lands(...))` draws only them. `P.Projection(lambda lon, lat: (x, y), latitudes=(-80, 80))` and `P.Projection(distance=lambda c: r, reach=70 * P.DEGREES)`, written with `X`, radians inside. `middle=` is where the projection is true (a longitude, or a place), `look_at` what stands in the frame; both animate.

**Surfaces that answer light with colours of their own** (2026-12-25, for C12-package-shaders). `P.ShaderMaterial("bay.slang", "Wall", lamps=[sun], ...)`, and without Slang `P.PaintedMaterial("#c79db4", lamp=sun, shade="#463e73")`, where one colour is enough and the others follow from it as with `fox.set_light` on a drawing; by hand a list of two to eight colours, deepest shade first, with `edges=`, `softness=`, `fill=`, `grain=`. Shown as written, whatever the look.

**Names on the parts of a thing in space** (2026-12-25, for `C3-names-in-space`, which builds them). `names = scene.camera.labels({heart["aorta"]: "Aorta", skull.point_at((.2, -.9, 1.1)): "Nasal bone"})`, the plural of `camera.label`: they stand in margins left and right, or `beside=True`; a name goes while its part is hidden, or stays at `hidden_opacity=.35`. `names["Aorta"].seen` is a value from 0 to 1. `thing.point_at((x, y, z))` is a spot in the thing's own space that goes along with it.

**What flows along a path** (built). `P.Flow(cell, along=vessel, count=260, speed=1.2)`: an ordinary object of many, as `P.Copies`, with `gap=` or `count=`, `evenly=`, `offset=`, `width=`, `turn=`, `full=False` and `stop()`; `speed` is in units a second along the line. Beneath it `curve.at(share=)` and `curve.at(distance=)`, with `.place`, `.turn`, `.beside(offset)`, live.

**What a lamp reaches, and its gloss** (2026-12-25; built by 3d-light; from two authors' shots by candle and at sea).

**A scene's light** (the owner, 2026-12-26; built). A 3D scene with lit things has a light and a finish without a word: one strong lamp from the left, a cool edge, little fill. `P.Scene(light="day" | "clean" | "evening" | "backlit" | "night" | None)`, `P.Film(light=)` for all of its scenes; `scene.light["main"]` and `["edge"]` are `P.Lamp`s, said in lux. **`scene.light["fill"]`** is the light from all round: without a colour it is measured, what surfaces throw back; `strength` multiplies it, and `P.Scene(fill_light=.3)` is the short form of that. With a colour it is an even light of the author's own and nothing is measured any more; an evening's blue from outside, by which a red wall still colours the floor, is the sky's: `P.Scene(sky="#7fa6e6")`. Clean mathematics on a bare black page keeps its look.

**Light through a thin sheet** (2026-12-26; C5-3d-content, 3d-light; not landed as of the 55th). `translucent=.4` is the share of matte light that goes to the other side, `translucent_color=` its colour (the surface's own unless said), on surfaces, `P.Material` and copies: a leaf, a curtain, paper, a lampshade, `P.Sphere(translucent=.6)` with a lamp in it. `clear` takes its share first, then `metalness`, and `translucent` divides what is matte of the rest. It is of a sheet without thickness: a body's own depth is `inside=`, and both on one thing are refused.

```python
rim   = P.Lamp((2, 3, 4), size=(1, .3), aim=girl, only=girl)       # for her alone; a list, a group or a part by name too
sun   = P.Lamp(direction=(-.8, -.5, .6), exclude=water)            # for everything but the water
moon  = P.Lamp(direction=(1, 0, .3), specular=0)                   # lights the sea and lays no sheen on it
glint = P.Lamp((0, -1, 2), size=(.1, .1), diffuse=0)               # is seen mirrored and lights nothing
hair  = P.Strands(points, thickness=.0002, color="#2a1a12", specular=0)   # takes no white gloss from any lamp
```

- What a lamp isn't for neither takes its light nor stands in its way, so a lamp for one figure may stand behind the wall. A group is what is in it at each moment.
- `specular` and `diffuse` are shares, 1 as it comes, and a lamp's own numbers (rule 4). They are the words that Blender, USD and glTF have, so no `gloss` beside them. On a surface `specular=` scales what `roughness` spreads; a matt thing is `specular=0`, and never a guess at `metalness`.
- A lamp that shines all round is `P.Lamp(candle, radius=.03)`, above.

**How much of the light reaches a part of a drawing** (2026-12-26, C2; built). `mouth.set_light(share=.4)`, with no lamp named, is said of a part that lies in a hollow, before or after its figure is lit: it takes from the shade as from the lamps' light. `share=door.value` follows a value. A depth that shades by itself will be said by the part's form, as `P.Dent` is, and `share` then overrules it.

A thing that shines lights what is about it, without a word; `lights_others=False` leaves it seen to shine only, as `casts_shadows=False` leaves it seen and without a shadow (3d-light).

**A turn in space** (built). `P.turn(angle, axis)`, `P.turn(x=tangent, z=normal)`: where the thing's own axes point, the first exactly, the second as nearly as it can, one alone by the shortest way; of arrays, a row each. It is what the guide teaches in place of `P.quaternion`, which goes on working; wherever a turn is taken a 3 × 3 rotation matrix is too, its columns the thing's own axes in the world. For a camera there is `up=` beside `look_at`, in place of `roll`: `scene.camera.set(at=p, look_at=p + forward, up=up)`, also from arrays. `thing.turn_to(turn)` turns a thing to it from how it was made, at a line, in `.animate` and in `.always` (built).

**Shapes by samples** (2026-12-25; `P.Mesh.from_samples` is built, `P.Strands` isn't; [the page](2026-12-25-shapes-by-samples.md)). The same form as rows and fields, and one word for both kinds: the faces are given once, or with each sample.

```python
sea  = P.Mesh.from_samples(24, points, faces)                                        # samples x points x 3
sea  = P.Mesh.from_samples(24, dict(place=points, velocity=v, foam=foam), faces, color_by="foam", palette="viridis")
face = P.Mesh.from_samples(24, [(points0, faces0), (points1, faces1), ...])          # a flip book
hair = P.Strands.from_samples(24, points, thickness=.0002)
sea.animate.set(speed=0)                                                             # held; its own time has the words above
```

`P.Strands(points, thickness=, color=)` is many round threads as one object: hair, ropes, grass, streamlines. `points` is strands x points x 3, or a list where they differ in length; `thickness` one number, `(root, tip)`, or a number a strand or a point; `strands[17]` is one of them, followed.

**A view: what a camera sees, as a picture** (2026-12-25; built; the paint `P.ViewPaint` with the 54th; [the page](2026-12-25-views.md)).

```python
inset = P.View(P.Camera(look_at=well, distance=2), width=4, height=4)   # this scene, through another camera
scene.add(inset.to_corner(P.UR), P.Line(inset, inset.project(well)))
plan  = P.View(P.Camera(elevation=P.PI/2), exclude=roof)                # without the roof
cell  = P.Stage(membrane, pores, lamp, sky=None)                        # a set beside the scene, with a camera of its own
scene.add(P.View(cell).next_to(leaf))                                   # cell.camera, or P.View(cell, camera=...)
day, night = P.View(only=[engine, sun]), P.View(only=[engine, moon])    # the scene's own camera, other lamps
memory = P.View("shots/02_area.py", trim=(12.5, 20), speed=.5)          # another shot
again  = P.View(time=8, speed=0)                                        # this scene as it stood at 8 s
wall.set_color(P.ViewPaint(cell))                                       # on a surface; as emission= it lights the room
```

- What comes first says what is looked at or through: a camera (this scene), a stage, or another shot. `trim`, `speed`, `loop` and `time` are footage's words and mean the same. `P.View` is the object, `P.ViewPaint` the paint, as with images and footage.
- `P.Stage` and not `Space`, which in a kit with layouts reads as room between things. What stands on a stage is an ordinary object: played, moved and lit on the same timeline, `cell.add(x)`, `cell.camera`.
- `P.View(only=pendulum, given={mass: 4})`: a tracker with another value in this view alone, for one machine light and heavy side by side. A script can't read such a tracker as a plain number.

**Data made from data** (2026-12-25; of these `P.ShaderField` alone is built; [the page](2026-12-25-data-from-data.md)).

```python
bins  = balls.histogram(lambda r: r.place[0], bins=40, range=(-4, 4))    # rows with low, high and counts, as numpy's
total = P.DecimalNumber(sales["value"].sum())                           # a column by its name: sum, mean, max, cumsum, rank
crowd = P.Field.density(balls, reach=.3, y=(-3, 3), x=(-4, 4), cells=(192, 256))
E     = P.ShaderField("charges.slang", charges=charges, z=(-2, 2), y=(-2, 2), x=(-2, 2), cells=(64, 64, 64))
lines = P.FieldLines(E, start=points, length=6)                         # without Slang; they follow a charge that is dragged
paths = P.ShaderRows("follow.slang", "Follow", count=400, field=E)      # its columns are the fields of the shader's Row
```

The words are numpy's and pandas', since every author knows them. A field's axes are said as in `P.Field`, in the array's order. An author who doesn't write Slang has `FieldLines`, `density`, `histogram` and the sums; whoever does has `ShaderField` and `ShaderRows`.

**Rows by a shader, and lines of rows** (settled 2026-12-27 with visual-quality-advisor, who builds them; `P.frame_of` is on `main`, `P.ShaderRows` and `P.Lines` in no landing yet, and provisional until the shader's side is whole).

```python
rows = P.ShaderRows("ink.slang", "Crease", count=4, skin=actor.mesh("face"), frame=actor, smile=0,
                    range={"place": ((-1, -1, -1), (1, 1, 1)), "there": (0, 1)})
ink  = P.Lines(rows, stroke_width=3, color=P.BLACK)
```

The columns are the fields of the shader's `Row`, in their order; `range=` holds what each may reach, any other keyword is a value of the shader's. `frame=` is the thing in whose space the rows are, and what is drawn from them goes along with it by itself (`P.frame_of(thing)` for a frame of one's own). `P.Lines` reads columns by name: `place`, `line`, `there` or `shown`, `width` (multiplies `stroke_width=`), `color` (multiplies the stroke's, white unless said), `opacity`. The eye is the camera's and never given by a script.

**Things scattered over a thing** (2026-12-26, from what authors wrote by hand for fur, seeds, rivets and brush strokes; built by C5-3d-content, in the 55th). `P.Rows.on(thing, count)` is a table of rows whose places lie on it and stay there as it moves, bends and grows; what is drawn there is `P.Copies` as ever.

```python
fur   = P.Rows.on(bear, 60_000, up=lambda r: r.normal + P.IN, tint=lambda r: P.interpolate_color(LIGHT, DARK, r.chance))
grass = P.Rows.on(hill, gap=.03, where=lambda r: r.normal[2] > .8)          # as many as fit, none on the cliffs
trees = P.Rows.on(hill, 400, gap=2, up=P.OUT)                               # upright on a slope
studs = P.Rows.on(ring, 300, offset=.02, size=lambda r: .7 + .6 * r.chance) # off it along the normal; both grow with the thing
```

A row has `place`, `turn`, `normal`, `uv`, `chance`, `grown`, and the thing's own `value` and `color` there; a stated column takes the place of ours and may read it. The first ones of a larger count are the same, so a film tried with 300 keeps its look with 60,000. Places of one's own need no count: `at=points` takes the nearest on the thing to points of the scene, `uv=pairs` places by the surface's own u and v, as `r.uv` has them. `side=scene.camera` (or a lamp, a thing, a point): of a sheet seen from both sides, the rows stand on the side that one is on. `along=` is the way each one's x lies: `"u"` or `"v"` for the surface's own, or a direction, which is laid in as the thing stands at that line and goes with it, for a grain belongs to the wood. `up=P.OUT` stays the scene's, for a tree belongs to gravity. `P.Rows.inside(body, count, gap=, where=lambda r: r.depth > .1)` fills a body (55th), and there `r.own` is the place in the thing's own space, `r.color` its picture as worn, `r.image("mask.png")` another laid over it. `P.Rows.along(thing, count, gap=, edges=, corners=, inset=)` lays them along a line, a drawing's outline, a sheet's rim or a solid's edges (55th): `edges="rim"`, an angle, or a rule of the edge. Later: a drawing's filled area.

**One scale from value to colour** (built). One colour, one meaning, across a film: the scale is a thing of its own, called like a function, and handed on where a palette goes.

```python
heat = P.ColorScale("inferno", (0, 40))                      # a palette's name, colours, or colours with their values
ground = P.ParametricSurface(f, color_by="height", palette=heat)
dot = P.Dot(color=heat(probe.value)); bird = P.Copies(lambda r: P.Dot(color=heat(r.heat)), rows)
bar = P.ColorBar(heat, unit="°C")                            # its key, with ticks as an axis has
scene.play(heat.animate.set(range=(0, 60)))                  # everything that wears it goes along
kind = P.ColorScale({"ill": P.RED, "well": P.BLUE})          # names in place of numbers; its key is P.ColorBar too
```

`missing=` is the colour of what has no value; `log=True` spaces it by ratio. `palette=` with `color_range=` stays for one thing alone.

**Light into colour** (built). `P.color_of(wavelength=532)` in nanometres, `P.color_of(temperature=3200)` in kelvin, `P.color_of(spectrum=values, wavelengths=(380, 780))`, by the eye's own curves; any number may be a value that changes. It gives light: it can be brighter than white and lie outside sRGB, and goes wherever a colour goes, `P.Lamp(color=...)` and `emission=` above all.

**Chance in a formula** (built). `X.random(seed, r.number)` is a number from 0 to 1 that holds still, the same function under the same name as in an author's shader. Where the numbers don't depend on a formula, a column by `np.random.default_rng(4)` does as well today.

`unlit=` takes a share from 0 to 1 and is animated, once it is drawn: from lit to its own colour.

**Cloth, wind and the sea** (2026-12-25; built, cloth and wind with the 54th; `P.Push` and `guide_to` aren't; P3-simulation's page, `2026-12-25-simulation-design.md`, and C5-water's, `2026-12-25-water.md`).

```python
scene.add(P.Wind((7, 0, 0), gusts=.5))                                   # blows on all that gives way: cloth, strands, smoke; only=, exclude=
flag   = P.Cloth(width=3, height=2, fabric="nylon", pinned=(P.LEFT, pole))   # stands, as a box of that width and height
spread = P.Cloth(width=1.8, depth=1.8, fabric="linen", touches=[table, floor])   # lies
clew = sail.pin(corner, to=yard, slack=.02);  sail.release(clew)          # at a line, or P.Do(...).at(cue)
scene.play(P.Push(flag, (0, -40, 0), near=corner, radius=.3, run_time=.2))
scene.play(flag.animate(run_time=3).guide_to(folded, strength=.7))       # in this shape when the play ends
sea = P.Sea(wind=14, fetch=200_000, swell=1.5, foam=1)                   # wind: a number, a vector or a P.Wind
sea.add_wave(height=18, at=(0, 60), when=voice.cue("then"))              # its crest stands there at that moment
ship.always.float_on(sea);  buoy.always.move_to(sea.point_at((3, 9)))
```

`pinned=` takes a pair, a list of pairs, or an edge alone; `hem=.05` is a sewn seam, `settle=3` how long it has moved when the scene begins, `inertia=0` to 1 how much of its group's motion it feels. `--draft` works simulations out coarsely.

**Smoke** (2026-12-26, P3-simulation; built, 54th) is something let into the air that carries it, by the same `P.Wind`: `P.Smoke(ship.point_at((0, 0, 3.2)), radius=.5, speed=2.5)` from a mouth, `P.Smoke(cup, kind="steam")` from a thing's skin; `kind=` "wood", "steam", "oil", "dust", "incense". `amount=` and `density=` are 1 as the kind is, and `amount` 0 stops it while what is in the air drifts on; `heat=` in kelvin above the air, `lasts=` in seconds, `finest=` in metres, `touches=` what it can't go through. It is a field, `smoke(x, y, z)`. Another medium (ink in water) is a word later; `P.Fire` will stand beside it.

What pushes, waves and guides is placed on the timeline and never by `at=4` or `time=6`, since a film hangs on its words; `when=` takes a cue, an item's `.start` or `.end`, or seconds of the film. The sea also has `current=`, `clear=`, `ground=` and `rain=`, and `P.ClearSky(...)` is what stands over it (C5-water, 52nd). A relation is said by the thing that follows.

**Loose things** (P3-simulation; built, 54th). What falls, rolls and knocks over:

```python
loose = P.Loose(blocks, ball, touches=floor, held=ball, kind={blocks: "oak", ball: "steel"}, velocity={ball: (4, 0, .5)})
loose.release(ball)                                                  # at a line, or P.Do(...).at(cue)
P.Loose(P.Copies(P.Sphere(radius=.01), P.Rows(place=places)), touches=bowl)      # each copy by itself, with columns of its own
P.Loose(hammer, together=hammer, touches=floor)                      # a group that holds as one
```

`mass=`, `bounce=`, `friction=` and `spin=` are said for all or thing by thing, as `kind=` is. Loose things meet each other without a word, and what has come to rest stands still. `P.Scene(gravity=)` holds for cloth and smoke too. A copy of a loose thing isn't loose. Refused by name for now: `.hold()` after a release, `together=` after a play, drawings, and figures or cloth that touch. `vase = P.Shards(P.SolidOfRevolution(profile), 60, at=, rough=, inside=, holds=, seed=)` is a thing in pieces that fit: it looks as it did, and as a loose thing it breaks where something hits it too hard. Later: `P.Push` on loose things.

**One vocabulary of acting** for a drawn figure and a solid one (2026-12-25; C2-rigs builds it for drawings). A word that says something of the figure holds for both: `P.Act`, `P.Walk`, expressions by name with amounts, `blink`, `look_at(thing, head=.8)`, `turn`/`nod`/`tilt` counted from the body's own front, `hand.reach(thing)`, `.release()`, `alive`, `P.Spring`. A word that says something of the drawing keeps a name of its own: `P.Drawings`, `along`, `marks`, `over`, `behind`, `ink`, `view`, a joint's angle in the picture's plane, an arm's `stretch`. A solid figure gets a direction or a place where a drawing has such an angle, and nothing is renamed for it.

**The finish of the picture** (words agreed with C4 on 2026-12-24; built). They are the camera's, plain or animated, and the same words serve a whole film where `look` is given:

```python
scene.camera.set(bloom=1, halation=.5, grain=1)                    # 0 is none, 1 the natural amount
scene.camera.set(exposure=-.5, contrast=1.1, saturation=.9)        # exposure in stops, over the whole picture
scene.camera.set(tint_darks=P.BLUE_E, tint_lights=P.YELLOW_A, tint=.3)
scene.play(scene.camera.animate.set(bloom=2.5, exposure=1))        # animated like any number
```

`bloom` goes a little over 3.5, and `bloom_from=1` is the brightness it starts from; `contrast_around=` is the grey that a contrast leaves alone; a tint colours and brings no brightness of its own. A `P.View` has none of them and refuses them: the finish is one for the frame.

**A bending, an inside, a mark** (2026-12-25; `P.ShaderMatter` and `inside=` are on `main`, `bent_by` and `P.Mark` in the 55th, `P.Matter` isn't built; the pages: [bending](2026-12-25-bending.md), [inside](2026-12-25-inside-a-body.md), [marks](2026-12-25-marks.md)). What a group or a body has once, said once:

```python
quake = lambda x, y, z: (x, y, z + .3 * X.exp(-x * x) * X.sin(6 * x - 9 * P.time()))
town.bent_by(quake, stiff=[lighthouse, bridge])            # surfaces and lines bend; trees, lamps, names ride without a word
town.bent_by(None)                                         # straight again

rock = P.Box(4, 2, 1, inside=lambda x, y, z: strata(z))    # a colour, or one by place; strata = P.ColorScale([...])
wax  = P.Cylinder(1, 3, inside=P.Matter("wax"))            # matter by its name: "wax", "skin", "marble", "milk", "smoke"
sea  = P.Box(9, 9, 2, inside=P.Matter(tint="#7fb8c9", after=1.5, cloudy=.1))
milk = P.Matter(color="#f4efe2", reach=.004)               # light gets 4 mm into it
lit  = P.Matter("smoke", emission=lambda x, y, z: heat(gas(x, y, z)))
rust = P.ShaderMatter("rust.slang", "Rust", finest=.002, edge=.03)   # finest: the shortest way, in metres, on which what it says changes
wax.depth_at(x, y, z)                                      # how far below its skin, below 0 outside: numbers, arrays, live values

name  = P.Mark(P.Text("1998"), on=bottle, at=(0, -1, .4), width=.6)
crack = P.Mark(P.Curve3D(points), on=[wall, door], width=.03);  scene.play(P.Create(crack))
wet   = P.Mark(P.ImagePaint("stain.png"), on=wall, at=q, width=2, sheer=True, coat=1)
ring  = P.Mark(lambda x, y, z: X.abs(X.hypot(x, y, z) - 1) < .05, on=protein, at=pocket, color=P.YELLOW)
label = P.Mark(P.ImagePaint("label.png"), on=bottle, around=True)
grid  = P.Mark(plan, on=landscape, facing=P.OUT, sticks=False)      # stays while things pass under it
steps = P.Copies(P.Mark(sole, on=sand), prints)
```

- `bent_by(f)` reads like `cut_by`: what stands so from this line on, in the group's own space, for whatever is in the group at any time; a second line bends what the first has bent. `stiff=` names what goes along in one piece, as `leave=` does for a cut. A share of it is a value in the formula; `town.animate.bent_by(f)` goes there straight from how it stands. Manim's `apply_function` moves the points once, and its docstring names this one.
- `inside=` is a word of every solid, in the constructor, `.set(...)` and `.animate`, and one word for whatever asks: a cut face, wandering light, clear and cloudy bodies. A plain colour is opaque. A body with cloudy matter is said by what white light looks like after a length (`tint=`, `after=`) and by `cloudy`, the share of it that goes another way over that length, 0 to 1 (nothing cloudy: `clear=`, below); a dense one by `color=` and `reach=`, how far light gets in. The two sets aren't mixed: refused by name. **x, y, z are metres from the solid's middle along its own axes; what the constructor says is its shape, and what is done to it later (`scale`, a group) stretches it.** `emission=` as on a surface; `forward=` is there and named matter brings its own. Every number may be a formula of x, y, z in the body at rest.
- `P.Mark(what, on=)`: `what` is a drawing, a paint, a curve in space or a rule of the place. It lies where its thing stands at the line that adds it, and goes along from there. `sheer=True` changes only what it states and lets the rest through; `blend=` is C2's. An animation of a drawing (`Create`, `Write`) given to its mark is the drawing's. `P.Mesh.from_samples(..., sliding=True)` says that the points slide through the material.

**A mark, as it is built** (C5-3d-content, 55th). Beside the words above `up=`, `depth=`, `soft=`, `side="back" | "both"`, `height=`. Refused by name for now: videos and drawings that change as a mark, `around=True`, and marks that stick to what bends.

**Is it seen through, does it glow, or is light lost in it?** Three words, one question each (2026-12-26). `clear=` for what is seen through and bends light, `translucent=` for a thin sheet that glows when a light stands behind it, `inside=` for a body in which light wanders and is lost. **`clear=`** (built, in the 55th) takes a name, `"glass"`, `"frosted glass"`, `"water"`, `"ice"`, `"diamond"`, `"ruby"`, `"sapphire"`, `"emerald"`, `"amber"`, `"whisky"`, `"air"` for a bubble; `P.Clear("ruby", after=2)` changes one, `P.Clear(ior=1.77, tint="#c8102e", after=.4, roughness=0, thin=False)` states one. The faces are said by `clear=`, what is within by `inside=`; `tint=` with `after=` is the short form of an inside that only colours. Both on one body (milk in tea) come later. Bodies in one another need no word: the smaller rules.

**A point of light** (2026-12-25; built). `P.PointSource(at, strength=1, color=)`, in space and on drawings: a star, a far lamp, a spark, a welding arc. It is as bright in the picture however near the camera is. `strength=1` is the brightest that stays a point, above that the camera's glare shows; `color=P.color_of(temperature=5800)` goes there. It lights nothing: a lamp stands beside it. `P.Star` is Manim's shape.

**Sparks** (built by C12, 2026-12-28, from C5's proposal). `P.Sparks(at, direction, spread=, speed=(slow, fast), rate=, lasts=(short, long), size=, color=, floor=)`. `direction=` and not `toward=`, as on a lamp and a cylinder; `floor=` a height or a thing, as on `P.Haze`, and not `bounces_on=`; `falls=` and `air=` are 1 as on earth. `count=` in place of `rate=` for a blow, `begins=` and `ends=` moments of the script, `bursts=` the share that ends in a star. What each keeps of a value is the one at its birth, and it takes along the speed that `at` has then. `sparks.flicker` is how much of their light burns at a time, a value for the lamp beside them: 1 is a stream's average (C5's wish; not `glow`, which is a light round a thing).

**A value through stops** (built, from C5-cinematic-3d's first form). `view.distance = P.stops({0: 42, 1.2: 43, 3.2: 82, 8: 53}, ratio=True)` is what a shot is, second by second: a value for whatever takes one, copies' formulas included; numbers, points and colours. It never swings past a stop, starts and ends at rest, and a stop outside the shot makes it begin or end in motion. Seconds are the film's, as in `.at(...)`, and a stop may be a moment of the script, `{0: 1, voice.cue("two"): 3, go.end + .5: 5}`; `time=` is another clock, `X.time() - row.late` for copies one after another. `ratio=True` goes by equal factors, for a distance or a size.

**One shape into another** (2026-12-26). `P.Transform(a, b)` is a change inside the object (built): while it goes on, `a` can be moved, turned and painted, a second change of its shape may begin, and what follows `a` goes by the outline as it is. `a.animate.become(b, match_center=True)` changes the shape where `a` stands (built). `P.Transform(a, b, as_one=True)` takes two drawings of many parts as one picture, and `same=[(place, place), "hand"]` says which places are the same in both, by points or by a name that both have; a picture on either side is taken so by itself. That holds for the whole family (`ReplacementTransform`, `Restore`, `.animate.become`). Built by C2-shapes-svg. `P.GrowFromEdge(bar, P.DOWN, stretch=True)` grows a thing in that one direction only.

**Going along** (built, 54th). `cup.attach_to(tray)`: from that line on the cup goes, turns, grows and leans with the tray as it lies to it then, drawn or solid, a loose or falling thing too, until `cup.detach()`, and stays where it is. It joins no group and keeps its colour and its place in the order; what is done to it meanwhile is done there. `hat.attach_to(girl["head"])` takes a part. What only keeps a distance goes by a place, `label.always.next_to(dot)`.

**Axes, ticks, grids and curves in space** (2026-12-26). `P.ThreeDAxes(stroke_width=2.5)` and `P.Curve3D(f, stroke_width=3)` are drawn as lines, as wide on the screen from near and far, ticks square to the axis as it is seen; `thickness=.014` makes lit rods and tubes. `grid=True` or `("xy", "xz")`, then `ax.grid`; `smears=False` keeps a moving line sharp. The owner chose lines as what they are without a word: that is turned on in the landing whose Macs draw them (they are Vulkan's alone at first), and until then they are rods.

**A window as a view** (2026-12-25, C7 builds it). `P.View(window, width=5)`: an outline without a fill is a window, which isn't in its own picture and gives the view its shape, so `P.Circle` is a round magnifier; anything else is a thing, shown in the rectangle of its box. `window.animate.move_to(...)` moves what is seen.

**The camera's finish as one word** (2026-12-25, C4). `scene.camera.vignette = 1` darkens the corners as is usual; `scene.camera.finish = "film"` is the whole set and `None` takes it off, single words after it changing it. A camera move in a 3D scene for which nobody says a length takes one by its size. Named lights are `P.Scene(light=)`, above.

**Clouds** (2026-12-25, C12-densities builds them). `P.Cloud("cumulus", at=, width=, density=1, age=1, wind=, seed=)`; "congestus" and "cumulonimbus" beside it. `at` is the middle of its base; `age` goes from 0, nothing yet, over 1, full grown, to 2, gone. A sky of many is a loop, later `P.Copies`.

Beside the named kinds stand `P.Cloud(function)`, where the function gets a `P.Puffs` (`c.puff(place, radius, torn=)`, `c.lot(a, b)`), and `P.Cloud(P.Rows(...))`, a puff a row. `P.Smoke` stays the simulated one.

**A sky by its name** (built). `P.Scene(sky="clear" | "sunset")`, and `P.Film(sky=)`; any other word is a colour or a file. It brings its own sun, so it isn't said beside `light="..."`. A sky that changes is `P.ClearSky(elevation=...)`.

**A sky of clouds** (C12-densities, 55th). `P.Clouds(cover=.4, seed=3)`: heaps over the whole sky that shade each other and the ground; `P.Cloud` stays the single one.

**Outputs** (P3, PQ) are chosen on the command line and not in the script: the same film can be made both ways. What a script says about it is a colour outside sRGB.
