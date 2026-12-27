# A shader that draws in space

Format page for the ledger's row of the same name. Written 2026-12-25 by the schema's owner on findings by `science-animation`; read the same day by `C12-package-shaders`, `C12-densities`, `C4-frame-output`, `C9`, `Palladion-advisor` and `science-animation`, whose changes are in it. Status: **settled; step 1 is built** on `c12/n6-space` by `C12-package-shaders` (the plan's M10), over `C12-densities`' form for bodies. Not built yet: `moments`, `shades`, one walk for a blurred frame, the lens' disc in `Ray`, what comes through by colour, mirrors. The words are `C3-Manim-Advisor`'s (below).

## What it is for

An author who had built none of the engine redrew the study's shot of waves and a spectrum in 35 minutes with four shaders, to within 3 of 255 of the target. Nothing in it is the engine's but the text, the camera's values and the loop. Four of the six things they missed most come from one cause, that a shader can change the finished frame or give a surface its material, and nothing between the two:

- it isn't told the camera, so they rebuilt it and handed a matrix to each shader;
- it can neither stand among solids nor go behind one;
- it runs after bloom and look, so they wrote both again;
- it has no motion blur, since it has one set of values a frame.

So what must be true: **an author writes what a ray meets, and the engine does the rest**: camera, solids in front and behind, glass, shutter, lens, exposure, look, bloom, finish. It is the way to what the engine has no thing for: a nebula or an explosion by its author's own rule, the air round a planet, light bent round a black hole, fire, a few waves of light. That matters most for the films that 3D and space are held up beside, because it doesn't wait for us.

*Not for lines or stars by the thousand.* A function of a ray would have to find which of 48,000 pieces lie near it, and the engine's own lists for that were up to four times dearer than blended squares. They are marks from a table, `C12-lines-3d`'s.

## The function

The 3D picture's section 2 already has the contract, a layer's: *a ray, a moment, from this depth to that one; the light it adds and the light it lets through* ([page](2026-12-24-c12-3d-picture-design.md)). This gives it to a package. The names are `C12-package-shaders`' to choose; it takes the place of the `Range air(Ray, from, to)` that three sessions had begun.

```slang
public struct Ray {
    public float3 from, towards;   // in the drawing's own space, `towards` of length 1
    public float near, far;        // what to draw: what lies between these two distances. `far` may be infinite
    public float width, spread;    // how wide a pixel is at the distance s: width + spread * s; both may be 0
    public float opening, sharp;   // the lens' disc at the distance s is opening * abs(1 - s / sharp) wide: `opening` is the
                                   // lens' diameter, in the drawing's own units as `width` is; 0 for a closed one
    // pixel(s) and lens(s) give the two widths. A number that differs by ray and frame is inside, for the marching helper
}
public struct Along {
    public float3 light;           // sent towards the eye, what stands in front of it within the drawing counted in
    public float3 through;         // the share of what lies behind that comes through: 1 for nothing there, 0 for a wall
}
public interface IAlongRay { associatedtype Params; static Along eval(Params p, Ray ray, uint seed); }
```

- **The ray is any ray.** The pixel's is the commonest. A mirror's, a shadow's and the exact renderer's ask the same function, so nothing in it speaks of a pixel's place or of the frame.
- **What a pixel covers is given, and may be nothing.** Detail finer than the width has to fade, as in every shader. At width 0 the function gives the line's own value: the exact picture is the mean of many such lines. So nothing divides by the width or marches until a step is below it.
- **Two pieces give what the whole gives,** as a limit: `eval(a, c)` is `eval(a, b)` laid over `eval(b, c)`, and halving the pieces of a march converges. The engine cuts where a pane or a solid stands, and the exact renderer finds a march's error so.
- **Chance:** `seed` is the shader's own and the same for every ray, as everywhere, or a pattern made from it would differ from ray to ray. Where a march puts its first step is the helper's, which counts its steps from the ray's start and not from `near`. It is even over a step and differs between the few pixels of a small square; it is the same in every frame, so nothing flickers. The mean over it is the value.
- **Where along the ray its light lies is the engine's to find** and no answer of the author's (`C12-densities`, 2026-12-25; a distance `at` stood here first). The engine calls the function in pieces, or the marching helper reports as it goes, so a march is written once and nobody writes a second form of it.
- **Its light is scene light,** in the unit of `Material.emitting`: exposed, developed by the look, in bloom and lens as light. In the picture's parts it counts as a density does: `light` in `S`, `through` in `W`, its cover in `C`. With `unlit` its colours are shown as written, as a card's are, and go to `O`.
- **Colour that passes** is kept by channel (root `I4`). One `W` for all three, by luminance, is good where they are close: by numbers over a white page, 0.1 code of 255 off in the mean for smoke whose three thicknesses are 10% apart and 4 at worst; for a strongly coloured glass up to 27. So the first form keeps one, and three come in step 2.
- **What stands behind isn't bent.** Light round a black hole is drawn by a function that lets nothing through and reads a picture of the stars in the bent direction.
- **Its values** are a shader's: animated, with pictures, a [sampled field](2026-12-24-sampled-field.md), and textures made by other shaders at a size that the author states and not the frame's.

## The record

```
// DensityKind: Shader = 6; ShaderPoint: AlongRay = 6. Fields of the Density leaf that a Shader reads:
shader:uint = 4294967295 (id: 4);  // the Shader node, an AlongRay
low:Vec3 (id: 5);                  // the box in the node's own space outside which it is nothing, both or neither; neither: everywhere
high:Vec3 (id: 6);
detail:double = 1 (id: 7);         // over how much of the picture's side a line of sight is asked for each pixel: 1, .5 or .25
```

**It is a `Density` and no kind of node of its own** (settled in building; a table `ShaderBody` stood here). A density already had what the thing needs: a place, a fade and a strength, its order among other air, and a domain, which says whether its colours are light or shown and so stands for the page's `shown`. Still to come, each a field added when it is built: `moments`, how often it is asked within the shutter, and `shades`, whether it dims the lamps' light that passes it.

- **The box keeps it cheap:** the engine asks only the tiles it touches. One without a box is asked at every pixel.
- **One moment is the default,** at the middle of the shutter, smeared along the way that its node and the camera give it at the distance of its light, as every other layer is. That is right for what moves as one, and for what changes slowly within itself: in the explosion nobody could see the blur, which doubled the cost. Something that a *value* moves fast (a disc whose place is a number of the shader) stays sharp so, and its author moves the node or asks for `moments=8`. The engine can't know how fast something inside an author's function moves. It could look, at the opening and the close on a coarse grid, and choose by tile; that is worth trying once there are films to try it on.
- **`detail=.5` from the first step on.** What marches is nearly always smooth: the explosion cost under a third at 1080p (7.8 ms against 27 on an L4), and nobody saw it. Along solids nothing is lost, since the kernel doesn't look at them and each full pixel asks its answer by itself. It is an author's choice, since a fine thread or a hard edge of the body's own wouldn't survive it.
- **A type that spreads its own light by the lens says so** by a constant of its own, and no lens step blurs it again: the same light, wider, with no picture blurred.

## What a script says

```python
nebula = P.ShaderVolume("nebula.slang", size=(4, 4, 2), density=.3)   # the box is centred on 0 of its own space
nebula.move_to((0, 3, 1)).rotate(20 * P.DEGREES)
scene.play(nebula.value("density").animate.set_value(1), FadeIn(glass))
air = P.ShaderVolume("air.slang")                                     # no size: everywhere round the camera
waves = P.ShaderVolume("waves.slang", size=(18, 8, 3), unlit=True, moments=8, detail=.5, casts_shadows=True)
```

An ordinary object of the scene: moved, turned, scaled, grouped, copied, faded. `unlit` is the domain DisplayReferred, as on a surface, and `casts_shadows` its `shades`. The solid by formula will be `P.ShaderSolid`.

## In steps

1. The function and the record. A kernel of its own, as a material's, over the tiles of the box, **leaves behind how the body fills up along each line of sight**: what it covers in the end, and for each of eight equal shares, by cover and light together (a glow covers nothing), the distance at which the share is reached and the light sent up to there. Light and `through` are then known at any distance, by a search among eight and a mix, so everything asks with its own depth: a solid's four samples, panes, cards, drawings at a distance, mists, another body. Nothing jumps when a thing passes through, and one walk serves all. `C12-densities` builds the images and their reading, with its clouds as their first user (its page, "Bodies that are marched"); each author's body has a set of its own.
2. Mirrored rays; `shades`; `W` in three channels.

*To be watched:* between two shares the light runs straight, so a thin bright sheet in a wide haze must not leak into a gap with a pane in it; and what lies behind a wall is walked for nothing until a list of hidden tiles leaves it out.

**A solid by formula comes beside it,** and matters as much: the function gives the hit's distance, its normal and a `Material`, and the engine lights it, lets it cast and gives it a ray's exact outline (molecules, blended blobs, fractals). It should share one kernel with `C12-densities`' solid balls, so whoever builds the first of the two leaves room for the other. **Asking the scene's lamps** at a place on the ray, from the grid of lit air, comes later too.

**Effects stay as they are:** they work on the finished picture, after the finish, with the values of the shutter's opening. The guide says so, and points here for what moves or shines.

## Checks

*By the build,* at sampled rays: no light below 0, `through` from 0 to 1, no number that isn't finite, width 0 tried once, and two pieces against the whole at random cuts, within a march's own error; each failing with the author's line. The cost bound holds for a ray and is multiplied by moments when a frame is planned.

*Of the engine:* a ball, a cone and a haze by formula against the engine's own; one behind glass, in a mirror, half inside a solid, with a pane passing through it; a glow that covers nothing; a thin sheet in a haze; the shutter against the mean of many sharp frames; the study's waves drawn so against their target, without the look, the bloom and the camera that their author had to write. The exact renderer asks the same function along its own lines, compiled for processors, which `C12-package-shaders` hands out beside the GPU's code.
