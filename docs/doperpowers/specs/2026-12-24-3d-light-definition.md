# What 3D light is, exactly

> The definition that the exact renderer draws ([its plan](../plans/2026-12-24-p1-c9-exact-renderer.md)) and that the engine approximates. Root `I4` states the domains, the pixel, the overlays and the looks; [the 3D light design](2026-12-23-c5-3d-light-design.md) states what an author gets. This page states the integral between them, which until 2026-12-24 stood only in code. Written by `C9`, confirmed and corrected by `3d-light` on 2026-12-24, who owns its content. A line marked *(choice)* is Palladion's and has no outside authority; the rest is standard.

**What defines and what stands in for it (the owner, 2026-12-25).** 3D light is *all the light*: what surfaces, lamps and skies throw on one another, followed to its end (["All the light"](#all-the-light)). The air is part of it (["The air, with all the light"](#the-air-with-all-the-light)). Everything else on this page is a rule by which the engine draws a level in less time: light that arrives once, the fill, the end of a mirrored chain. Each such rule is an approximation of all the light, says what it leaves out, and is judged by how far it lies from it. A rule that is there for the look and not for speed is a *(choice)* and says so. What a new kind of thing does (glass, skin, hair, a cloud) is stated for all the light first, and then for the levels that draw it faster.

**The engine's rule for surfaces.** At a point `x` of a surface with shading normal `n`, seen from the direction `v`, the radiance is

`L(x, v) = emission + Σ lamps and the sky ∫ f(v, l) · light(x, l) · open(x, l) · max(n·l, 0) dl + the fill's part, below`

Light arrives once: no surface lights another *(for speed; the fill and the kept light of a room stand in for the rest)*. All light is multiplied by the camera's `1 / (1.2 · 2^EV100)` before the look. Everything is in linear light, channel by channel, over Rec. 2020's primaries from the 52nd on ([below](#in-which-primaries)) and over sRGB's until then. Camera, surface, blocker and lamp are taken at one instant, and the picture is the mean over the shutter: a moving thing's shadow on a still floor is blurred over all of it.

## In which primaries

*(From the 52nd, `3d-light` and `C9`, 2026-12-25; [why](../ledgers/2026-12-25-p1-c9-render-primaries.md): with sRGB's, a teal wall under a warm lamp looks like another paint.)* Light is worked out over the primaries of Rec. 2020, whose white is daylight, D65, as sRGB's is.

- **What an author writes keeps its meaning.** Every colour is stated in linear sRGB, components below 0 or above 1 allowed as before. It is made whole there (a base colour times its image times its corner's value, the mix between two corners, a palette's), and the finished colour passes the matrix once, where it enters light: a surface's base colour, a lamp's colour, emission, a sky's or an environment's, a fill's, the colours of the air, a body's `C` and a sheet's `c` and `T`, and what a package's shader answers. The matrix (linear sRGB to linear Rec. 2020, rows): .627404, .329283, .043313; .069097, .919540, .011362; .016391, .088013, .895595. White stays white and grey grey.
- **After it come this page's rules of holding** (0 to 1, 0 and up). So a colour past sRGB, but not past Rec. 2020, is now a colour as any other, in `f0` too.
- **Numbers by channel that are no colours pass as they are:** the mean free path `ℓ` of a body, a cover, an opacity, the part `c` that a shown light takes *(choice)*.
- **Brightness** of light (`Y`, in `o` and wherever this page weighs light) is .2627, .6780, .0593.
- **The look takes the light in Rec. 2020** and gives display-linear sRGB (or the output's own primaries). `film` begins there by itself.
- **What is shown as written** doesn't pass through light and stays as it is. Where a mirror or a wall takes its colour as light, that passes the matrix as well.
- **A painted surface** is told what arrives, and answers, in linear sRGB; the turning lies between.
- An exact picture's record names its primaries. Pictures up to the 51st's are sRGB's and judge those engines alone.

## The surface

- Base colour `c`, metalness `m`, roughness `r`. `f0 = 0.04 (1 − m) + c m`, matte colour `d = c (1 − m)`, `α = max(r², 0.002)`.
- `f = mirrored · B(v) + matte`.
- `mirrored = F D V`: `D` is GGX of width `α`; `V` the height-correlated Smith visibility with `1/(4 n·v n·l)` in it; `F = f0 + (1 − f0)(1 − v·h)⁵`.
- `B(v) = 1 + f0 (1/W − 1) √W / (1 − f0 (1 − √W))`, the light that bounces more than once between the slopes *(choice; within 0.008 of the light, rms, of rays that bounce until they leave)*. `W(v)` is what one bounce sends back of an even light with `F = 1`, the integral of `D V n·l` over the half sphere.
- `matte = d/π · (1 − E(v))`, where `E(v)` is the integral of `mirrored` over the half sphere: the matte part gets what the first bounce leaves, for every kind of light *(choice, as OpenPBR layers a gloss over a matte base)*.
- A surface that is not `double_sided` is not seen from behind. A mesh's front is its local front carried along by the transform, a mirroring one too (as in glTF); a formula's is that of `S_u × S_v`.
- Metalness, roughness and opacity are held to 0 to 1 and emission to 0 and up before anything else: the finished value at the point, after the tween or formula and after a corner's or an image's value is multiplied in. Base colour (each channel, linear) likewise, but not in the matte part `d`, which takes it as stated: above 1 *(choice; authors state such colours under light that is as much fainter)*, and with a component below 0, which is a colour past what the primaries hold. In `f0`, in a display-referred colour and in a fill's mean colour it is held to 1.
- *Light below 0:* such a colour can make a channel of a point's radiance negative. It is averaged over pixel, lens and shutter as it is, and the look alone holds it, in the primaries that light is worked out in, so a colour past sRGB keeps its hue there. The engine holds a see-through surface's radiance to 0 at each point, which is a difference at such paints alone.
- A mesh's colours are mixed between corners in linear light, and `ColorByShare` mixes the palette's colour with `BaseColor` in linear light. A display-referred surface shows its base colour and no emission.
- Near and far cut what the camera sees, by depth along its axis, and nothing that is in light's way. Of two opaque surfaces at one depth the later in node order is on top.

**Normals.** `g` is the normal of the true surface (a formula's own, or a triangle's), on the side that the viewer sees. `n` is `g` for a formula; for a mesh with normals, those mixed between corners as stored, carried by the inverse transpose and made unit length, on the same side as `g` by the corners' order. Where `n·v` is under 1e-4 it counts as 1e-4. A direction with `n·l > 0` but `g·l < 0`, which a coarse mesh with smooth normals has along its shadow line, is lit as `n` says, and what is in its way is looked for along the triangle: `l' = normalize(l − g (g·l))` *(choice)*.

**Images on a surface** (as `3d-light` and `C5-3d-content` state them, 2026-12-24).
- An image is read at the very point a ray meets and averaged over the pixel as light: linear between its texels in both ways, on decoded values, colour and alpha apart (straight alpha); `pixelated` takes the nearest texel. Row 0 is at the top, `v = 1`. Past an edge, for each way by itself: Pad gives the edge texel's value, or it repeats, or it mirrors. The engine's mip levels, anisotropy and widened roughness where a pixel covers many normals are approximations of that.
- It multiplies the surface's own value: base colour by its colour, decoded from sRGB; opacity by its alpha only where the map says `alpha`; emission; roughness by its G; metalness by its B. An occlusion image takes `strength · (1 − R)` off the light from all round alone, and off no lamp's. A cut-out's alpha is filtered first and then held against its limit.
- *A normal image:* each texel is decoded to −1 to 1 and made unit, then filtered; its x and y are multiplied by `strength` along the image's own u and v ways as its placing turns them (the direction alone, not the scale), and the whole is made unit. Its frame at a point: up is the interpolated normal in the world, unit; along is the interpolated tangent in the world made perpendicular to up, unit; the third is `cross(up, along)` times the tangent's `w`, its sign turned where the object's matrix mirrors. It is turned about for a back face after the lean. A mesh without tangents gets them from u and v, by MikkTSpace as glTF says. On a formula surface along is the way in which the point moves with `s`, made perpendicular to up, and the third lies on the side to which it moves with `t`, `s` and `t` going 0 to 1 over the domain: a range given backwards turns it.

**Lines on a formula surface** (`SurfaceLines`; readings by `exact-3d`, confirmed by `3d-light`, 2026-12-25). Ink in the surface and not a thing over it.
- The `n` lines of a family stand at `k / (n − 1)` of the range they are counted over, both ends included, a single one at its start. The surface's own domain is that range from `TrimStart` to `TrimEnd`.
- Their width is the same everywhere in the picture, `width` units of the frame, whatever the depth and the slant: a point is in a line where its share of the range differs from the line's by at most half the width times the length of the share's gradient across the picture there. So a line lies wholly in its surface, and one at the domain's end shows half its width. No `StrokeScale` acts on it. In a mirror the length of the whole path stands for the depth.
- In a line the ink lies on the surface and covers by itself *(choice: the lines of a see-through mathematical surface stand out)*. With `c = line opacity · fade`, `s` the opacity the surface is stated with at that point (an image's alpha included) and `b` its base colour after palette, corners and images, the point has the opacity `a = s + (1 − s) c` and the base colour `((1 − c) s b + c · line colour in linear light) / a`, before metalness and light. On an opaque surface that is `mix(b, line, c)`. What fades the thing as a whole (`FadeIn`, a group's opacity) multiplies `a` afterwards, so surface and lines go together. Everything else of the surface stays. Where the two families cross the ink counts once. A display-referred surface has the same, unlit. An automatic fill's mean colour does not count lines, and in the way of light the surface counts by its own opacity without them, since their width belongs to the picture and not to the world. (Engines up to the 50th mix the colour alone, so that a line is as see-through as its surface.)
- *They fade before they run into each other (choice):* `fade = smoothstep(2, 6, a / max(w, 1))` for each family, `a` the distance between neighbouring lines and `w` their width at that point, both in pixels of the picture drawn: whole from six widths apart, none at two.

### How much white gloss it has (`Specular`; coming, 52nd)

- `s = max(Specular, 0)` with its image's alpha multiplied in. `f0 = min(0.04 s, 1) (1 − m) + c m` and, new, `f90 = min(s, 1) (1 − m) + m`; `F = f0 + (f90 − f0)(1 − v·h)⁵`. All else as before: `E(v)` is the integral of the mirrored part with this `F`, and the matte part gets `1 − E(v)`. So with `s = 0` a surface that is no metal has no gloss at any angle and is Lambert's with its whole colour; nothing is lost. A metal has no white gloss and doesn't change *(choice, as OpenPBR's `specular_weight` and glTF's `KHR_materials_specular` without a colour; that has `s` to 1 only)*.
- `B(v)` stays the function of `f0`.

### A clear coat (`Coat`, `CoatRoughness`, `CoatNormal`; coming, 53rd)

- A thin layer of index 1.5 without a colour over whatever the surface is. `w = Coat` held to 0 to 1, `r_c = CoatRoughness`, `α_c = max(r_c², 0.002)`, `n_c` the surface's own normal before its `Normal` image leans it, or that which `CoatNormal` leans.
- `f · (n·l) = w · mirrored_c · B_c · (n_c·l) + (1 − w · E_c(v)) · f_under · (n·l)`, with `mirrored_c` the GGX of the page with `n_c`, `α_c`, `f0 = 0.04` and `f90 = 1`, `B_c` its bounces and `E_c(v)` the integral of `mirrored_c · B_c · (n_c·l)` over the half sphere of `n_c`. The surface's emission is times `1 − w · E_c(v)` too.
- *What it conserves:* for each `v`, over a base that sends back everything the whole sends back everything, and never more. *What it leaves out (choice, as glTF's `KHR_materials_clearcoat`):* light that goes back and forth between the coat and what is under it, which makes a coated paint a little darker and fuller; the coat's bending of the way under it, which widens the base's lobe; and it isn't reciprocal, since the base is dimmed by the coat's share towards the eye and not towards the light.

### Gloss drawn out one way: brushed metal (`Anisotropy`, `AnisotropyTurn`; coming, 53rd)

- `a = Anisotropy` held to 0 to 1, times its image's blue. The way `t` in the surface: the tangent (of the page's *normal image* frame, after the lean, made perpendicular to `n`), turned by `AnisotropyTurn` towards the third axis, and before that by the image's `(2r − 1, 2g − 1)`; `b = n × t` on the third axis's side.
- `α_t = α + (1 − α) a²` along `t`, `α_b = α`. The mirrored part's `D = 1 / (π α_t α_b ((h·t)²/α_t² + (h·b)²/α_b² + (h·n)²)²)`, and in `V` each `√(nv² (1 − α²) + α²)`-like root becomes `√((v·t)² α_t² + (v·b)² α_b² + nv²)`, for `l` alike. `F`, `B(v)` and `E(v)` are as stated, with `W` and `E` the integrals of this lobe (they then hang on the way of `v` about `n` too).
- `t` is the way in which the glint is drawn out. Brushed metal has its scratches along `b`. This is `KHR_materials_anisotropy`, number for number.

### Cloth (`Sheen`, `SheenRoughness`; coming, 53rd)

Fibres that stand off the surface: a rim that is bright and soft, and brightest where one looks along the surface or the light comes from behind.
- `S = Sheen` times its image's colour, turned whole into light's primaries (as every stated colour) and then held to 0 to 1 in each; `r = SheenRoughness` times its image's alpha, held to 0.01 to 1; `x = n·v` held to 0 to 1. The layer is that of Zeltner, Burley and Chiang (*Practical Multiple-Scattering Sheen Using Linearly Transformed Cosines*, 2022), a thin cloud of fibres with every bounce in it, by the closed forms that MaterialX fitted to its table (`mx_zeltner_sheen_*` in `mx_microfacet_sheen.glsl`; read there 2026-12-25), which are the definition here, so that every renderer has the same numbers:
  - what it sends back: `R(x, r) = exp(−½ ((x − m)/s)²) / (s √(2π)) + o`, `s = r (0.0206607 + 1.58491 r) / (0.0379424 + r (1.32227 + r))`, `m = r (−0.193854 + r (−1.14885 + r (1.7932 − 0.95943 r²))) / (0.046391 + r)`, `o = r (0.000654023 + r (−0.0207818 + 0.119681 r)) / (1.26264 + r (−1.92021 + r))`; held to 0 to 1.
  - which way: with `X` the unit way of `v − n x`, `Y = n × X` (any pair where `v = n`), `w = (l·X, l·Y, l·n)`, `a = r (2.58126 x + 0.813703 r) / (1 + 0.310327 x² + 2.60994 x r)`, `b = √(1 − x) (r − 1) r³ / (0.0000254053 + 1.71228 x − 1.71506 x r + 1.34174 r²)`, `u = (a w_x + b w_z, a w_y, w_z)`: `g(l) = max(u_z, 0)/π · (a / |u|²)²`. Its integral over the half sphere of `n` is 1, being a cosine lobe moved by a matrix that leaves the horizon where it is.
- `f · (n·l) = S R g(l) + (1 − max(S) R) · f_under · (n·l)`, `f_under` all the rest of the surface, its coat with it; its emission is times `1 − max(S) R` too. `n` is the surface's normal as its image leans it.
- *What it conserves:* over a base that sends back everything the whole sends back `1 − (max(S) − S) R`: everything where the sheen is a grey, and never more. *What it leaves out (choice):* it isn't reciprocal (the base is dimmed by the eye's side alone, as in the paper); a coloured sheen darkens the base alike in all colours, so that the base doesn't take the opposite tint; no light goes back and forth between the fibres and the base.
- *Order (choice, as OpenPBR's fuzz):* it lies over a coat, as fibres and dust lie on things. glTF has it under a clear coat; the two together are rare.
- *Closed under a lamp:* the lobe is a linearly transformed cosine, so a panel, a ball and a cone's ball have it as exactly as they have the matte part.

### Hair and fibres (`Surface.strand`, `scale_tilt`; coming, 53rd)

The model of Chiang, Bitterli, Tappan and Burley (*A Practical and Controllable Hair and Fur Model for Production Path Tracing*, 2016), as `HairBxDF` of pbrt-v4 has it with `pMax = 3`; so an exact picture is pbrt's, number for number.
- A thread along `t`, the unit way in which its `u` grows, from the root to the tip: the tangent of the page's *normal image* frame. Angles: `θ` of a direction is its angle from the plane across `t` (`sin θ = d·t`), `φ` its angle about `t`. `h` in −1 to 1 is where across the thread, seen by the eye, the place lies: `h = n · (t × e)`, `e` the unit way of `v` with its part along `t` taken out *(sign: with `n` turned a quarter about `t` it is the sine of `γ_o`)*. A thread so thin that its sides aren't told apart (narrower than a pixel) has the mean over `h`.
- `η = 1.55`. What it takes away inside, for each colour: `σ = (ln c / (5.969 − 0.215 q + 2.532 q² − 10.73 q³ + 5.574 q⁴ + 0.245 q⁵))²` with `c` the surface's `BaseColor` with its images, turned whole into light's primaries before it is held to 0.001 to 1 and before the logarithm, and `q` the width about the thread below: so a full head of it is seen in the colour that its author wrote. `Metalness`, `Coat`, `Anisotropy` and `Sheen` aren't read.
- Widths: along the thread `β_m = Roughness`, about it `q = β_n = Roughness` *(choice: one number for both, as an author has one `Roughness`; 0.3 is pbrt's own for both)*. `α = scale_tilt`, 2 degrees unless stated: the outside's glint leans towards the root by `2α`, the light that goes through towards the tip by `α`, and the second glint by `4α`.
- `f · |cos θ_i| = Σ_p M_p(θ_o, θ_i) · A_p(θ_o, h) · N_p(φ, h)`, `p` = 0 (off the outside, without colour), 1 (through it), 2 (through, off the far wall, and out: the coloured second glint), and all the rest together evenly about it. `M`, `N`, `A`, `v`, `s` as pbrt-v4's `bxdfs.cpp` has them.
- `Specular = s` (as stated for the other surfaces) multiplies the share off the outside: `A_0 = min(s F, 1)`, and what isn't mirrored goes in: `1 − A_0` where the model has `1 − F`.
- *What it conserves:* `Σ A_p = 1` where nothing is taken away, and `M` and `N` each have the integral 1: a white thread sends back all that falls on it.
- *What it means for a renderer:* `f` is for the whole round of directions, and what goes in at a place comes out at the same place (the thread is thin): the thread's own far side stands in nobody's way there. Light that reaches the thread from behind lights it.
- *Light in a head of hair* is this function and nothing else, over every bounce from thread to thread. The engine's faster form for that (its part 7) is an estimate of it, and says there what it leaves out.

## The lights

- **Directional:** illuminance `Illuminance` on what faces it, evenly spread over a disc of directions `angular_size` wide (a radiance of `E / (π sin²(angular_size / 2))`); with 0, one direction. It comes from its local +Z.
- **Rectangle:** the same luminance everywhere on it and in every direction in front of it (its local −Z, and +Z too if two-sided), `Power / (π · area · sides)`, its size after its transform.
- **Ball** (`Light.stands_in`, `Power`, `LampRadius`, `ConeAngle`, `ConeSoftness`; coming: schema and engine from `c5/local-lamps`, for the 52nd): a round lamp at a place, or one held to a cone.
  - *Its light.* A ball of radius `r` about its middle `m` has the luminance `Power / (4π² r²)` everywhere on it and in every direction. `r` is `LampRadius` times the cube root of the size of its transform's determinant. So what faces it from `d` away, wholly over its horizon, gets `Power / (4π d²)`, and near by what of the ball stands over the horizon counts. With `r = 0` it is a point that sends `Power / 4π` each way. A place within the ball (`0 < d < r`) is lit as if `d` were `r`, about the same direction towards `m`: by half of all directions, each with that luminance. At `m` itself it gives nothing.
  - *Its cone (choice).* One factor `k(x)` for each lit place `x`, the same for the whole ball and for both parts of what the surface sends on, by the angle `θ` at `m` between the lamp's way (its local −Z) and `x − m`, within the ball as outside: with `o = ConeAngle / 2` (the angle is the whole opening, from rim to rim) and `i = (1 − ConeSoftness) · o`, `k = t² (3 − 2t)`, `t = clamp((cos θ − cos o) / (cos i − cos o), 0, 1)`. `ConeSoftness` 0 is a step at `o`. `ConeAngle ≥ 2π` with no softness is no cone, `k = 1`; an angle of 0 is no light. `Power` is the whole ball's: `(2 − cos o − cos i) / 4` of it leaves the cone.
  - *What is in its way* is what stands between `x` and the ball's near side, along each direction in which `x` sees the ball. A thing within the ball shades nobody from it.
  - *What it stands in.* Everything under the node `stands_in` is in no way of this lamp's light, whatever its opacity, and in the way of every other's. It is lit by this lamp as by others: the inside of a shade gets the lamp's light, the outside of a globe about the lamp none.
  - *The glow of what it stands in is this lamp.* The emission of everything under `stands_in` is seen by the camera, straight and through glass, and lights nothing by itself: along a matte way of "All the light", and in any fill, it is 0. Along a mirrored way from `x`, at every step, it is times `1 − k(x)` where the way meets the lamp's ball (seen whole, whatever stands before it), since there the lamp's own light is mirrored; where the way passes by the ball it is whole. So a globe as large as its lamp is mirrored once, a lantern with a small lamp in it stays a lantern in a mirror, and a lamp that shines away from the mirror leaves its housing's glow there. Several lamps in one node: the product of their `1 − k(x)`. With `r = 0` no way meets the ball. All other light that those surfaces send on is mirrored as anything's.
  - *In an automatic fill's `falls`* (until that is measured) a ball counts as a rectangle does, with `Power · (2 − cos o − cos i) / 4 / area` in its middle and `Power · min(1/area, k / (16π d²))` from `2 reach` on, `k` that of `Light.middle`; it leans no way, its weight still counts.
- **Environment and Sky:** from a direction whose height above the horizon has the sine `u`: `ground` for `u < 0`, else `horizon + (overhead − horizon) u`, times its scale. An environment is three equal colours; several add up. The camera sees neither: behind everything is the scene's background, but for a picture as the sky, below.
- **A picture as the sky** (`Light.picture`, `caps`, `unseen`, schema 59, from the 51st; [its record](2026-12-24-sky-picture.md)). From a direction comes `P(l) ·` colour `·` illuminance, with `P` the picture at `u = 1/2 + atan2(x, y) / 2π` from the left and `v = acos(z) / π` from the top, `(x, y, z)` the direction in the node's own space (of its transform the turn alone counts). `P` is linear between the texels' middles; the left and right edges join, and past the top or bottom row the way goes on over the pole, half the picture's width further *(choice)*.
  - *What it lights with, `P′`,* is the picture with its caps filled: a texel whose middle lies within a cap's half angle of the cap's direction is scaled, as a colour, to the lesser of its luminance and the cap's `level` (within several caps, the least of them), and then it is read as above. The lamps that stand for the caps are lamps like any other. Matte light and everything mirrored read `P′`, never `P`.
  - *What it sends on* is the next line's rule with `M` the mean of `P′` over all directions: `F = b M` goes to the fill, and from each direction comes `max(P′(l) − F, 0)`, by channel. The three radiances of a sky that the engine fits to the picture until its own numbers are drawn are a stand-in and no part of this page.
  - *The camera sees `P`,* whole, unless `unseen`: along a ray from the camera (from its place on the lens, by the ray's direction alone) that no opaque surface stops, what is see-through laid over it. It is the scene's light: exposed, a full weight in `W`, through the look, and the flat background is then not seen. An orthographic camera sees one direction. In a mirror stands `P′`.
- **What a sky sends on** *(choice; stands for the light a room throws back until that is computed)*: let `M` be the mean of an environment or a sky over all directions, `((overhead + horizon) / 2 + ground) / 2`, times its scale (with several, of their sum), and `F = b M` by channel, `b = 0.5`. `F` is added to the fill, and `overhead`, `horizon` and `ground` each become `max(value − F, 0)`. So in the open an even environment is what was stated, a sky's underside gets no less than `F`, and where something shuts the sky out it sends `F` on, less where it stands near. Beside an automatic fill, `g` below is multiplied by the automatic part's share of the whole fill's luminance. (In `c5/light-50` from 2026-12-24, `kSkySentOn`; engines before it have `b = 0`.)
- **Fill** *(choice)*: the same radiance from every side, darkened by what is near alone. Along a direction, take everything met from the surface outwards, at distances `t_i` with opacities `a_i`, an opaque thing's being 1. Of the fill arrives `Σ_i left(t_i) · a_i · Π_{j<i} (1 − a_j) + Π_i (1 − a_i)`, where `left(t) = t / (2R)` under the reach `R` and 1 past it: the first thing met gives back what its distance leaves, by its opacity, and what it lets through goes on to the next. So one opaque thing at `s < R` leaves `s / (2R)`, nothing within the reach leaves all, one layer leaves `1 − a · (1 − t / (2R))`, and a thing that fades in, closed or not, ends where an opaque one stands. `R` is a parameter of the picture, 1.2 m today. The surface answers it as it answers the sky.
- **An automatic fill's colour** *(choice; the floor and the share are taste)*: `falls = Σ suns colour · lux / 4 + Σ rectangles colour · lumens · lands`. `lands` goes by the distance `d` from `Light.middle` to the rectangle's middle: `1/area` for `d ≤ reach`, whichever way it shines; `v` for `d ≥ 2 reach`; between, `1/area + (v − 1/area)(d/reach − 1)`, with `v = min(1/area, cos / (4π d²))` at this very `d`, `cos` that of the angle there from the rectangle's normal, 0 behind it, and half of `|cos|` for a two-sided one. `sent = falls · mean_color`; of `sent`'s departure from its own luminance a quarter is kept; its radiance is that times `Illuminance / π`. Luminance weighs 0.2126, 0.7152, 0.0722. `mean_color` is the scene's as it was built: the mean by area of the surfaces' colours, each held to 0 to 1, over what of them is no metal (`1 − metalness`), scaled up to a luminance of 0.35 where it is darker (black is 0.35 grey), times the share of the area that is no metal: a metal sends nothing on evenly. `area`, `middle` and `reach` are of the scene-referred surfaces as the scene starts, whether they show then or not: their area once and not for each side, the middle of the box about them along the world's axes, and the distance from it to their farthest point. (In `c5/clean-set` from 2026-12-25; before it every rectangle landed `1 / area`, and metal counted by its colour.)
- **An automatic fill leans against the lamps** *(choice; stands for what lit surfaces throw back)*: on a surface of shading normal `n` its radiance is that times `max(0, 1 + g (n·t))`, one number for all directions, `g = 0.5`. `t = Σ w_i · to_i / Σ w_i` over the lamps that give light: `to_i` the way that lamp's light travels (its local −Z; zero for a two-sided rectangle, whose weight still counts), `w_i` the luminance of its part of `falls`: of its colour times its lux / 4 for a sun, times its lumens · `lands` for a rectangle. Beside a stated sky or environment, whose half does not lean, `g` is 0.5 times the automatic part's share of the whole fill's luminance. A fill whose colour the author states does not lean. (On `c5/fill-way` from 2026-12-24; engines before it have `g = 0`.)
- No lamp is seen, and none is in the way of light.

**What a lamp is for** (`Light.lights`, `Light.casts`, `Things`; from the 52nd).
- *Things.* A list of nodes means those nodes with all below them. `Things {only, but}` is `only`'s, or everything where it is absent, without `but`'s.
- *What a lamp lights (choice).* On a surface that isn't among a lamp's `lights` the lamp's whole term is 0: matte, mirrored, coat, sheen, hair. This is no light that exists: it is a lighter's word. What such a surface sends on is then less by that lamp's light, for everything that it lights itself.
- *What throws a lamp's shadow (choice).* In `open(x, l)` for that lamp count only the surfaces among its `casts`; where that isn't stated, those among its `lights`: what the lamp doesn't light stands in nobody's way of it. `casts` without members: everything. What a lamp `stands_in` never counts, whatever `casts` says. A surface with `casts_shadows` false counts for no light at all.
- Seen in a mirror a thing is lit as it is seen straight: by the lamps that are for it.
- With all the light: a lamp for some things alone sends its light to those only, and what they send on goes to everything. The glow of what a lamp `stands_in` isn't counted for the things that the lamp isn't for either, or the lamp would reach them by another way.

**What of a light is matte and what glints** (`LightDiffuse`, `LightSpecular`; coming, 52nd).
- On a surface that a light reaches straight, the matte part of the term is times `LightDiffuse`, the mirrored part (with a coat's and a sheen's, and of hair what the thread's outside mirrors) times `LightSpecular`; what has gone into a hair and comes out again counts as its matte part; both 1 unless stated, below 0 counts as 0 *(choice: a lighter's word; 1 and 1 is the light there is)*. For a sky, a picture as the sky and an environment likewise: its light by the matte part and its image in what mirrors.
- What of the light a surface sends on to others is what it was given: the lamp's term with these factors in it. A light with `LightDiffuse` 0 that is seen (a sky) is seen as it is.

## What is in the way

`open(x, l)` is the product, over every surface that the way from `x` to the light meets, of one less its opacity: from either side, and once for each surface crossed, so a receiver between two layers is dimmed only by what lies between it and the light.

- Of a lamp's light: scene-referred surfaces with `casts_shadows` that are among its `casts` ("What a lamp is for", above). A lamp without `casts_shadows` is open everywhere.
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

## All the light

The rules above say what the engine is to draw. Where they stand in for light that surfaces throw on one another (the fill, what a sky sends on, the end of a mirrored chain), a picture exact by them proves the drawing and not the rule. So the exact renderer also draws a frame with **all the light**, the measure of these rules (2026-12-25; the automatic fill had been two to three times too strong and too grey, and nothing said so).

- The surfaces, lamps, skies, what is in the way, the pixel and the look are this page's. What a direction meets sends its whole light towards the point, `L` with its matte and its mirrored part and its emission, by the same rule again, and so on until what is left is below the stated error. Both parts of `f` gather it, over the whole half sphere.
- There is no automatic fill, and a sky gives all of its light by itself: `b = 0`, nothing sent on and nothing darkened by what is near. A fill that the author states is left out and named in the record.
- What the scene does not light sends its own colour as light, as in a mirror.
- **What a thing shows and what it throws** *(`Surface.lights_others`, `k`, 1 unless stated, 0 and up; coming with the measured fill, for the 52nd)*. A picture that shows the colour of lava or of a neon tube can't hold as much light as such a thing gives, which is why film crews hide lamps behind it. So the emission of a surface is seen by the camera as it is stated, straight and through glass, and is times `k` where it lights: along every matte way, and in any fill. Along a mirrored way it is times `1 + (k − 1) · t² (3 − 2t)`, `t = clamp((r − .1) / .3, 0, 1)`, `r` the roughness of the surface that mirrors *(choice: a polished thing shows it as the camera does, and brushed iron beside molten metal is lit as the floor is)*. `k = 0` is a thing that glows and lights nothing. Under a lamp's `stands_in` that lamp's rule holds instead. It isn't held to what light would do in a room: with `k` 1 the picture is true.

### The air, with all the light

*(`3d-light` and `C9`, 2026-12-25. The exact renderer refuses all the light by name in a frame with a density in it until it draws this.)* What a density is made of stands in `C12-densities`' [page](2026-12-24-c12-densities-design.md). Here it is matter and light like any other: it dims and spreads what one thing throws to another, what glows in it lights walls and air, and light that it has spread goes on.

At a place of the air, by channel: `σ`, the depth that its mists have there for each metre; `a`, the share of what they take that goes on as light, their albedo; `p`, where it goes, Henyey and Greenstein's function of `g`; and `q`, the light that is sent there for each metre and each direction alike. Along **every** way, seen, mirrored, matte or towards a lamp, that begins at `x` and meets its next surface `y` at the distance `t`,

`L(x, l) = T(t) · L(y, l) + ∫₀ᵗ T(s) · [ q(s) + a(s) σ(s) · ∫ p(l, l′) · light(s, l′) dl′ ] ds`, `T(s) = e^(−∫₀ˢ σ)`,

`light(s, l′)` being all that arrives at that place of the air, from lamps through what is in the way and by the same rule on, over the whole sphere. A lamp's light reaches `x`, a surface or a place of the air, times the `T` of the way between them, beside the `open` of what stands there.

- **A mist that states what it is made of** (its `a` and its `g`) sends nothing by itself unless it says so. *(No record has these two yet; they come with the clouds, on `c12/bodies`.)* In it the glow about a lamp, the shaft through a window and the bright rim of a cloud come by themselves.
- **A mist that states a colour alone** has written down what others would have worked out: how bright it looks where it covers. That is taken at its word: `a = 0` and `q = σ` times its colour. It takes light from what is behind it on every way, and gives its own.
- **A light** (a glow, a halo, a cone, a shaft) is `q`, its scene light spread over the metres as its shape says, and no `σ`. Under a lamp's `stands_in` it is that lamp's picture in the air: it is seen, straight and in mirrors, and lights nothing, as every such glow. Without one it is a light of its own, a flame, and lights walls and air. So a halo drawn about a lamp belongs under its `stands_in`; and in a mist that states what it is made of it would be counted twice, as the mist makes one itself.
- **What is shown as written** brings its colour as light, white at 1 after the exposure: a shown mist as one that states a colour, a shown light of the part `c` as `below · (1 − c) + c`.
- **Skies, environments and suns are stated as they arrive at the scene** *(choice)*. A haze without an end would otherwise leave nothing of them, and how thick the air above is nobody has said. So a `Haze` doesn't dim them on their way to a surface or to a place of the air, and a matte way that meets nothing brings the sky as it is stated, with nothing added by the haze. Every bounded body (a cloud, smoke, a ball of mist) does dim them, and throws its shadow. A way that is *seen*, straight or in a mirror, and meets nothing goes the camera's `far` through the haze and then finds the sky dimmed by that, as the engine draws it.

## Light inside things

*(Coming; from the study on `c5/scatter-study`, 2026-12-25. Its three choices are `3d-light`'s: nothing is thrown back at the border, the colour of the place seen holds for the whole way, and a fill gives its part where light comes in. No picture is judged by it yet. Two cases: a **body**, a closed thing that light enters, wanders in and leaves elsewhere, such as skin, wax, marble, milk, jade, snow; and a **sheet**, a surface without a thickness that lets part of its light through spread, such as paper, linen or a leaf drawn as one face. Glass and clear water are neither.)*

### What an author states

For a body, by colour channel:

- `C`, its colour: what a thick, flat piece of it sends back of even light. It is the surface's base colour, from an image too, after all that is multiplied in. `m` and `r` stay what they are, and a metal has no inside: the matte part alone is replaced.
- `ℓ`, its mean free path: how far light goes on average before it meets something. `σ = 1/ℓ`. It is a length in the body's own space at rest and grows with the body: scaled by a matrix `M`, a body has `ℓ · |det M|^(1/3)` in the scene *(choice, 2026-12-25: so a candle drawn twice as large, or one that grows in from nothing, looks like the same candle; as a mist keeps its depth when it is scaled, and unlike a haze, whose metres are the world's)*.
- `g`, from −1 to 1, 0 unless stated: whether light goes on forwards after a meeting (0.8 for tissue as measured) or evenly.
- `w`, from 0 to 1, 1 unless stated: how much of the matte part is this; the rest stays matte.

From `C` and `g` follows the share of light that goes on at each meeting (van de Hulst's formula, as in OpenPBR 1.1 and glTF's `KHR_materials_volume_scatter`), with `C` held to 0 to 0.999:

`s = 4.09712 + 4.20863 C − √(9.59217 + 41.6808 C + 17.7126 C²)`, `a = (1 − s²) / (1 − g s²)`.

For a sheet: `c`, what it sends back, and `T`, what it lets through, each by channel, `c + T ≤ 1` held by scaling both.

### A body

In place of `d/π · (light)` the matte part sends from `x`

`(1 − E(v)) / π · [ (1 − w) d · H(x) + w · (1 − m) · S(x) ]`,

`H(y) = ∫ light(y, l) · open(y, l) · max(n(y)·l, 0) dl` over the half sphere of `y`, and `S(x)` the mean of `W · H(y)` over **ways** that begin at `x`:

1. *In.* The way goes in from `x` in a direction spread by the cosine about `−n(x)`. A direction that would start on the outer side of the flat face `g(x)` (on a coarse mesh with smoothed normals) is mirrored at the face's plane, so every way starts inside. `W = 1`. All its numbers (`a`, `σ`, `g`) are those of `x`, to its end *(choice: a spot of colour stays the colour that was painted, as in Cycles; light from beside it is not tinted by where it came in)*.
2. *Inside* it flies a distance `t` of density `σ e^(−σ t)`. If it meets nothing on that stretch, there is a meeting: `W` is multiplied by `a`, and the way goes on in a direction by Henyey and Greenstein's function of `g`. Then again.
3. *Out.* Where the stretch meets the body's own surface from within, at `y`, it ends, and takes `H(y)` there. Nothing is thrown back inside and nothing is bent *(choice, see below)*.
4. *Where it meets another surface within the body:* a solid without an inside (a bone, a vessel) sends the way back by the cosine about its normal, `W` times that solid's `d`; what is see-through lets it pass by `1 − opacity` and does this by its opacity. Another body it enters as in 1, and goes on with that body's numbers until it leaves it, then with its own again. Display-referred things are not met.
5. *A way that meets nothing more* (the mesh is open and it left through a hole) brings nothing. A body should be closed; the engine says so to an author whose mesh loses more than a hundredth of its ways.

- The shape is that of the instant, as everywhere on this page.
- `y` is any place of the body, whether the camera sees it, whether it faces `x` or not. Another thing that touches or crosses the body is never entered by the way out: a finger on a cheek takes no light from it but by the light it sends through the air.
- **With all the light** `H(y)` gathers all that arrives at `y`, by the same rule on. So a body lights what is near it, a candle's wall the table, and light that came through an ear falls on the shoulder. In the engine's rule for surfaces, light arrives once: at `y`, from lamps and sky; the fill gives `H(y)` its part, leaning and darkened by what is near as at any surface.
- **It blocks light as before**, by its opacity. What comes through it does so as light that it sends, never as a paler shadow.
- **As `ℓ → 0` it becomes the matte surface** with `d = C (1 − m)`, as near as `a`'s formula gives `C` back (within 0.002, the table below). So a body far away, or one with an `ℓ` far under a pixel, is an ordinary surface, and the engine may draw it as one.
- *`x` within the pixel, lens and shutter* is averaged as for any surface.

- **An inside stated by place** *(from [What is inside a body](2026-12-25-inside-a-body.md); 2026-12-25)*. Where a body names an `Inside`, `C`, `ℓ`, `g` and a light of its own are functions of the place in the body at rest, and a way takes them **where it is**: the stretch it flies has density `σ(p) e^(−∫σ)`, and each meeting multiplies `W` by the `a` of its own place. *For speed* the engine may take them all at `x`; what that leaves out is that light which has crossed a red layer comes out reddened. A body that names none has its skin's colour, and 1 holds as it stands.
- **`ℓ` from what an author can see** *(for the SDK's `reach`; `C3`, 2026-12-25)*. `R`, the depth at which even light within a body is down to `1/e`, by channel, gives

  `ℓ = R · (1 − g) / (1 − g s²) · s · √(3 − 2 s^1.5)`, with `s` of `C` as above.

  At `C = 0` it is `ℓ = R`; for light colours it runs into diffusion's `R √(3 (1 − a)(1 − a g))`, which by itself would be 1.7 times too long for a dark body. Against the true rate of decay (the largest eigenvalue of the transport equation, 400 orders) `R` comes out within 2.5 % for `g = 0`, and within 12 % for every `g` from −0.3 to 0.84, the most for colours near 0.05 to 0.1. White needs a very short `ℓ` for any reach, which is right: at `C = 0.99` a reach of 4 mm is a mean free path of a thirtieth of a millimetre.
- **Light of its own**, `e(p)` for each unit of length: along every stretch a way gathers `W ∫ e(p) e^(−∫σ)`, whatever `σ` is. In a body that light doesn't enter, it is the emission of the place where it is cut.
- **Glass is the end `C = 0` of the same numbers.** Then `a = 0`: what is met is swallowed, and light that crosses a length `t` keeps `e^(−t/ℓ)` by channel. A tint `T` stated for a length `t` is `ℓ = −t / ln T`. Between glass and milk lies a small `C`: from what a metre swallows (`σ_a`) and what it turns aside (`σ_s`), `ℓ = 1/(σ_a + σ_s)` and `a = σ_s ℓ`, and `C` follows from the formula above read backwards. So no fourth number for cloudiness is needed. Whether light is bent and thrown back at the border is a matter of the skin and not of the inside: the same inside in a skin that bends is a boiled sweet, in one that doesn't it is wax.

**The border (choice).** What light does at a real border is left out: part of what comes from within is thrown back, and what enters at a slant is bent. `C` then would no longer be the colour seen but a lighter one than that, and an author would tune it by eye. Cycles' random walk makes the same choice, and OpenPBR's formula for `a` assumes it. The gloss on top is the surface's own, and the inside gets what the gloss leaves, `1 − E(v)`, once, as the matte part does. It is wrong for a body that one sees into (cloudy glass, a boiled sweet, clear gel); those are clear solids with something in them, and come with refraction.

### A sheet

With `n` on the side of the viewer, the matte part is

`(1 − E(v)) / π · (1 − m) · [ c · H₊(x) + T · H₋(x) ]`,

`H₊` the light on the viewer's side and `H₋` the same integral over the half sphere of `−n`, with what is in the way on that side. Light passes without going sideways. A sheet blocks light by its opacity, and what it lets through is light that it sends (so a lampshade glows and its shadow stays a shadow). glTF's `KHR_materials_diffuse_transmission` is `c = (1 − k) · baseColor`, `T = k · diffuseTransmissionColor`.

*A sheet from a body's numbers.* A layer `h` thick of a body's stuff, in even light, sends back and lets through, with `k = q / √(1 + q²/1.82) · h/ℓ`, `q = 0.75 (1 − g)(1 − C²) / (2C)`:

`c = C (1 − e^(−2k)) / (1 − C² e^(−2k))`, `T = (1 − C²) e^(−k) / (1 − C² e^(−2k))`.

(Kubelka and Munk's two streams, the rate bent for dark colours. Against walks at `g = 0`, `C` 0.1 to 0.95 and `h/ℓ` 0.25 to 8: within 0.02 nearly everywhere, 0.03 at the most.) This is for authors, to state paper or a leaf by what it is made of; the exact renderer takes `c` and `T` as they come.

### Known answers, to prove a walk by

An endless flat layer `h` thick in even light `H` on one side: what comes back, and what comes through, each over `H`. One million ways a number, one standard error in the last digit's place ±5 or less. These are independent of our shaders (a program of thirty lines for flat layers).

| g | C | a | back, through at h/ℓ = 0.5 | at 2 | at 8 | endless: back |
|---|---|---|---|---|---|---|
| 0 | 0.1 | 0.384240 | .0780, .5091 | .1011, .0907 | .1019, .0002 | .1020 |
| 0 | 0.4 | 0.850796 | .2261, .6407 | .3781, .2274 | .4011, .0052 | .4019 |
| 0 | 0.8 | 0.990589 | .2910, .6997 | .5898, .3737 | .7797, .0980 | .8000 |
| 0 | 0.95 | 0.999505 | .2955, .7040 | .6096, .3884 | .8535, .1387 | .9500 |
| 0.8 | 0.1 | 0.757285 | .0527, .7453 | .0900, .3534 | .0990, .0232 | .0985 |
| 0.8 | 0.4 | 0.966115 | .0902, .8769 | .2219, .6552 | .3718, .2528 | .4000 |
| 0.8 | 0.8 | 0.998103 | .0978, .9003 | .2623, .7302 | .5455, .4249 | .7999 |
| 0.8 | 0.95 | 0.999901 | .0978, .9021 | .2646, .7350 | .5592, .4392 | .9502 |

Two more checks. In light that is even from all sides a body of `C → 1` (`a = 1`) sends back all of it, whatever its shape. And pbrt-v4's `volpath` draws the same picture with a `diffusetransmission` surface (reflectance 0, transmittance 1) about a homogeneous medium: our walk on the GPU and pbrt agree on a slab 6 mm thick with `ℓ` = 2.2 mm behind black rods, within 1 % over its bright and dark parts (scene and program: `perf/tools/scatter/pbrtcheck.py` on `c5/scatter-study`).

## See-through surfaces

Along a ray from the camera the surfaces are met in their true order. Each gives `opacity · L` and lets `1 − opacity` of what is behind it through, its highlight included in what its opacity scales *(choice; glass and water with a coat of their own come later, under "Water and glass" in the 3D light design)*. A display-referred surface gives its own colour in place of `L`, into `O` and not into `S`. Surfaces at the same depth lie in the order of `I4`'s `(depth, draw, sub-element)`. Behind all of them is the background, in `O`.

## Light and mist in the air

What a density is and what it sends stands in `C12-densities`' [page](2026-12-24-c12-densities-design.md), section "Exactly" (on `c12/bodies` until it lands). Two things that it leaves to this page (`exact-3d` asked, 2026-12-25):

- **What is shown before a light is no ground beside it.** In root `I4`'s formula `b = O / (1 − W)` is the shown colour beside or behind the light, by which the light covers instead of adding. A shown thing that stands *before* the light (a card before a glow or before a lamp that crosses, a shown mist, a shown light) is in `O` too, and counted there it takes light away for nothing: a glow that alone shows as white over black, seen through a half-opaque white card, came to 191 where 255 is right. So
  `b = (O − F) / (1 − W − V)`, 0 where nothing is left below the line,
  with `V` the share of the picture that shown things nearer than the light take, by channel, and `F` the colour that they show there. For the light sent at one depth both are means over **all** the instants and places on the lens that `O` is a mean over, whether light arrives at that instant or not; over the depths from which light comes, `V` and `F` are then the means weighted by luminance. (Taken only at the instants at which light arrives, they would be set against an `O` of the whole time: a card and a lamp that are there together for a tenth of the shutter before a middle grey gave 239 for 189.) Then `F ≤ O` always. A shown light in the air takes its part `c` from all that is seen through it: light that the air itself sends on that line of sight has the whole of it before itself, from whichever depth it comes, and a surface's light has before itself what of the shown light lies nearer (`exact-3d`). Without a shown thing before a light it is `I4`'s formula as it stood, and a frame in which nothing moves and no density is seen does not change at all. In a still frame one sees `F + (1 − V)` times the picture of the rest, to the end.
- **`o` by channel, and a density's light in it by `1 − V`.** `V` is the share of the picture that shown things before the light take, not a product of what each lets through: a lit pane of .5, then a shown card of .5, then a glow, and the glow counts by .75, as a lit wall in its place would. Each channel has its own `o`, as its own `W`, weighted by the light's luminance; so behind a shown glow that takes more red than blue, light keeps its colour.
- **The air is for the eye and for mirrors** *(for speed)*. That is the engine's rule, and the exact picture's by the page. It leaves out, against [all the light](#the-air-with-all-the-light): that air dims lamps and what walls throw on one another, so a lamp far off in a fog lights too strongly and a cloud throws no shadow; that a glow lights its room; that lamps light a mist, so its glow about a lamp and its shafts are drawn by hand; and that spread light goes on. A mirrored way meets densities as the eye does, a shown light of the part `c` as `below · (1 − c) + c` also where `below` is brighter than white; where it meets no thing it goes as many metres through the air as the camera's `far`, and then finds the sky, dimmed by those. It dims no lamp's light and darkens no fill, and a glow lights nothing. (So an author who wants a glow to light the room puts a lamp in it, and the glow under the lamp's `stands_in`.)

## From lit to shown

Root `I4`'s rule of 2026-12-25 (`science-animation`), in this page's words. What stands in the world has a share `h` from 0, lit, to 1, shown as written, instead of being one or the other; the two are what the other sections call scene-referred and display-referred. No picture is judged by it until the engine draws one; a share between is refused by name.

- **At the point that the eye meets,** with the opacity `a` (an image's alpha, ink and fades included, all the same at every `h`), it gives `(1 − h) · a · L` as light with the cover `(1 − h) · a`, and `h · a · c` as shown colour, `c` what the display-referred thing would show there. It is one layer: what is behind it comes through by `1 − a` whatever `h` is.
- **What takes light and what takes picture away.** Of a density's light behind it, it lets `1 − a` through; in `o`, where that light counts by `1 − V`, it takes only its shown part's share of the picture, `h · a` of what comes through to it.
- **A density** (a glow, a haze) has no cover for its light to count by, so its light, `1 − h` of it, counts in `o` by `1 − h` in place of in full *(reading)*. Else a glow far above white would stay at its lit brightness until `h` is nearly 1 and then drop.
- **In light's way** it takes `(1 − h) · a`. Whether it counts as opaque there is asked of `a`, so that nothing jumps at the first step from 0.
- **In a mirror, and with all the light,** it is met with its whole `a`, and sends `(1 − h) · L + h · c`, the `c` as light with white at 1 after the exposure *(reading: a mirror shows a display-referred thing by this page, so what fades there is its light and not the thing)*.
- A card's drawings are first made one picture, and that has the share; it is paper with `1 − h` and shown with `h`.

## Cards

As `C12-cards` states them (2026-12-24). A card's content is evaluated where the ray meets its plane, at that very point, so each path covers it or does not, and pixels are averaged as light.

- *A scene-referred card is paper:* roughness 1, no metal, no emission, always two-sided. `g` is its plane's +Z turned to the side that the viewer sees, a mirroring transform counted in, so from behind it is lit by what stands on the viewer's side and nothing comes through; the drawing is then the same one mirrored, in the same paint order.
- *Its drawings make one picture:* they mix among themselves as they do flat ([the 2D page](2026-12-24-2d-picture-definition.md), groups, blend modes and gradients included), in encoded values. The colour without its alpha, decoded to linear light, is the paper's `c`; it is lit once and laid on what is behind as light, with that alpha. *(Until `c12/card-pictures` is switched on the engine lights each path by itself and mixes them in paint order as light; the exact renderer can draw that rule too, by a named switch.)*
- *It casts nothing today:* no card, opaque or not, is in a lamp's, the sky's or the fill's way, which is the one exception to "every opaque surface" above. By design it will cast where its author says `casts_shadows`, in the shape of its content's alpha.
- *A display-referred card* gives its colour unlit, as display-linear light in `O`, in its order and depth as any surface.
- Paths of one card tie in depth and lie in paint order.

## Lines and points in space

What is given as a line or a point (the record `Lines` of `C12-lines-3d`), never a mesh, however thin. Root `I4` states the rule, `C12-lines-3d`'s [study](../ledgers/2026-12-25-3d-picture-study-lines.md) its reason; they confirmed this section on 2026-12-25. No picture is judged by it yet.

- **At one instant and one place on the lens** a curve is a strip about its picture, `w` pixels wide where it is asked, by its own width and depth. It is drawn `max(w, 1)` pixels wide, and its light or its cover, whichever it gives, is multiplied by `min(w, 1)`. A point is a round disc, `max(d, 1)` across, multiplied by `min(d, 1)²`. So a thin thing's whole light is what it would be at its own width.
- **The pixel is the output's.** An exact picture of lines therefore holds for one size, and a finer picture of them brought down to it isn't the same picture.
- **A place on the widened strip stands for the place on the true one that is as far across it by share:** the edge for the edge, the middle for the middle. What is in the way of it, its depth, its haze and its colour are asked there. So a thread behind a wall's edge is hidden or open as the thread itself is, and nothing jumps where `w` passes 1.
- **A curve counts once at a place,** whatever its pieces do at a joint. Where one curve crosses itself in the picture it counts at each depth, as two curves would.
- **Then as everything else:** the light is averaged over the shutter and the lens at each place of the pixel, the look is applied there, and the pixel is the mean of its places. The thinning comes before the look, so a thread eight times as bright as white and a quarter of a pixel wide shows as twice white does. A curve with a share of the shutter of its own is averaged over that share, about the shutter's middle, while what hides it keeps the whole.
- **Its own smear can be held** (`most_smear`, 0 for no limit): with `d` the way that a point of the line goes across it within its share of the shutter, and `w` its width after "at least a pixel", its poses move about the middle by the factor `min(1, most_smear · w / |d|)`, with the light unchanged.
- **Without lamps on it** a line is flat, one colour all across, whether its width is given in the frame or in space. Between two points width and colour run evenly, a `Color` in encoded values and a `Light` in linear light. A shown line takes neither look nor haze: its cover times its opacity mixes in display-linear light as a card's does, or adds where it covers nothing (`covers = false`).
- *Later, and refused by name until the engine has them:* a line that lamps light, which is a round thread of its width in space, and the shadow and the mirror image of a line, which meet that same thread.

## The lens

As `C4-frame-output` states it (2026-12-24, `c4/world-layers`; no picture is judged by it yet). A perspective camera's `Aperture` is the diameter of its lens in units, 0 for none; `FocusDistance` is how far ahead of the eye it is sharp, along the view's axis, and counts as the near clip where it is less.

- The lens is an even, round disc about the eye, parallel to the picture. A pixel's rays start on it and pass through the point of the plane of focus that the ray from the eye would meet. So a thing at depth `z` under focus `s` has a disc of `A · K · |z − s| / (z · s)` on the screen, `K = (H / 2) / tan(fov / 2)`. No blades, no darkening or squeezing towards the corners, and no change of brightness; `LensShift` moves the picture and leaves the disc.
- Everything that stands in the world goes through it: solids, glass, cards, text in the world, and flat layers with a distance, each at its anchor's depth facing the picture. What is flat or fixed to the frame does not.
- Each ray meets what is see-through where it passes, takes its cover and colour there and goes on, so two soft layers hide each other by the place on the lens.
- The mean over lens and shutter together is of light, not clamped, at each place of the pixel by itself; `I4`'s "The picture at a place of the pixel" makes a colour of it, and the pixel is the mean of those. The engine holds a disc to 0.32 of the picture's height; this page does not.
