# What 3D light is, exactly

> The definition that the exact renderer draws ([its plan](../plans/2026-12-24-p1-c9-exact-renderer.md)) and that the engine approximates. Root `I4` states the domains, the pixel, the overlays and the looks; [the 3D light design](2026-12-23-c5-3d-light-design.md) states what an author gets. This page states the integral between them, which until 2026-12-24 stood only in code. Written by `C9`, confirmed and corrected by `3d-light` on 2026-12-24, who owns its content. A line marked *(choice)* is Palladion's and has no outside authority; the rest is standard.

At a point `x` of a surface with shading normal `n`, seen from the direction `v`, the radiance is

`L(x, v) = emission + Σ lamps and the sky ∫ f(v, l) · light(x, l) · open(x, l) · max(n·l, 0) dl + the fill's part, below`

Light arrives once: no surface lights another *(choice)*. All light is multiplied by the camera's `1 / (1.2 · 2^EV100)` before the look. Everything is in linear light over sRGB's primaries, channel by channel. Camera, surface, blocker and lamp are taken at one instant, and the picture is the mean over the shutter: a moving thing's shadow on a still floor is blurred over all of it.

## The surface

- Base colour `c`, metalness `m`, roughness `r`. `f0 = 0.04 (1 − m) + c m`, matte colour `d = c (1 − m)`, `α = max(r², 0.002)`.
- `f = mirrored · B(v) + matte`.
- `mirrored = F D V`: `D` is GGX of width `α`; `V` the height-correlated Smith visibility with `1/(4 n·v n·l)` in it; `F = f0 + (1 − f0)(1 − v·h)⁵`.
- `B(v) = 1 + f0 (1/W − 1) √W / (1 − f0 (1 − √W))`, the light that bounces more than once between the slopes *(choice; within 0.008 of the light, rms, of rays that bounce until they leave)*. `W(v)` is what one bounce sends back of an even light with `F = 1`, the integral of `D V n·l` over the half sphere.
- `matte = d/π · (1 − E(v))`, where `E(v)` is the integral of `mirrored` over the half sphere: the matte part gets what the first bounce leaves, for every kind of light *(choice, as OpenPBR layers a gloss over a matte base)*.
- A surface that is not `double_sided` is not seen from behind. A mesh's front is its local front carried along by the transform, a mirroring one too (as in glTF); a formula's is that of `S_u × S_v`.
- Metalness, roughness and opacity are held to 0 to 1 and emission to 0 and up before anything else: the finished value at the point, after the tween or formula and after a corner's or an image's value is multiplied in. Base colour (each channel, linear) likewise, but not in the matte part `d`, which takes it as stated: above 1 *(choice; authors state such colours under light that is as much fainter)*, and with a component below 0, which is a colour past what the primaries hold. In `f0`, in a display-referred colour and in a fill's mean colour it is held to 1.
- *Light below 0:* such a colour can make a channel of a point's radiance negative. It is averaged over pixel, lens and shutter as it is, and the look alone holds it, in the primaries the look begins with (Rec. 2020 for `film`), so a colour past sRGB keeps its hue there. The engine holds a see-through surface's radiance to 0 at each point, which is a difference at such paints alone.
- A mesh's colours are mixed between corners in linear light, and `ColorByShare` mixes the palette's colour with `BaseColor` in linear light. A display-referred surface shows its base colour and no emission.
- Near and far cut what the camera sees, by depth along its axis, and nothing that is in light's way. Of two opaque surfaces at one depth the later in node order is on top.

