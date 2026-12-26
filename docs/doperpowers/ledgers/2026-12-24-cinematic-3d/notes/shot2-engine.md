# Shot 2, the apprentice by candlelight, in Palladion itself: how near it comes, and what stood in the way

From C5-cinematic-3d, 2026-12-25. Engine: "the 50th" (`c12/on-50th` 5eb2e90372). Script `src/shot2_engine.py`, shaders `src/shot2_engine.slang`, exporter and skin baker `src/shot2_engine_data.py`, `src/shot2_engine_tex.py`. Models, acting, cloth and hair are the target's own arrays; every surface and every lamp is said again for the engine. Begun 21:00Z, first picture 21:44Z (44 min, of which the exporter took most), near the target 22:55Z (115 min, about a dozen pictures), two seconds of acting 23:20Z, last frames and clip 23:43Z. Minutes below are from the clock where a wall stopped the work, else from memory.

**Look at** `frames/shot2-engine-pair.jpg` (frames 60, 126, 180; engine left, target right), `clips/shot2-engine.mp4` (frames 100 to 150, 1080p: she hears it, looks, and begins to smile).

**In one line:** the face, the eyes, the light and the acting are there; a stranger takes both for the same film. What gives the engine away is hair that is drier and more combed, brass without its neighbours in it, a paler candle, and skin a shade less soft.

## Can her face move?
**Not from a file.** Tried with the smallest files there are, a tube made in Blender, bent by two bones or swollen by one shape key, 1 s long:

| File | What answered |
|---|---|
| A tube on two bones | at `P.Model(...)`: `ModelWarning: MODEL_NOT_CARRIED: Model('skinned.glb'): not brought from the file: skeletons (skinned), held as the file is saved.` At `robot.motion()`: `MODEL_NOT_DRAWN_YET: the animation 'rigAction' moves skeletons (low, up), which is not drawn moving yet. Fix: Write without=('skeletons',) for the rest of it, or move the parts yourself.` |
| A tube with one shape key | the same two, with `morph targets (morph)` |

Both messages are honest and name the way out. **It moves from arrays**: a `P.Mesh` for each frame, shown in its turn by `node.visible`. Every point of her is given for every frame, so the rig's 2166 bones, its shape keys, the cloth and the swinging curls all come through.

