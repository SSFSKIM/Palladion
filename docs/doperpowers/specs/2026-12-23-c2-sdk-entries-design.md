# C2's SDK entries: what an author writes

Child of `C2` (`2026-12-05-phase1-studio-visual-core.md`), beside its engine half (`2026-12-23-c2-paints-groups-effects-design.md`). The owner started it on 2026-12-23. The names are agreed with `C3-Manim-Advisor`, the defaults with `light-transport`, what a part of an imported picture is with `C2-rigs` (all 2026-12-23); questions of taste go to the owner with pictures.

**Purpose.** An author can make a film in the look the owner chose (gradients, soft shadows, glows, blend modes), and can bring in artwork and animate its parts. The 2D bar is cinematic (the owner, the same day), so nothing here may shut out what comes next: lines whose width varies, painted backgrounds, focus by depth, rigs, drawn substitutions.

**Three rules the names follow**

1. A Manim name keeps its Manim meaning (`SVGMobject`, `ImageMobject`, `Union`, `round_corners`, a list of colours).
2. A gradient or an image is a *colour*: it goes wherever a colour goes, and `.animate.set_fill(...)` changes it.
3. A shadow, a glow, a blend mode or a blur is a *property of an object*: a keyword when it is made, a `set_...` method after, and so an `.animate` form.

## Five cases

### A sky that turns to dusk

```python
DAY, DUSK = ("#3d8bd4", "#bfe3f5"), ("#1b1546", "#d8467e", "#ffb45e")

sky = P.FullScreenRectangle(fill_color=P.LinearGradient(*DAY), fill_opacity=1, stroke_width=0)
sun = P.Circle(1.1, fill_color=P.RadialGradient("#fffbe0", "#ffd070"), fill_opacity=1, stroke_width=0, glow=True)
scene.add(sky, sun)
scene.play(sky.animate(run_time=6).set_fill(P.LinearGradient(*DUSK)), sun.animate(run_time=6).shift(3*P.DOWN))
```

- `P.LinearGradient(first, second, ...)`: even steps, from the top of the object to its bottom. `direction=P.RIGHT` turns it. A dict says where: `P.LinearGradient({0: NIGHT, .7: ROSE, 1: GOLD})`. A colour may be `(GOLD, .4)`, with an opacity.
- `P.RadialGradient(middle, ..., edge)`: from the object's centre to its edge. `center=`, `radius=`, `focus=`.
- It spans the object's own box and stays with it as it moves, turns, morphs. `start=` and `end=` (points of the scene) or `across=group` give one gradient to many objects, all as they stand before the first play, whatever moved them there: `for hill in hills: hill.set_fill(P.LinearGradient(A, B, across=hills))`.
- `mix="oklab"` (the default), `"srgb"` or `"linear"`; `spread="pad"`, `"repeat"` or `"reflect"`.
- Any colour, place or opacity in it may follow a tracker. One gradient animates to another whatever their stops are, and to and from a plain colour; linear to radial is refused.
- `get_fill_color()` gives the gradient back. What needs one colour (`interpolate_color`) refuses one by name. `set_opacity` multiplies the opacities of its colours, so one of 0 stays 0. While a shape is drawn by `Create`, its gradient spans the finished shape.
- `color=[A, B]` and `set_sheen_direction` mean what they mean in Manim, mixed in OKLab. `set_color_by_gradient` still colours the members of a group one by one.

### A lamp with a glow

```python
lamp = P.Circle(.3, color="#ffc23c", fill_opacity=1, glow=True)
scene.play(P.FadeIn(lamp))                                          # its light comes with it
scene.play(lamp.animate.set_glow(strength=2, size=.4))              # turned up
bulb.set_glow(color="#ffe9a0", strength=1 + .1*X.sin(9*X.time()))   # flickers
curve = ax.plot(f, color=P.BLUE, glow=True)                         # a neon curve; Create(curve) draws both
pool = P.Circle(2, fill_color=P.RadialGradient("#ffd070", ("#ffd070", 0)), fill_opacity=1, stroke_width=0, blend="screen")
```

- `glow=True` is the owner's neon one: the object's own colours, spread by two blurs (0.037 and 0.15 units, which are 5 and 20 pixels at 1080p), added to what lies below, under the object. `glow=P.RED` is a red one; `P.Glow(color=, size=, strength=, mix="srgb" | "linear")` says more. A strength above 1 is that many draws of the one blurred picture, at most 8. The object keeps its colour (the owner, 2026-12-24); `white=.65` lays its own shape over it in white, for the nearly white middle of a neon tube, and animates.
- The glow follows what the object draws at each instant: its trim, morph, dashes, opacity, presence.
- `blend=` on any 2D object: `"normal"`, `"plus"`, `"screen"`, `"multiply"`, `"overlay"`, `"soft-light"` and SVG's others. Fixed for the scene.

### A card with a shadow

