# Materials written as shaders, exactly

> What the exact renderer draws where a surface wears a shader of the package (`P.ShaderMaterial`), and what the engine approximates. It continues [What 3D light is, exactly](2026-12-24-3d-light-definition.md), whose letters and rules hold wherever this page says nothing. Written 2026-12-25 by `C12-package-shaders`, who owns the interface ([shader.slang](../../../shaders/package/palladion/shader.slang)); what arrives at a painted surface was stated by `3d-light`; the rules of asking are agreed with `C9-reference-hardening`. A line marked *(choice)* is Palladion's.

## Where and how often the code is asked

- **At each place that a sample sees.** The shader is a function of one place `x` of the surface, one instant and one direction `v` to who sees it. The picture is the mean of what it gives, over the pixel, the lens and the shutter. The code runs again for each; nothing it returns is held over.
- **A place seen in a mirror is asked too,** with `v` towards the mirror's point, and answers what is mirrored there.
- **As for a picture 1024 times finer a side** *(choice)*. A shader filters its own detail by what a pixel covers, which an exact picture must not see, and it may divide by it. So the changes to the next pixel (`...X`, `...Y`) are a 1024th of the picture's, never 0, and `steps` is 1024. `pixel` and `frame` are the picture's own: a line that is written as so many pixels wide, or as a share of the picture, is as wide as in the engine's.
- **The parameters** are those of that instant.
- **`seed`** is one 32-bit number for a shader: made from the bytes of its source and its type's name (`scene::shader_seed`), and from nothing else: the first four bytes, the lowest first, of BLAKE3 over the length of the string `palladion.scene.shader-seed.v1` as 8 bytes and the string, the 32 bytes of the source resource's own hash (BLAKE3 of what it holds), the length of the type's name as 8 bytes, and the name; every length with its lowest byte first. So it is the same at every place and texel, in every pass, at every size and instant, and for every node that wears the shader. What differs from place to place is what the code itself gives `random`: its `cell` and `number`.
- **A texture** is read as the light page reads an image, at full size, linear or nearest as its sampler says: the changes are so small that no smaller copy of it is meant. One that a shader makes (`P.ShaderTexture`) is made as the engine makes it, texel by texel, in 16-bit floats or 8-bit as its format says, and then read so.
- **A grid** (`Field1` to `Field3`). Sample `i` of an axis lies at `first + i · step`, so the first and the last of `n` lie on the ends of what is covered, `(n − 1) · step` apart, and not half a cell in. `at(place)` is linear between the two samples round it along each axis (of the nearest one where the column says so), `sample(i)` a sample itself. Past the ends, each axis as the field says: it keeps the end's sample; it runs back, each end's sample once; or it starts again, and then sample `n` is sample 0, so that the period is `n · step`. Between two moments: linear; by a cubic where slopes are given; or carried along a flow, each sample's place first, then mixed. A column of `Light` with an alpha is mixed multiplied by its alpha and divided by it after; one of `Color` is mixed as plain numbers, encoded as they stand and its alpha apart, and made linear after that.

## What it is told (`MaterialPoint`)

`M` is the surface's matrix at that instant, `g` and `n` the light page's normals at `x`, both on the side that is seen, *before* any image of the surface's own, which a surface with a shader has none of. `right` and `down` are the places where the lines of sight a step to the right of and below this one meet the plane through `x` square to `g`. For a line of sight under 1e-4 of the plane, that sine counts as 1e-4 of its sign.

| Field | |
|---|---|
| `position` | `x`, in the scene |
| `positionX`, `positionY` | `right − x`, `down − x` |
| `own`; `ownX`, `ownY` | `M⁻¹ x`; the linear part of `M⁻¹` on `positionX`, `positionY`. Of a surface that bends or wears a skin: the place at rest of `x` on its triangle, and how that changes along `positionX`, `positionY` there |
| `normal` | `n`, unit |
| `normalX`, `normalY` | how `n`, made unit at each place, changes along `positionX`, `positionY` on this triangle or this formula, to first order |
| `flatNormal` | `g` |
| `toEye` | `v` |
| `front` | whether the side that is seen is the surface's front |
| `uv`, `uv2`; `...X`, `...Y` | the mesh's, mixed between corners at `x`; a formula's are its `s` and `t`. Their changes likewise |
| `color`, `value` | the mesh's per corner, mixed in linear light; opaque white and 0 where it has none *(in work by `C5-3d-content`; the engine gives zeros until then)* |
| `base` | the surface's own `BaseColor` at that instant, linear, as stated |
| `frame` | the metres that the picture's height covers at `x`'s depth along the camera's axis; in a mirror, at the length of the whole path |
| `tangent` | the mesh's in the scene and its hand, turned over by a matrix that mirrors; its triangle's own where the mesh has none, and four zeros where its `u, v` say no way |
| `pixel` | `steps · max(‖positionX‖, ‖positionY‖)` |

