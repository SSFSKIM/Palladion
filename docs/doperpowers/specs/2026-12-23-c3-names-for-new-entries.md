# What an author writes: rules and names for new SDK entries

For sessions that add entries to the Python SDK: C2's paints, groups, effects, SVG and shape operations, C2-rigs, C5-3d-content, C4's outputs and second camera. Kept by C3. The authors are agents who know Manim well and have only [the guide](../../authoring.md) and the docstrings.

**How to settle names.** Write the scripts first: four or five real scenes as an author would want to write them, with no comment on how it works. Send C3 that page and nothing longer. Names under "Proposed" are advice until a page is agreed; the rules are not.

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

## Words that are taken

| Word | Means |
|---|---|
| `color`, `opacity`, `fill_*`, `stroke_*` | as in Manim; every colour in the SDK takes the same forms |
| `radius`, `width`, `height`, `size`, `buff` | scene units; `font_size` alone is in points |
| angles | radians: `30 * P.DEGREES` |
| `run_time`, `start`, `end`, `until`, `fade_out` | seconds; `scene.play(...)` and `.at(...)` place things in time |
| `gain`, `gain_db` | decibels |
| `at` | a place or a moment of the thing it belongs to |
| `within` | the area or axes a thing belongs in |
| `side`, `align`, `direction` | Manim's directions (`P.UP`, `P.UR`) |
| `key` | an object's own name, which an edit keeps |
| `kind="..."` | one of a few variants of one class; a small class each only where they share nothing |
| `P.clip(x, a, b)` | a number held between two others (Manim's), so no function named `clip` cuts shapes |
| yes and no | what the thing does: `casts_shadows=False`, `numbers=True` |

Settled for 3D light (schema 41): `Light(kind="rectangle" | "directional" | "sky" | "fill", ...)`, `angular_size`, `lamp.aim(point, illuminance=)`, `casts_shadows`, `Scene(look=, fill_light=, default_lights=)`, `Surface(normals="smooth" | "flat" | array, crease=)`. For sound: `scene.add_sound(file, at=, time_offset=, gain=)`.

## Proposed

**Paint.** A paint goes wherever a colour goes, so there is no second family of setters: `sky.set_fill(P.LinearGradient(P.BLUE_E, P.ORANGE, direction=P.DOWN))`, `P.RadialGradient(inner, outer, center=, radius=, focus=)`, `P.Picture("grain.png")`. A stop is a colour or `(share, color)`. Manim's `set_color_by_gradient` keeps its meaning (one colour for each member). `.animate.set_fill(another paint)` blends the two where they have the same kind and refuses otherwise.

**Effects.** `mob.set_shadow()` and `mob.set_glow()`, both also as constructor words, `shadow=True` or `shadow=P.Shadow(offset=, blur=, color=, opacity=)`, `glow=P.Glow(radius=, color=, strength=)`. They belong to the object: they move, fade and are copied with it, and are not counted in its box (`next_to`, layouts and `SurroundingRectangle` go by the shape). `inner=True` for the inner ones. `blur=` on an object for a blur of itself.

**Groups.** Manim's `group.set_opacity(.5)` dims each member, and overlaps show. Fading as one picture is a property of the group: `P.VGroup(..., as_one=True)`. `blend="screen"` on an object or a group. `mob.set_clip(shape)` shows only what is inside `shape`; `mob.set_mask(other, by="alpha" | "luminance")`. The clip and the mask are objects that can be moved while they cut, and are not drawn themselves.

**Artwork.** `P.SVGMobject("fox.svg", height=3)` as in Manim, and by rule 3 `art["tail"]` by id, layer or group name, `art.select(class_="leaf")` for several. What the file asks for and the import leaves out is said once, by name and with the file's line.

**Shapes from shapes.** Manim's `Union`, `Difference`, `Intersection`, `Exclusion`. They follow shapes that move, or say that they don't. `shape.offset(.1)` and Manim's `round_corners(radius)` return shapes.

**Rigs.** Bones are named parts too: `fox["elbow"].animate.rotate(40*P.DEGREES)` turns what hangs from it. What pulls a limb to a place is a relation and reads like the others we have, `always` for one that holds: `fox["hand"].always.reach(door.live.get_left())`. A spring is a way to follow a value, not an animation, so it must give the same frame when that frame is drawn alone.

**Drawn timing.** Holding a motion on twos or threes, as animators do, belongs to the object that is drawn so and not to the scene or the play: `fox.set(frames_held=2)`. The camera and everything else stay on ones, and what follows the fox follows where it is drawn.

**3D content.** Manim's solids by Manim's names and sizes (`Sphere`, `Cube`, `Prism`, `Cone`, `Cylinder`, `Torus`, `Line3D`, `Arrow3D`, `Dot3D`, the Platonic solids), `P.ParametricSurface` and `P.Mesh` as they are. `P.Model("robot.glb", height=2)` with parts by name and its own motions as animations: `scene.play(robot.motion("walk", run_time=3))`. The material words are the surface's own: `roughness`, `metallic`, `color` that takes a `P.Picture`. Depth of field belongs to the camera: `scene.camera.focus_on(mob)`, `aperture=`.

**A second camera** is an area that shows something: `page.area("inset").place(P.View(camera))`, so that it is laid out, moved and faded like the rest. Manim's `ZoomedScene` is one use of it.

**Outputs** (P3, PQ) are chosen on the command line and not in the script: the same film can be made both ways. What a script says about it is a colour outside sRGB.