```python
card = P.RoundedRectangle(corner_radius=.2, width=5, height=3, fill_color="#1c2740", fill_opacity=1, shadow=True)
scene.play(card.animate.shift(.15*P.UP).set_shadow(offset=(0, -.45), blur=.5, opacity=.5))   # lifted off the page
photo = P.Layer(P.ImageMobject("lake.png", width=5), clip=card.copy())                       # the picture, cut to the card
note = P.Layer(card, words, picture, shadow=True)                                             # one shadow for all three
scene.play(note.animate.set_opacity(.4))                                                      # faded as one picture
```

- `shadow=True`, `P.Shadow(color=, opacity=, blur=, offset=, strength=)`, or a list of them. The default is the light one of three the owner saw (2026-12-24): opacity .34 for the wide shadow, .25 for the narrow one at the foot. A `P.Shadow(...)` is that pair with what it says changed, the narrow one in proportion, exactly as `shadow=True` and then `.set_shadow(...)`; `strength` scales the opacity of both, up to 1. In a list each is one shadow, as it says, and so is an inner one. `P.Shadow(..., inner=True)` falls inside. The offset is the scene's: a card that turns keeps its shadow on the same side. It is a shadow of what is drawn: of the outline where there is no fill. An object fades with what it casts as one picture, so a card at `set_opacity(.4)` shows no shadow through itself; one painted with `fill_opacity=.4` does. Lengths are units; `blur` is the Gaussian's standard deviation.
- `obj.set_blur(.2)` puts any 2D object out of focus, and what it casts with it.
- **`P.Layer(*mobs)`** is a `VGroup` drawn as one picture: `opacity=` fades it without its parts showing through one another, `clip=shape`, `mask=anything` (`mask_by="alpha" | "luminance"`), `blur=`, `blend=`, `shadow=`, `glow=`. Everything but `blend` and `mask_by` animates; `layer.clip` and `layer.mask` are the objects themselves, so an iris is `layer.clip.animate.scale(20)` and a pull of focus `layer.animate.set_blur(0)`. An object is in one layer.
- A shadow and a glow don't count in the object's box: `width`, `next_to`, layouts and `area.place` go by the shape.
- A plain `VGroup` has no picture of its own, so `shadow`, `glow` and `blur` on one are refused, naming `Layer`.

### A character, imported and waving

```python
fox = P.SVGMobject("art/fox.svg", height=3)
print(fox.parts())                                   # its tree: ids, layers, classes, what each is
arm, shoulder = fox["arm"], fox["shoulder"].get_center()

scene.play(P.FadeIn(fox))
scene.play(P.Rotate(arm, 40*P.DEGREES, about_point=shoulder, rate_func=P.wiggle, run_time=1.5),
           fox.animate.shift(2*P.RIGHT))
scene.play(fox.select(".fur").animate.set_fill("#7a8ba8"), P.Transform(fox["mouth"], fox["smile"]))
```

- `fox["arm"]` is the element with that id, else the layer or group with that name. `fox.select(".fur")`, `"#arm path"`, `"g.leg"` are a small part of CSS and give a `VGroup`. `fox[0]` stays Manim's index. A name that is not there says the nearest ones.
- **A part is an ordinary object.** A `<g>` is a `Layer` holding its children, a drawn shape a `VMobject`. Each has its own node under its parent's, whose translation, angle and scale are the file's transform; so what moves the fox carries the arm, and a rig may write a part's own three. `set_fill`, `Transform`, `get_center`, `.live`, `always`, `Create`, `FadeOut` work as on anything drawn here.
- What the file marks hidden is carried as parts that aren't shown: the other mouths and hands are there to swap in.
- Colours, gradients, shadows, clips are the file's; `fox["hat"].set_fill(...)` replaces one. `fill_color=` in the constructor paints the whole file, as in Manim.
- What the file has that could not be carried is said once, by the element's name and line. `strict=True` stops there.
- `P.ImageMobject("lake.png", height=4)` takes a file or an array.

### A badge made of combined shapes

```python
shield = P.Union(P.Circle(1.2), P.Square(2.4).shift(1.2*P.UP)).round_corners(.2)   # inner_radius=.1: only where they meet
face = P.Difference(shield, P.Star(5, outer_radius=.7), fill_color=P.LinearGradient(P.GOLD, P.ORANGE), fill_opacity=1)
rim = P.Outset(shield, .15, color=P.WHITE)            # .15 outside; a negative amount is inside
badge = P.Layer(rim, face, shadow=True)
scene.play(P.Create(rim), P.FadeIn(face), P.Transform(shield, face))
```

- `P.Union`, `P.Difference`, `P.Intersection`, `P.Exclusion`: Manim's names and arguments, on any filled shapes, with exact curves. The result is a new `VMobject`.
- `P.Outset(shape, amount, joints="round")`: the offset path of a shape, inward for a negative amount. `offset` stays the word for a shift. `shape.round_corners(radius)` on any path, as Manim's polygons have it: a corner too tight for the radius takes the largest that fits.
- **Moving operands.** A shape that follows a value makes the result follow it: `P.Difference(plate, P.Circle(r.value))`, `shape.round_corners(r.value)`. That is computed in the engine at each frame and needs a node of its own, so it comes after the plain ones; until then it is refused by name.