## What it answers: a material (`ISurfaceMaterial`)

The answer stands for the light page's inputs at `x`, before its rules of holding them:

- `base`, `metal`, `roughness`: `BaseColor`, `Metalness`, `Roughness`, held to 0 to 1 by the shader's own functions.
- `emitting(light)`: `emission` is that light, in cd/m2.
- `withNormal(direction, spread)`: `n` becomes `direction`, made unit. One that looks away from the viewer (`n·v < 0.01`) is turned back, in the plane of itself and `v`, until `n·v = 0.01`. `spread` stands for normals that differ inside what was averaged, by a texture's smaller copies most of all: `α` becomes `√(min(α² + spread, 1))`. `flatNormal` still says what lies behind the surface.
- `occluded(share)`: the light from all round is multiplied by `share`, and no lamp's.
- `withOpacity(share)`: the surface's opacity at `x` is its own times `share`.
- `lightOnly(light)`: `L(x, v) = light`, in cd/m2, and no light that arrives is added. It lies in `S`, as all light, and nothing about the surface's matter counts but its opacity.

**Where a ray meets it on the way of light** (all the light, in a mirror or from surface to surface), a material is asked as from the camera: `v` back along the ray, what a pixel covers at the length of the whole path, `lightOnly` and all. What it sends out is its `emission`, or the light of `lightOnly`, which then is all of it; what it hands on is by the matter that it answers there, and its opacity counts as answered. A painted surface has no matter to hand light on with, and what it shows is no light: there it is a matte surface of its own `BaseColor`, which sends out nothing of itself *(choice)*.

In what the engine lets arrive elsewhere the surface counts as the light page has it, by its own opacity alone: a hole that a shader cuts lets no lamp's light through yet *(the engine's rule today; the author is told so)*. An automatic fill's `mean_color` takes the colour stated beside the shader or, unsaid, the mean of the shader's own colours, whatever the code makes of them.

## What it answers: a painted surface (`IPaintedSurface`)

It is told, beside the point, how much light arrives (`Arriving`, next section), and gives its colour itself:

- `shown(colour)`: the very colour that the picture shows, display-linear with white at 1. It lies in `O`: no look and no exposure touches it.
- `asLight(light)`: a radiance in cd/m2, in `S`.
- `withOpacity(share)` as above. Nothing else is added: no lamp, no sky, no mirrored light.

**A number and its change** (`Amount`). At an exact place an amount changes by a 1024th of what it changes across a pixel; the exact renderer may give a slope of 0. `step(a, edge, w)` is `smoothstep(edge − w/2, edge + w/2, a)`, and 1 where `a ≥ edge`, else 0, for `w = 0`. The picture is the mean of the answers.

## What arrives at a painted surface (`Arriving`)