| | |
|---|---|
| She, a frame | 435,000 points, 875,000 triangles, and 1,130 curls and 3,000 brow hairs as rods |
| At rest, turned as a whole | 22,600 strands of head hair as rods of three sides, about 3.8 M triangles; room and clock .57 M |
| Package | 827 MB with one frame (most of it hair and pictures), 61 MB more for each further frame; the 51 frames in two packages of 2.34 and 2.27 GB |
| Build | 2 min 36 s and 2 min 29 s, of which about 2 min are my script |
| Drawing | 26 frames in 14.5 s and 25 in 16.5 s, opening included (25 min before, 26 and 28 s): **about .6 s a frame at 1080p with the shutter open**, card shared with path tracers at 100 %, 3 processors |
| One still, warm | .62 to .66 s with the shutter open, .48 s with `--shutter-steps 1`, writing the PNG included |
| The target in Cycles | 15 to 37 s a frame at 160 samples on the same card, so 25 to 60 times the engine's |
| What a flip book lacks | its own motion blur (a mesh stands still through its frame; the camera, the clock's wheels and the hair on her head do blur). At this pace nobody misses it. The storm's way (`notes/shot1-engine.md`) gives it, but only to things that are a grid |

## The walls

| # | What I wanted to say | What answered | How I got past it | Lost | Whose |
|---|---|---|---|---|---|
| 1 | A picture on a mesh by its `uvs`, in a material of my own | silent, and wrong: her lips were on her forehead. `uvs` run upwards for `P.ImagePaint` and downwards for `at.sample` in a `P.ShaderMaterial`. Smallest scene: `src/shot2_engine_upside.py` (same square, same picture, two ways; `frames/shot2_engine/upside.jpg`: one stands on its head) | `v` turned over for all my meshes. A normal picture then stands right too, since its `y` is meant "along falling v" | 10 min | renderer: a fault. `PaintPoint.sample` of the same module turns it over, `MaterialPoint.sample` doesn't |
| 2 | "This lamp is for her alone": four of the shot's lamps (warm light off the brass, a cold edge, an edge on the fingers, the glint) | a lamp shines on all | worked out inside the shaders of skin, cloth, hair and eyes from the lamps' places. They throw no shadow there: the cold edge shone through her head onto the tip of her nose until I put a ball in its way | 25 min | renderer and SDK: a lamp's list of things. The largest gap for a lighter |
| 3 | Dark hair | whatever I set, `metalRough` lays its white gloss on every strand, and at a hand's breadth from a candle dark brown hair is straw blond. No word for less of it | hair as "metal" of colour 0, which takes nothing from any lamp, and all its light worked out in my shader: two glints along the strand and a little body. So hair throws shadows but receives none | 35 min, five pictures: the dearest | renderer: a hair surface (the two glints of a fibre), or first `specular=` on the material. SDK: `P.Strands(points, radius)`: each author will write my `rods()` again |
| 4 | Light inside skin, wax and linen | no word, no trick in the guide | skin: the edge of light runs a little round the form, red the farthest, added to the engine's own light. Wax: a glow of its own by height. Linen: light wrapped round the folds | 20 min | renderer: scattering inside. My red edge can't soften the curls' shadows on her forehead, and that is where it is missed |
| 5 | Brass that mirrors what stands about it | no. A white polished plate under a red ball shows the lamps and not the ball (tried: nothing in guide or SDK speaks of it). Worse, the fill fills polished brass with one flat tone: orange plaster | `occluded(.1)` keeps the fill out, and my shader answers "what would be mirrored here": a warm floor of lit brass inside the case, a dark room, a cold window, broken up by noise | 25 min | renderer: mirrors by a ray, one bounce. The pictures after it are the best advertisement for it |
| 6 | Focus on her eyes, at f/2-something | the camera has no lens (known). An effect knows no depth | every surface's points splatted by numpy into a depth picture for each frame, sheets of them as a texture, a filter of 180 places. First edges were full of holes and grain, because I had strewn points where the camera doesn't look | 30 min with the writing | renderer: `c4/frame-output` is about it |
| 7 | A flame, its halo, light in the smoky air | no thing of light without a surface | the flame a clear card with a picture that glows; the halo three blurs of what is white; the moon's shafts worked out in numpy along each line of sight, on one clear card before the wall. All stand still while the camera moves a little | 20 min | renderer: `c12/densities` (fog, glow), `c12/n6-field` to let it live |
| 8 | Wet eyes that mirror the lit brass and the window of light | no clear coat, no refraction (the guide on models: "what is not drawn yet, a coat of lacquer or thick glass") | worked out in the eye's shader: which lamp panel the mirrored ray meets. Two panels, one flame. The catchlights sit within a few pixels of the target's | 20 min | renderer: a coat. It is the most telling 20 pixels of the shot |
| 9 | A lamp that shines all round | none | three small panels crossed, each shining both ways | 2 min | SDK, `P.Lamp` |
| 10 | `P.ShaderMaterial` over vectors that may be zero | the message of `notes/shot1-engine.md` row 15 | all of them guarded at once | 5 min | nobody's; it would save builds if it named every such place in one go |

My own mistakes: the skin of her body lies on two tiles of coordinates side by side and I baked one, so her hands were black gloves (14 min, most of it baking again); Blender hands a script the *viewport's* shapes, and her shirt was the coarse one, with torn edges and false creases that I first tried to smooth away (25 min; the trap waits for everyone who exports from Blender: set `levels` to `render_levels` first); a strand's direction can't be had from `uv` when `u` is one number for the whole strand (10 min).

## What a viewer sees between the two, most seen first

| | In the engine | In the target | What would close it |
|---|---|---|---|
| 1 | Hair: even streaks, a little dry; curls bright and dotted where they are thin | dark, deep, with a soft band of light and single hairs that catch it | 3, and shadows of strands on strands |
| 2 | The movement in its case: warm, but its light has no place; posts and wheels don't show each other | amber light that goes from plate to plate into the deep, one white glint on the balance | 5; the glint alone is one more lamp |
| 3 | Wax pale, like porcelain, and as bright below as above | yellow at the flame, amber below, light inside it | 4 |
| 4 | Skin a little more like satin; curls throw hard-edged shadows | shadows with a red, soft rim | 4 |
| 5 | The flame whiter, its edge harder | orange at the edge, clear at the foot | light that isn't clipped before the look; 7 |
| 6 | The dark behind the shelf is a little violet and lighter | nearly black and brown | authoring: my air |
| 7 | Tweezers cold and grey | brown, they mirror the room | 5 |

Alike to my eye: the acting, both eyes and where they look, the shirt's folds, the scarf, the window, the light's balance of warm and cold, depth of focus.

## What to build first for this shot
1. A lamp's list of the things it reaches (2). Every lit face in film asks for it.
2. Mirrors, one bounce (5, and half of 8).
3. A `specular` on the material, then a hair surface, then `P.Strands` (3).
4. Scattering inside, for skin and wax (4).
5. Skins and shape keys from glTF: 61 MB a frame become a few kB, and it brings the blur. Until then a page in the guide on the flip book, which works today and is quick.
6. The lens and light before the look (6, 7).
