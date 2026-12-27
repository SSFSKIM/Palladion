# What is inside a body

Format page for the ledger's row of the same name. Written 2026-12-25 by the schema's owner on [`science-animation`'s trial](../ledgers/2026-12-24-science-animation-study.md) of eight moments drawn by lot, for `C5-cut-open`, `3d-light`, `C12-densities`, `C12-package-shaders` and `C3-Manim-Advisor`. Status: **settled in its shape: `C5-cut-open`, `C12-package-shaders`, `C12-densities` and `3d-light` have agreed. The words are `C3`'s, on the [names page](2026-12-23-c3-names-for-new-entries.md): `inside=`, `P.Matter`, `P.ShaderMatter`, `depth_at`. `C5-cut-open` takes steps 1 and 2, `C12-package-shaders` the point `Matter`.**

## What it is for

Five of the eight moments lost most at one place, for all four authors: a solid here is a skin. Coolant warm here and cold there in the hollows of a casting became 12,919 balls. Wax that melts from its rim, rock in layers, a lit path in a brain, a cloud cut open: each was drawn as something else. Films about bodies, machines and the ground live by what is inside.

Four pieces that are being built answer a part each, and each differently: a cut face has one `CutColor`; light that wanders in skin or wax takes all its numbers from one place, the one that is seen; a clear solid has one colour by the length of the way; what is marched ends at a box and never at a mesh. Built so, a body could be cut *or* cloudy *or* lit inside, and never two of them with one statement.

## What it is

**A surface that is a `body` names its inside: what it is made of, by place and time.** Everything that gets below the skin asks it.

- **A function of the place in the body's own space, at rest.** So rock keeps its layers when it bends, and a heart its muscle when it beats. What moves *through* a body, heat or coolant, is time in the function, or a [field](2026-12-24-sampled-field.md).
- **What it gives** at a place, in the numbers that the [light page](2026-12-24-3d-light-definition.md) has for light inside things: *colour* (what a thick piece of it sends back of even light, by channel; it alone says how much goes on at each meeting: 0 is glass, which only swallows, near 1 is milk), *way* (how far light goes before it meets something, by channel; 0, the default: it is opaque), and *light* that it sends itself.
- **A way is a length in the body at rest and grows with the body** (by the cube root of a determinant, as on the light page: that of the matrix from the body at rest to the scene, `M · (RestSize · at_rest)⁻¹`), so a candle that grows in from nothing stays the same candle. So is the metre by which `light` is counted.
- **What happens at the border belongs to the skin,** the `Surface`: whether light is bent there and thrown back. The same inside is a boiled sweet in a skin that bends light and wax in one that doesn't.
- **Opaque is the end of the same scale** and no other kind. With a way of 0 nothing is seen of the inside but where the body is cut, and there it is the colour at that place, lit as a surface.

| Who asks | What it does with it |
|---|---|
| a cut face | an opaque body: the colour and light there. One with a way: the face is one more piece of skin, and what lies behind it is the inside |
| light that wanders in skin, wax, marble | the numbers where the light is (exact), or those of the place that is seen, for its whole way (the faster form, as today) |
| a clear solid | what the way through it swallows, by place: with colour 0 a length t leaves e^(−t/way) |
| smoke, coolant, a lit path, a cloud in a vessel | a march from where the ray enters the skin to where it leaves, other solids within it met on the way |

**What fills a vessel** is a body whose skin is the vessel's hollow, and its level a cutter that stands in the scene while the vessel tilts.

**How the march stays exact at the skin** (`C12-densities`, 2026-12-25, advisory): the walk runs over a grid of how deep a place lies, a cell or two past the skin, and keeps what has gathered at ten places on the way, as for clouds. The skin itself is its own triangles in the pixel, at full size: a pixel reads what has gathered at the depth where it enters and where it leaves, or at the solid that it meets inside, and takes the difference. The edge is as sharp as the mesh, and a hollow is one more pair of depths. The light inside is the clouds' solver, fed by place.

## How deep a place lies in a body

One author said every hollow twice, as a shape and as a distance. A leaf answers it: how far below a body's skin a place lies, below 0 outside, in the body's own space at rest. It serves formulas (rust from the rim inwards, wax that melts from outside), rows (which balls are inside), shaders, and `P3`'s liquids in vessels. The SDK's own solids answer by formula and a mesh by a tree on the processor. On the card a shader's `at.depth` walks a tree over the skin's triangles at rest, which stays there from frame to frame (`C5-cut-open`, 2026-12-26, built for cut faces): exact, right for sizes that change and for formula surfaces that change their shape, and nothing of it is in the package. (A field made at the build stood here.) A march may ask the same tree, or keep its own grid where asking at every step costs too much.

## The record

```
// Surface: inside:uint = 4294967295        // an Inside. Of a surface without `body`, a mesh with holes, only light that wanders asks it
// Surface: at_rest:[double]                // 12, three columns and a place, constant; absent: the identity. A determinant of 0 is refused
// Property RestSize                        // 3, base 1 1 1. A place in the body at rest, in metres = RestSize · (at_rest · the place in the
                                          // surface's own space). Of any surface that states `body` or names an Inside: a way is
                                          // counted in it. Written where the surface's space isn't in metres and somebody asks
// Property InsideShare                     // 1, base 1, held to 0 to 1: how much of the skin's matte part is light from inside, the light
                                          // page's w. Its image (SurfaceMapKind Inside) is numbers: the red counts, multiplied in, as a coat's

/// What a body is made of, by place. A node, a definition as a Shader is. Its colour, way and light are ShaderValue children by these
/// names, as a Shader's fields are; they hold for the whole body and may change in time. By place they come from a Shader of point
/// Matter, and what that does not give stays as it is stated here.
///   color   3, linear; absent: CutColor, or the skin's BaseColor
///   way     1 or 3, metres of the body at rest; absent: 0, opaque
///   light   3: with a way, sent by each metre at rest; opaque: as Emission
table Inside {
  shader:uint = 4294967295 (id: 0);
  forward:double = 0 (id: 1);  // how far what is thrown on keeps its direction, the light page's g: 0 to all sides alike; a cloud or
                             // milk .84, tissue .8 where its way is given as measured. One for the body: it decides how far light
                             // gets in (`C12-densities`)
  finest:double = 0 (id: 2);   // with a shader of the author's own: the shortest way, in metres of the body at rest, on which what it
                             // says changes; 0: a 64th of the body's longest side. Of a formula never stated: its ranges say it
}
// ShaderPoint Matter       // static Matter at(Params p, InsidePoint at, uint seed): at.place in the body's own space at rest, at.width
                            // (what is asked for there, a pixel's or a step's; 0 for the exact line), at.seconds, at.depth below the
                            // skin. It gives color, way and light, each with its default: a type with a colour alone is opaque
// ExprOp Depth             // `index`: which body, by its Surface's node, the first of one in several; `args`: the place at rest
```

**The body at rest has metres** (`C5-cut-open`, 2026-12-26). A surface's own space has none: the SDK's box of 4 by 2 by 1 is a cube of side 1 that its node stretches, and a model comes in parts, each in a space of its own, below a root that `height=2` scales. Said there, layers would run from −.5 to .5, 4 mm would be 4 thousandths of a radius, and how deep a place lies would have no answer. So each surface says how its space lies in the body's, and every place, way, `finest`, depth and metre of `light` is counted in the body's. Two like boxes still share one mesh, and the parts of a model one inside.

- *Of the SDK's solids* the two hold the sizes alone and neither their place nor their turn: x, y and z are metres from the middle, along the solid's own axes, so a log's rings are `hypot(x, y)` however it lies. *Of a model* it is the model's own space as it was brought in, its `height=` counted, for each part as it stood then.
- **What makes the thing is its shape, what is done to it later stretches it.** A size that follows a value (`P.Cylinder(1, height=level)`) stands in `RestSize` as that same value. So a candle that burns down by its height loses what it burns (its layers counted from its foot, `z + level / 2`, since z begins in the middle), and 3 cm of rust stay 3 cm; one that is scaled, or grows in from nothing, is the same candle at every size. A number taken from the value when the script runs would not do: it is 0 for what starts from nothing, and unknown for what follows the voice.
- `at.own` of a surface's shader stays what it is, −1 to 1 over a ball; `at.place` of a `Matter` is the place at rest.
- *Depth.* For the SDK's box, ball, cylinder, cone and ring `depth_at` is written as plain arithmetic, live sizes included. `Depth` is for meshes, by a tree over the triangles at rest; one whose `RestSize` changes is refused by name until somebody needs it.

*Why a node and a property, and not expressions in a table* (`C5-cut-open`, 2026-12-26): what follows a value is always a size, and a property has what an expression in a definition would have to be given again, tracks, reads, a step's own time, keys and bounds. So has a value of a shader. `wax.animate.set(color=...)` and one matter for all parts of a model come with it.

**Where on the skin the inside counts** (`3d-light`, 2026-12-26). Skin, hair, nails and a shirt are often one mesh with one picture, so the surface says by a number and an image how much of its matte part comes from inside; the rest is matte. It belongs to the surface as its roughness does: it tells where there is skin, and not what is in it. An imported mask of this kind goes onto it. A cut face has no images and lies inside, so the share doesn't count there, nor for a clear solid or a march.
- *A mesh with holes* may name an inside too, since most figures are open at the neck, the eyes or the wrists: light wanders in it, and what leaves by a hole is lost, as the light page says. A filled cut, a march and a clear solid must know in from out, so they still ask for a `body` and are refused by name without one.
- *Where this ends:* one surface has one inside. Two kinds side by side in one mesh, lips and a horn, are told apart by the place at rest in a `Matter`; how far light goes has no image over the skin yet. If imported figures need one, it is one more image kind of this sort, read at the place that is seen.

**One form for whoever asks** (`C5-cut-open`, 2026-12-26). A cut face, a march, wandering light and a clear solid all call one function, a type of point `Matter`; none of them has a second road for formulas. A formula of the place is a type too: the engine brings one `Matter` whose colour, way and light are [formulas handed to a shader](2026-12-25-data-from-data.md#a-rule-said-once), and `inside=lambda x, y, z: ...` names it. The formula stays in the package as the expression that it is, and the build writes its Slang, by the same rules as for a surface's kernel. So no second translator of formulas stands in the SDK, whose numbers could differ from the first one's; and the processor still reads the formula, which is asked for by the exact renderer, by the bounds of the way that a march steps by, and by whoever has to know whether an inside changes in time. A leaf `Depth` of the body itself is `at.depth` there.

*An author gets words and no arithmetic.* "This tint after this length" is colour 0 and way −t / ln T; a cloudy glass is said by what a metre swallows and what it turns aside; skin, wax, milk and jade are named materials that carry their colour, way and `forward`. The SDK works the numbers out. (A field for how cloudy a thing is stood here first. Beside the colour it broke what the colour promises for every value but 1: `3d-light`.)

*`Matter` is a function that others are compiled with* and no kernel of its own, since four kernels ask it; whoever asks passes the width. `at.depth` costs nothing to a type that doesn't read it, so rust or wax states no hollow a second time in Slang (`C12-package-shaders`).

*A march steps by half of `finest`,* or by what a pixel sees where that is larger, and finds nothing finer: a thin layer that nobody announced is met in one pixel and missed in the next (`C12-densities`, 2026-12-26). It stands beside the shader and not among its `Params`, which are the author's own. How much light a metre takes at the most is not asked for: the march has it from its own steps, and a shader that is empty in most places is given a smaller body. A cut face and the exact line, which ask at places and not along a way, don't read it.

*Which place is at rest.* Of a body that moves as one, or is moved by a [bending](2026-12-25-bending.md), it is known everywhere. Of one whose skin alone is posed (a figure, samples), it is known for a cutter that goes along with it: the cut is made at rest, and the face is posed with the skin. For a cutter that stands in the scene and sweeps through such a body, `C5-cut-open` proposes (2026-12-25, tried in step 2, judged in motion): every point of the cut's outline lies on an edge of the skin, whose two ends say its place at rest, and the places inside the face are filled in smoothly from the outline. In a stiff pose that is exact, and where the body bends the natural guess. If it doesn't hold up, the face takes the place now, and the build says so.

## In steps

1. (built on `c5/inside`, 2026-12-26) **A cut face wears its body's own material** at its own place, and the material is told that this is a cut (`at.cut`): layers of rock, wood, marble, a skin over flesh, from an author's shader as it is today. No record. `C5-cut-open`.
2. `Inside` for opaque bodies: values for the whole body and an author's shader first, by formula as soon as a shader's field may be one; and `Depth`. `C5-cut-open`; the point `Matter` and a formula as a field, `C12-package-shaders`.
3. The march between a mesh's skins, with whatever stands inside: `C12-densities`, on the form that clouds and authors' bodies have.
4. Light that wanders, and clear solids, by place: `3d-light`. Until then they take the numbers of the place that is seen. The scatter study's fields become `Inside`.

*Refused by name* until each is drawn. **From now on none of the four takes a colour, a density or a way of its own into the schema that this would have to replace;** what holds for the whole body is a constant here.

## Judged by

An engine block cut open with coolant that turns warm from one end; a candle that melts; the ground in layers under a town; a nerve that lights up in a brain while the camera goes round; the same scene whole, then cut; a brick of jelly with a cherry in it, half cut. By new authors, a line or two for each inside.
