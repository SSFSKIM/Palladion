# A shader that draws in space

Format page, written 2026-12-25 by the schema's owner on findings by `science-animation`. Status: **draft, nothing built.** To read before it is settled: `C12-package-shaders` (would build it), `C12-densities` (how it is laid among the other layers), `C4-frame-output` (lens and finish), `C9`'s exact renderers, `C3-Manim-Advisor` (the words).

## What it is for

An author who had built none of the engine redrew the study's shot of waves and a spectrum in 35 minutes with four shaders, to within 3 of 255 of the target. Nothing in it is the engine's but the text, the camera's values and the loop. Four of the six things they missed most come from one cause, that a shader can change the finished frame or give a surface its material, and nothing between the two:

- it isn't told the camera, so they rebuilt it and handed a matrix to each shader;
- it can neither stand among solids nor go behind one;
- it runs after bloom and look, so they wrote both again;
- it has no motion blur, since it has one set of values a frame.

So what must be true: **an author writes what a ray meets, and the engine does the rest**: camera, solids in front and behind, glass, shutter, lens, exposure, look, bloom, finish. It is the way to what the engine has no thing for: a nebula by its author's own rule, light bent round a black hole, a field of stars, lines of light by the ten thousand, fire. That matters most for the films that 3D and space are held up beside, because it doesn't wait for us.

## The function

The 3D picture's section 2 already has the contract, a layer's: *a ray, a moment, from this depth to that one; the light it adds and the light it lets through* ([page](2026-12-24-c12-3d-picture-design.md)). This gives it to a package.

```slang
public struct Ray {
    public float3 from, towards;   // in the drawing's own space, `towards` of length 1
    public float near, far;        // what to draw: what lies between these two distances. `far` may be infinite
    public float width, spread;    // how wide a pixel is at the distance s: width + spread * s
    public float start;            // 0 to 1, another for each ray: where a march puts its first step
}
public struct Along {
    public float3 light;           // sent towards the eye, what stands in front of it within the drawing counted in
    public float3 through;         // the share of what lies behind that comes through: 1 for nothing there, 0 for a wall
    public float at;               // the distance where most of that light, or of that wall, is
}
public interface IAlongRay { associatedtype Params; static Along eval(Params p, Ray ray, uint seed); }
```

- **The ray is any ray.** The pixel's is the commonest. A mirror's, a shadow's and the exact renderer's ask the same function, so nothing in it speaks of a pixel's place or of the frame. What a pixel covers is `width` and `spread`, and detail finer than that has to fade, as in every shader.
- **Two pieces give what the whole gives:** `eval(a, c)` is `eval(a, b)` laid over `eval(b, c)`. The engine cuts where a pane or a solid stands and may ask for each piece. Light bent round a black hole is drawn by a function that lets nothing through and reads a picture of the stars in the bent direction; solids behind it aren't bent.
- **It is asked at moments,** with the camera, the node and every value as they are then. So what it draws is blurred like the solids beside it, and what rests is asked once.
- **Its light is scene light,** in the unit of `Material.emitting`: exposed, developed by the look, in bloom and lens as light. In the picture's parts it counts as a density does: `light` in `S`, `through` in `W`. With `shown` its colours are shown as written, as a card's are, and go to `O`.
- **Its values** are a shader's: animated, with pictures, a [sampled field](2026-12-24-sampled-field.md), and textures made by other shaders. The explosion of `science-animation` is this with a field, before any density of the engine reads one.

## The record

```
// ShaderPoint: AlongRay
/// Something in space that a shader draws. Its place, turn and size are the node's, Opacity thins it.
table ShaderBody {
  shader:uint (id: 0);        // a Shader node of point AlongRay
  low:Vec3d (id: 1);          // the box in its own space outside which it is nothing; both absent: everywhere
  high:Vec3d (id: 2);
  shown:bool = false (id: 3); // its colours are shown and no light
  shades:bool = false (id: 4);// `through` dims the lamps' light that passes it
}
```

The box is what keeps it cheap: the engine asks only the tiles it touches. One without a box is asked at every pixel, behind it all or around the eye.

## In steps

1. The function and the record; a kernel of its own writes `light`, `through` and `at` for each pixel up to the nearest solid, at each moment that a tile needs. The whole then takes its place among panes and densities by `at`. That is exact with no see-through thing inside the box, which is the usual case.
2. Cut where panes and layers stand; mirrored rays; shadows from `shades`.
3. Drawn at half the size where the author says so, laid back along the solids' edges: in the explosion that cost under a third at 1080p (7.8 ms against 27 on an L4), and nobody saw it.

**Not in it, and expected later beside it:** a solid by formula, for which the function gives the hit's distance, its normal and a `Material`, and the engine lights it and lets it cast (molecules, fractals, blended blobs); and asking the scene's lamps at a place on the ray, from the grid of lit air. Whoever builds the first leaves room for both.

**Effects stay as they are:** they work on the finished picture, after the finish, with the values of the shutter's opening. The guide says so, and points here for what moves or shines.

## Checks

A ball, a cone and a haze by formula against the engine's own; the two-piece rule at random cuts; one behind glass, in a mirror, half inside a solid; the shutter against the mean of many sharp frames; the study's waves drawn this way against their target, without the look, the bloom and the camera that their author had to write.