**Normals.** `g` is the normal of the true surface (a formula's own, or a triangle's), on the side that the viewer sees. `n` is `g` for a formula; for a mesh with normals, those mixed between corners as stored, carried by the inverse transpose and made unit length, on the same side as `g` by the corners' order. Where `n·v` is under 1e-4 it counts as 1e-4. A direction with `n·l > 0` but `g·l < 0`, which a coarse mesh with smooth normals has along its shadow line, is lit as `n` says, and what is in its way is looked for along the triangle: `l' = normalize(l − g (g·l))` *(choice)*.

**Images on a surface** (as `3d-light` and `C5-3d-content` state them, 2026-12-24).
- An image is read at the very point a ray meets and averaged over the pixel as light: linear between its texels in both ways, on decoded values, colour and alpha apart (straight alpha); `pixelated` takes the nearest texel. Row 0 is at the top, `v = 1`. Past an edge, for each way by itself: Pad gives the edge texel's value, or it repeats, or it mirrors. The engine's mip levels, anisotropy and widened roughness where a pixel covers many normals are approximations of that.
- It multiplies the surface's own value: base colour by its colour, decoded from sRGB; opacity by its alpha only where the map says `alpha`; emission; roughness by its G; metalness by its B. An occlusion image takes `strength · (1 − R)` off the light from all round alone, and off no lamp's. A cut-out's alpha is filtered first and then held against its limit.
- *A normal image:* each texel is decoded to −1 to 1 and made unit, then filtered; its x and y are multiplied by `strength` along the image's own u and v ways as its placing turns them (the direction alone, not the scale), and the whole is made unit. Its frame at a point: up is the interpolated normal in the world, unit; along is the interpolated tangent in the world made perpendicular to up, unit; the third is `cross(up, along)` times the tangent's `w`, its sign turned where the object's matrix mirrors. It is turned about for a back face after the lean. A mesh without tangents gets them from u and v, by MikkTSpace as glTF says. On a formula surface along is the way in which the point moves with `s`, made perpendicular to up, and the third lies on the side to which it moves with `t`, `s` and `t` going 0 to 1 over the domain: a range given backwards turns it.

## The lights

- **Directional:** illuminance `Illuminance` on what faces it, evenly spread over a disc of directions `angular_size` wide (a radiance of `E / (π sin²(angular_size / 2))`); with 0, one direction. It comes from its local +Z.
- **Rectangle:** the same luminance everywhere on it and in every direction in front of it (its local −Z, and +Z too if two-sided), `Power / (π · area · sides)`, its size after its transform.
- **Environment and Sky:** from a direction whose height above the horizon has the sine `u`: `ground` for `u < 0`, else `horizon + (overhead − horizon) u`, times its scale. An environment is three equal colours; several add up. The camera sees neither: behind everything is the scene's background.
- **What a sky sends on** *(choice; stands for the light a room throws back until that is computed)*: let `M` be the mean of an environment or a sky over all directions, `((overhead + horizon) / 2 + ground) / 2`, times its scale (with several, of their sum), and `F = b M` by channel, `b = 0.5`. `F` is added to the fill, and `overhead`, `horizon` and `ground` each become `max(value − F, 0)`. So in the open an even environment is what was stated, a sky's underside gets no less than `F`, and where something shuts the sky out it sends `F` on, less where it stands near. Beside an automatic fill, `g` below is multiplied by the automatic part's share of the whole fill's luminance. (In `c5/light-50` from 2026-12-24, `kSkySentOn`; engines before it have `b = 0`.)
- **Fill** *(choice)*: the same radiance from every side, darkened by what is near alone. Along a direction, take everything met from the surface outwards, at distances `t_i` with opacities `a_i`, an opaque thing's being 1. Of the fill arrives `Σ_i left(t_i) · a_i · Π_{j<i} (1 − a_j) + Π_i (1 − a_i)`, where `left(t) = t / (2R)` under the reach `R` and 1 past it: the first thing met gives back what its distance leaves, by its opacity, and what it lets through goes on to the next. So one opaque thing at `s < R` leaves `s / (2R)`, nothing within the reach leaves all, one layer leaves `1 − a · (1 − t / (2R))`, and a thing that fades in, closed or not, ends where an opaque one stands. `R` is a parameter of the picture, 1.2 m today. The surface answers it as it answers the sky.
- **An automatic fill's colour** *(choice; the floor and the share are taste)*: `falls = Σ suns colour · lux / 4 + Σ rectangles colour · lumens / area`, with `Light.area`; `sent = falls · mean_color`, where a `mean_color` of a luminance under 0.35 is scaled up to 0.35 (a black one is 0.35 grey); of `sent`'s departure from its own luminance a quarter is kept; its radiance is that times `Illuminance / π`. Luminance weighs 0.2126, 0.7152, 0.0722.
- **An automatic fill leans against the lamps** *(choice; stands for what lit surfaces throw back)*: on a surface of shading normal `n` its radiance is that times `max(0, 1 + g (n·t))`, one number for all directions, `g = 0.5`. `t = Σ w_i · to_i / Σ w_i` over the lamps that give light: `to_i` the way that lamp's light travels (its local −Z; zero for a two-sided rectangle, whose weight still counts), `w_i` the luminance of its colour times its lux / 4 for a sun, or its lumens / `Light.area` for a rectangle. A fill whose colour the author states does not lean. (On `c5/fill-way` from 2026-12-24; engines before it have `g = 0`.)
- No lamp is seen, and none is in the way of light.

## What is in the way

`open(x, l)` is the product, over every surface that the way from `x` to the light meets, of one less its opacity: from either side, and once for each surface crossed, so a receiver between two layers is dimmed only by what lies between it and the light.

- Of a lamp's light: scene-referred surfaces with `casts_shadows`. A lamp without `casts_shadows` is open everywhere.
- Of the sky's and the fill's: every opaque scene-referred surface but a card, whatever its `casts_shadows` says, and see-through ones that cast.
- A surface whose image gives it an alpha is judged point by point: where opacity times alpha is 1 it is opaque, in a hole that a limit cuts there is nothing, elsewhere it is see-through.
- Display-referred surfaces are in no light's way.

## What a surface mirrors (coming)

Agreed by `3d-light`, `Palladion-advisor` and `C9` on 2026-12-24. **Today's pictures are judged by the rest of this page,** in which a mirrored direction that meets a solid is black, until the engine draws this; the exact renderer draws it behind a switch first, so that the engine has a target.

Along a direction `l` of the mirrored part, `mirrored · B(v)`, comes the light of what is met on the way, laid on one another as see-through surfaces are, and the sky's only by what all of it lets through. Along that direction the fill gives nothing by the same share: it stood for this light. The matte part is unchanged.

- *A thing met at `y` sends towards `x`* the `L` of that point, its own mirrored part included, **and so on along the whole chain, until what is left no longer matters.** There is no number of steps in the definition. With `L₀` for what the rest of this page gives (a mirrored part of the lamps, of the sky where that is open, and of the fill by the rule above) and `L_k` for the same with its mirrored part brought by what is met, each thing sending `L_(k−1)`, the picture is what `L_k` tends to; the exact renderer goes as far as another step changes less than its error, and says how far. An engine that stops after `N` steps and puts the fill at the end, in place of black, draws `L_N`; the difference is its stated error (`3d-light`'s defaults: 2, and 1 as the faster option).
- *It is seen from `x`:* the direction `v` at `y` is towards `x`, its side facing `x` is the one shaded, and its images (colour, roughness, bent normals, holes) count as for the eye. One that is not `double_sided` is met from behind too, as it blocks the sky. An occlusion image at `x` takes its share off this light as off the sky's.
- *What is met:* solids, cards and glows, whether they cast a shadow or not. Annotations (axes, grids, lines, labels and text that stand by themselves in the world) are not, unless their author says so; what is drawn on a card is the card's. (A package cannot say which is which yet; until it can, the exact renderer refuses a frame with 2D in the world here, by name.) Each is dimmed and layered by its opacity or its content's alpha. A card that the scene lights brings its lit light, as paper; **a thing that the scene does not light brings the colour that the eye sees,** display-linear with white at 1 after the exposure, times its cover, and goes through the look with the metal that mirrors it. A glow or a haze as a density brings its integral along the ray, once densities are on this page. A see-through solid gives its own light by its opacity and then what lies behind it on the straight line, without refraction.
- *At any roughness:* wide lobes mirror their neighbours as polished ones do. Where the engine fades this out as the lobe widens, and where it leaves out cards and densities, that is an approximation whose size the exact picture states.
- The lamps' own highlights at `x` stay as they are, by what is in the lamps' way.

## See-through surfaces

Along a ray from the camera the surfaces are met in their true order. Each gives `opacity · L` and lets `1 − opacity` of what is behind it through, its highlight included in what its opacity scales *(choice; glass and water with a coat of their own come later, under "Water and glass" in the 3D light design)*. A display-referred surface gives its own colour in place of `L`, into `O` and not into `S`. Surfaces at the same depth lie in the order of `I4`'s `(depth, draw, sub-element)`. Behind all of them is the background, in `O`.

## Cards

As `C12-cards` states them (2026-12-24). A card's content is evaluated where the ray meets its plane, at that very point, so each path covers it or does not, and pixels are averaged as light.

- *A scene-referred card is paper:* roughness 1, no metal, no emission, always two-sided. `g` is its plane's +Z turned to the side that the viewer sees, a mirroring transform counted in, so from behind it is lit by what stands on the viewer's side and nothing comes through; the drawing is then the same one mirrored, in the same paint order.
- *Its drawings make one picture:* they mix among themselves as they do flat ([the 2D page](2026-12-24-2d-picture-definition.md), groups, blend modes and gradients included), in encoded values. The colour without its alpha, decoded to linear light, is the paper's `c`; it is lit once and laid on what is behind as light, with that alpha. *(Until `c12/card-pictures` is switched on the engine lights each path by itself and mixes them in paint order as light; the exact renderer can draw that rule too, by a named switch.)*
- *It casts nothing today:* no card, opaque or not, is in a lamp's, the sky's or the fill's way, which is the one exception to "every opaque surface" above. By design it will cast where its author says `casts_shadows`, in the shape of its content's alpha.
- *A display-referred card* gives its colour unlit, as display-linear light in `O`, in its order and depth as any surface.
- Paths of one card tie in depth and lie in paint order.

## The lens

As `C4-frame-output` states it (2026-12-24, `c4/world-layers`; no picture is judged by it yet). A perspective camera's `Aperture` is the diameter of its lens in units, 0 for none; `FocusDistance` is how far ahead of the eye it is sharp, along the view's axis, and counts as the near clip where it is less.

- The lens is an even, round disc about the eye, parallel to the picture. A pixel's rays start on it and pass through the point of the plane of focus that the ray from the eye would meet. So a thing at depth `z` under focus `s` has a disc of `A · K · |z − s| / (z · s)` on the screen, `K = (H / 2) / tan(fov / 2)`. No blades, no darkening or squeezing towards the corners, and no change of brightness; `LensShift` moves the picture and leaves the disc.
- Everything that stands in the world goes through it: solids, glass, cards, text in the world, and flat layers with a distance, each at its anchor's depth facing the picture. What is flat or fixed to the frame does not.
- Each ray meets what is see-through where it passes, takes its cover and colour there and goes on, so two soft layers hide each other by the place on the lens.
- The mean over lens and shutter together is of light, not clamped, `S` through the look afterwards and `O` beside it. The engine holds a disc to 0.32 of the picture's height; this page does not.