### A painted figure, taken apart

```python
head = P.trace("art/head.png", height=4)                    # writes art/head.png.trace.svg beside it
brow = head.select(inside=P.Ellipse(width=1.5, height=.5).move_to((.3, 1.1, 0)))
scene.play(brow.animate.shift(.1*P.UP), head.select(".cream").animate.set_fill("#d8e2f0"))
poses = [P.trace("art/heads.png", crop=(x, 0, 300, 864), height=4) for x in range(0, 1500, 300)]
```

- The second source of artwork beside a drawn SVG: a picture from a painter or an image model, on the same parts, names and rigs. `P.trace` gives an `SVGMobject`; the tracing itself is an SVG file that an author can put right by hand, and an edited one is never written over.
- **What a rig needs of it** (`C2-rigs`): areas that touch have the same curve, point for point; the lower goes on beneath the upper (whole beneath what lies in it, some pixels beneath what lies beside it), so what moves shows neither a seam nor a hole; few points, corners only where the drawing turns; lines apart from areas, each naming the areas beside it.
- **What a film needs of it** (`cinematic-2d`): dark masses are areas in two or three inks with the lines on them kept; an area whose wash stops short of its line reaches the line's middle; about a second for a picture of 1536 by 864, once, since an unedited file is made anew only when the picture or what is asked changes.
- It lies where `P.ImageMobject` of the picture lies, so drawings of one size stay in register when one takes another's place. `P.SVGMobject(page=True)` does the same for drawn files.
- How it works is in `rust/palladion_vector/src/trace/`: colours in OKLab with hue counted double, lines found as what is darker than both sides close by, the borders of the areas as one planar map with each border fitted once.
- A line has one width, its middle one. When the engine draws a width that varies along a line, the tracer has it for each point.

### Paper, cloth, a brush's own texture

```python
coat = P.Square(3, fill_color=P.ImagePaint("art/tweed.png", width=.8), fill_opacity=1)
line = P.Arc(1, stroke_width=40, stroke_color=P.ImagePaint("art/brush.png", width=4, color=INK))
scene.play(coat.animate.set_fill(P.ImagePaint("art/tweed.png", width=.8, angle=45*P.DEGREES)))
```

- **A picture is a colour**, as a gradient is: it goes where one goes, a getter gives it back, and `.animate` moves it. One class for flat shapes and 3D surfaces (`C5`'s `Textures`); the words that place one on a surface's own square place it on a flat shape in the scene.
- **Without a size it covers its shape** in its own proportions: a photograph on a disc. **With one it repeats**: a texture has a size in the scene, whatever wears it. Its place is counted from the shape's middle, not from the scene's, so a photograph given a width stays centred; one sheet over many shapes is asked for by `across=`.
- **It is laid where the shape stands before the timeline** and goes with the shape. A box that is followed at each instant, as a gradient's is, would stretch the picture when the shape's outline changes.
- `offset` counts whole pictures along the picture's own sides, so that 1 is a loop without a jump at any size and turn.
- **In one colour** (`color=`) it is as opaque as the picture is dark: what a scanned brush stroke is, on white.
- Past its edges the 2D function repeats or mirrors it exactly (`cpp/render/coverage2d/src/image.cpp`): copies made of the endless picture, and coordinates in whole numbers, so that no seam shows at any size or turn and both executors agree.
- Not yet: from one picture to another or from a colour to one within one shape (the renderer has one paint for each fill), `Transform` between shapes that wear one, and a picture on letters.

## What holds for all of them

- Any frame drawn alone is the frame of the film (`Scene.to_wire(at=)`).
- What the renderer refuses, the SDK refuses at the author's line: over 3D content only `plus` and `normal`, and no blur under a pixel wide; no shadow, glow or blur on a card in 3D; no gradient on the letters of a text yet (mask a gradient with the text: `P.Layer(panel, mask=words)`).
- The guide teaches each entry in the change that brings it.

## Order

1. Gradients, `blend=`, a list of colours.
2. `SVGMobject` and its parts, `Layer`, `ImageMobject`; shadows, glows, blur; `Union` and its kin, `Outset`, `round_corners`: one branch.
3. `trace(picture)`: a painted or drawn picture as shapes, its areas closed and its lines as strokes along their middle, in a `Layer` of parts (asked for by `cinematic-2d` and `C2-rigs`).
4. `fill_color=P.ImagePaint("paper.png", width=3)`; moving operands; a picture of an artwork with its parts named, for choosing them (`fox.parts()` prints the tree).

## Later

`across=` takes a rig, so that light falls across a body and not each part (`C2-rigs`). Lines whose width and texture vary, and edges soft in one place and hard in another: `docs/doperpowers/specs/2026-12-24-c2-edge-paint-design.md`. Large painted backgrounds (the cinematic bar).