Numbers in cd/m2 are before the exposure. They are worked out where light is, over Rec. 2020's primaries, and told over sRGB's, as the colours that the author writes are: turned back by the inverse, so that `asLight(light.rest)` sends what came in. `Y` is the luminance of the light itself. For lamp `k`: `S_k(x)` its directions as seen from `x`, `R_k(l)` its radiance along `l` by colour (0 behind a one-sided panel; a ball's times its cone's share), `open_k(x, l)` the light page's `open` for it, `c_k` the unit direction to its middle: a sun's direction, the way to a rectangle's centre or a ball's (the light page's `m`). A lamp without a width is one direction, and the integrals become its one term.

    E_k(x, m) = ∫ over S_k of R_k(l) · max(m·l, 0) dl                  nothing in the way
    B_k(x, m) = ∫ over S_k of R_k(l) · open_k(x, l) · max(m·l, 0) dl   with everything in the way

**Of each lamp that the scene names**
- `toLamp = c_k`, `facing = n·c_k`, −1 to 1.
- `light = E_k(x, c_k) / π`, by colour: what a white matte surface sends that is square to the lamp's middle.
- `arrives = Y(B_k(x, s n)) / Y(E_k(x, s n))`, `s = 1` where `n·c_k ≥ 0` and −1 below it; 0 where the denominator is 0. So a surface turned away is asked as if seen from the lamp's side: a leaf has the light on its back, and a closed body stands in its own way. With `s = −1` the rule for ways under the triangle takes `−g` for `g`. A lamp that casts no shadow: 1, or 0 where the denominator is 0.
- `lit = arrives · clamp(facing, 0, 1)`. For a lamp that is near and large this isn't the light that lands, since `facing` knows its middle alone; what lands is `B_k(x, n) / π`, which is in `together`.
- One that gives no light at that instant (hidden, or of no power), or that isn't for this surface (`Light.lights`): `arrives` 0, `light` 0, `toLamp = −n`, `facing` −1.

**Of all lamps**
- `together = Σ_k Y(B_k(x, n)) / max_k Y(E_k(x, c_k))`, over all, named or not. It can be above 1; 0 without a lamp.
- `rest = Σ B_k(x, n) / π` and `unshaded = Σ E_k(x, c_k) / π`, over those not named, by colour.
- `highlight = Σ_k ∫ over S_k of mirrored(v, l) · B(v) · R_k(l) · open_k(x, l) · max(n·l, 0) dl`, over all, by colour, with the surface's own `BaseColor`, `Metalness` and `Roughness`; of lamps alone, never of the sky or of other things.
- `shine = Y(highlight) / max_k Y(E_k(x, c_k))`; 0 without a lamp.

**A light's shares for what is matte and what glints** (`LightDiffuse` `d`, `LightSpecular` `g`, from the 52nd; both 1 unless stated): `d_k` multiplies `light`, `rest`, `unshaded` and both sides of `together`; `g_k` multiplies `highlight` and both sides of `shine`, so that a lamp for glints alone makes `shine` what it would be. `around` takes a sky's and a fill's `d`. `arrives` is of the shadow alone and takes neither.

**From all round** (sky, environments and fill, after "What a sky sends on")
- `around = (1/π) [∫ sky(l) · open(x, l) · max(n·l, 0) dl + fill · lean(n) · ∫ left(x, l) · max(n·l, 0) dl]`, by colour, over the half sphere of `n`: `left` the light page's sum for the fill, `lean(n) = max(0, 1 + g (n·t))` its factor for an automatic one. The share that a coat would mirror is not taken off.
- `open = Y(around) / Y(the same with nothing in the way)`; 1 where there is no light from all round.
- With all the light followed from surface to surface (`--light all`), the eye's own points are told the same as otherwise, without a fill: what comes from other surfaces is in none of these numbers *(choice: a step over a noisy number isn't the step over its mean; `around` could take it once it is settled before the shader is asked)*.

## Where the engine knowingly means something else today

1. *The shutter.* It asks a shader once, for the middle of the shutter: a material's answer is then lit at each step, and a painted surface is told the mean of `arrives` over the shutter. Where a shadow's edge moves fast over a painted surface the exact picture smears the two colours into one another, and the engine keeps a drawn edge at half the way. How far apart the two are has not been measured.
2. *The pixel.* It asks once a pixel and a triangle, so a shader has to filter its own detail; a painted surface steps on the pixel's mean, a pixel wide at least. That differs within about a pixel of an edge.
3. *The highlight's shadow.* It multiplies a lamp's whole mirrored part by that lamp's `arrives`, as for its own materials, where the formula takes the shadow along the lobe's own directions. They part where a wide lamp is half hidden from something polished.
4. *A pixel's bent normals* widen the roughness, for the mean over the pixel.
5. *Mirrors* don't show a surface's shader yet: what is mirrored of it has the colour that `mean_color` takes.
