# Layers in the world: how the engine holds and draws them

> **Parent:** [one camera for everything](2026-12-23-c4-one-camera-design.md), step 1 of its building order (`C4`, `M2`). The owner chose to build it on 2026-12-24 ("All four"). Status: second draft, after `C3`, the Phase 1 writer, `render-research`, `C2-shapes-svg` and an independent reviewer read the first; **the package's record is agreed**, the rest is `C4`'s to change by measurement. Rests on [kept layers](2026-12-23-n5-kept-layers-design.md) (`render-research`, on `c12/n5-kept-layers` until it lands) and on root `I4`, "Layers in the world".

## In short

- The camera's arithmetic is done once, in the evaluator. The renderer gets a list of pictures from back to front, each with the map that lays it down over the shutter, a width of blur, an opacity, a brightness and a blend. (With 3D in the same space, step 2, it also reads their distances, which stand in the list from the start.)
- A picture that holds still is `C12`'s kept layer, drawn once. All the pictures that change in a frame are drawn together, by one node that belongs to that frame.
- One new pass lays the pictures down as light. A second new node makes a blurred copy of a picture, which stays valid while the layer only moves.
- A frame without a layer in the world has the graph, the bytes and the time it has today.

## The package (binding)

```
enum Stands : ubyte { World = 0, Flat = 1, Fixed = 2 }     // in the world; flat, moved by camera.frame; fixed to the frame
enum LayerShutter : ubyte { Sharp = 0, Blurred = 1 }

/// One way a node, with all under it, stands before the camera, laid out at a moment.
table WorldLayer {
  stands:Stands (id: 0);
  /// The moment whose camera it is laid out for: the camera that the frame at that instant shows, every step that takes
  /// effect there applied.
  laid_out_at:TimeAnchor (id: 1);
  /// It begins as the entry before it in the list is seen by that same camera (of the first entry: as plain flat), and
  /// not as the layout says.
  as_seen:bool (id: 2);
  /// The point, in the layout's coordinates, by which it stands in the world. A turn of the camera leaves it in its place.
  anchor:Vec2 (id: 3);
  shutter:LayerShutter (id: 4);
}
Node.world:[WorldLayer]
Camera.frame_distance:double = 20          // the plane ahead of the camera on which the frame's units are true
PropertyId.WorldChoice                     // 1, for whole frames: 0 plain flat, k the entry k − 1
PropertyId.Distance                        // 1: how far the node stands from the camera it was laid out for, at its anchor
PropertyId.Brightness                      // 1: multiplies the light of the node and its subtree, inherited as Opacity is
PropertyId.FocusDistance, .Aperture        // of the Camera node: ahead of the eye; the lens's diameter; units
PropertyId.LensShift                       // 2, of the Camera node, units of the frame
ReadChannel.Seen                           // 7, of a node: its map from the layout to the frame, and how far ahead of the eye
ReadChannel.PlaceIn                        // 3: a node's origin in another node's own space, its height above it included
```

- **A layer's scale follows from its `Distance` at the moment it is laid out.** An entry holds no distance of its own, so the two can't disagree. `at_distance(40)` after a play steps `Distance` at that frame; a thing that is laid out again without a new distance stays where it stands.
- **The camera is the scene's `Camera` node,** with the view group's transform, `camera.frame`, on top of its pose. An entry that stands in the world needs a perspective one. For a 2D scene the SDK writes one that looks level along +y with z up, so that a drawn scene stands upright in the world. `frame_distance` is `4 / tan(fov/2)` of the lens it starts with: an animated `fov` is then a zoom of the lens and no movement.
- **`Seen` is how anything follows a place on the screen:** `camera.project(drawing)`, a label beside a layer, a focus on a figure. It is the same arithmetic that draws the layer, so a figure in focus has a blur of 0. It depends on the pose, the lens, the view group, the choice and `Distance`, and not on focus or aperture. All these properties can be read by a `Property` read.
- **`PlaceIn` is where a lamp stands to what it lights** (`light-transport`'s, for light computed from a form): across by the maps between the two, and in height by how much nearer the lamp's layer stands, plus the lamp's own z, all in the lit part's units. Two that stand differently (one in the world, the other flat or fixed) are taken as they lie in their layouts' own coordinates, as if on one flat plane, no Distance counted: a layer is laid down where its layout shows it, so that is where the author saw the lamp. (Of a lamp fixed to the screen that is so while the view group is at rest.) The value always exists and nothing is refused for it. (A refusal stood here first; it needed to know which frames use the value, and two reviews found five holes in that.) No camera is in it, so a lit picture stays kept while the camera moves.
- **What acts on the finished picture:** `Opacity`, `LayerOpacity` and `Brightness` on the layer's node, and `Opacity` and `Brightness` above it. A brightness multiplies the light there. What is inside the layer acts on its draws. So a layer that fades or flickers as a whole is still one kept picture.
- **`Brightness` on a draw** is a factor on the encoded, premultiplied colour, sRGB's curve taken at the brightness: exact for white, somewhat deeper in the darks, and one multiplication for a colour, a gradient and a picture alike (`C2-shapes-svg` builds it in the paints). The factor is `encode(b)`, one curve of the product of `Brightness` over the draw's node and those above it, inside a layer in the world only those below the layer's node. A blurred picture of a drawing takes its user's product times its source's; one that is tinted (a shadow, a glow) has a colour of its own and takes its user's alone, so that a glow brightens and dims with its lamp. From 0 to 1 it is allowed everywhere; above 1 only under an entry that stands in the world.
- **An order by a named object** (`C3`'s `Order`) puts draws into the picture the named object is in. Each entry's map onto its plane in the world is constant, so the draws enter by their own map and the inverse of the other's, and a kept picture stays kept. At different distances it is refused with the frame's time.
- **Refused by name:** a choice, a `Distance` or a `Brightness` on 3D content; an entry on a node inside another that has entries, or under a clip, a mask, or anything else that makes one picture of several; a blend of a layer in the world other than `Normal`, `Plus` and `Multiply`; `as_seen` where the film picks another entry than the one before it on the frame before its moment; a `Distance` not above 0 where a layer stands in the world; a view group whose scale is uneven or not above 0; a layer in the world beside 3D content, until step 2. The layer's node may have a clip, a mask, a `LayerOpacity` and a `Skew`.
- **Other reads are unchanged:** what lies in a layer is measured in the layout's coordinates.
- The SDK's default for `shutter`, which an author says by `at_distance(d, motion_blur=True)` or `False`: `Sharp` for a layer that moves or changes shape by itself, or holds something that does; a flicker or a fade doesn't count. The owner was told that drawn figures stay sharp, and an author can say otherwise.

Later, each a field beside these: a slope of `1/distance` across the layout, for floors, walls and turned cards; what a layer does when the camera turns, if it is not to face it; another range for the fade near the lens; the split of colours in place of blur.

## The arithmetic (binding)

At an instant the camera has a pose `P`, the angle `fov`, `LensShift` `h` and the constant `F = frame_distance`; the view group's transform is `frame(x) = R(θ)·m·x + e`; the frame is `H` high. `K = (H/2) / tan(fov/2)`.

- **The frame moves the eye** in the pose's axes: across by `c = −R(θ)⁻¹·e / m`, ahead by `f = F·(1 − 1/m)`.
- **A point** `(X, Y)` across and `D` ahead of the pose is seen at `R(θ)·(K·((X, Y) − c)/(D − f) + h)`. The lens's shift moves the picture and gives no parallax.
- **Laid out** at its moment, with the values of that moment marked ₀ and `d₀` its `Distance` there: the layout's point `x` is seen at `L(x)`, which is `frame₀(x)`, or the entry before's map for `as_seen`. So it stands at `(X, Y) = c₀ + (R(θ₀)⁻¹·L(x) − h₀)·d₀/K₀`, `D = f₀ + d₀`, in the axes of `P₀`. This is the entry's constant map onto its plane. With `Distance = d` only `D` changes, to `f₀ + d`: a thing keeps its true size and its place across.
- **Seen now, the pose only moved:** by the same formula.
- **The pose turned:** the anchor's place in the world is seen by the formula; about it the layer faces the camera, at the size that the anchor's distance gives; and it is turned in the picture by the angle by which the world's vertical `v`, in the picture's own axes (`atan2(v·right, v·up)`), has turned since the layout. (Not the vertical as it is seen at the anchor: under a tilted camera that leans in perspective, so a layer off the middle would snap by several degrees when a turn begins.) So a tree stays upright under an orbit and rolls with a rolling camera. Where the layout's camera looked within 5 degrees of straight up or down, its own upward axis takes the vertical's place. A camera that now looks exactly along the vertical sees no direction of it: the angle counts as 0 there, which a tilt down to it approaches.
- **Flat:** `frame ∘ frame₀⁻¹ ∘ L`, which is `frame` unless `as_seen`. **Fixed:** the layout's coordinates are the frame's; with `as_seen`, `L` for good.
- **Blur:** a disc on the screen of diameter `A·K·|z − s| / (z·s)`, with `z` the anchor's distance ahead of the eye and `s` the focus, held to at least the camera's near clip (a unit is a metre once 3D stands in the same space); at most `0.32·H`. The lens is an even round disc about the eye, parallel to the picture; each layer is softened by itself, and the results are laid on one another; two soft layers don't hide each other by lens place.
- **Near the lens** the opacity falls from 1 to 0 as `z` goes from `F/20` to `F/40` (1 and 0.5 at the default of 20), and nothing nearer is drawn. So a close scene, whose `frame_distance` is small, shows its layers.
- **Order:** the farther first. Layers whose planes are the same, by the layout's axes and their distance along them to one part in 10⁹, are at one distance also when the camera has turned: they lie together, at the place of the first of them, in paint order.

**The layout's own camera shows the layout,** as an identity and not as a rounding: there the map is `frame₀` itself. So places, sizes and opaque cover don't change when a drawing is given a distance. What is half transparent does: it now mixes as light, as the owner chose, so a white mist at half opacity over black reads 188 and not 128. The guide says so.

**One instant for all that is sharp.** Today's shutter opens at the frame's start and runs forward. In a frame with a layer in the world and an open shutter, everything that is not smeared (a sharp layer's map, every content, flat drawings, blur, order, fade) is taken in the middle of the shutter, so that a sharp figure keeps standing on its blurred ground. The smeared maps go from the opening to just before the closing, through that middle; three instants, and a parabola through them. Without a shutter, or with one step, the instant is the frame's start as today. With 3D in the frame, flat drawings keep `I4`'s rules.

## How it mixes (binding)

At one instant, for a layer as its map lays it down:

1. **A layer's picture** is its content blended as any overlay is, in encoded values: a premultiplied colour `c` and an alpha `a`. A sharp layer has them once a pixel, with cover averaged in encoded values, so its edges are those of a flat drawing. A blurred one has them at every point. Inside a layer in the world no sum of colours is held at white, neither a group's nor a blurred picture's source; alphas stay within 0 to 1, a mask's luminance counts as at most 1. The blend modes there go by [the camera page's rule](2026-12-23-c4-one-camera-design.md) for colours above white: with `cs = cs₀ + rs`, `cb = cb₀ + rb` and `cs₀ = min(cs, as)`, `cb₀ = min(cb, ab)` by channel, the [2D page's](2026-12-24-2d-picture-definition.md) sum `(1 − ab) cs + (1 − as) cb + T` takes its `T` of `cs₀, cb₀` and adds `rs ab + rb as` for `Screen`, `rs ab + rb cs₀` for `Overlay` and `SoftLight`. `Multiply`, `Darken`, `Lighten` and `Plus` take the whole colours. (By the flat form, white screened over a lamp twice as bright as white would darken it to white.) A flat drawing keeps the 2D page's forms.
2. **As light:** `a · decode(c / a)`, not cut at white, times the layer's `Brightness` and `Opacity`; its alpha is `a` times the opacity. Where the content holds a draw or a group that blends by `Plus`, at any depth but not in a mask, what `c` has beyond `a` is light that was added and no colour above white: with `i = min(c, a)` by channel, `a · decode(i / a) + decode(c) − decode(i)`.
3. **The lens** takes the mean of light and alpha over the disc around each point, and the pixel the mean over itself, both of light. A disc `d` pixels of the frame across passes over from the sharp picture to the blurred one, or an edge would jump as the blur begins (by up to 60 codes, encoded cover against light): `(1 − w) · sharp + w · blurred(d)`, `w = clamp(d / 0.7 − 1, 0, 1)`.
4. **The fade near the lens** is part of the opacity and falls linearly.
5. **On one another** from the front, `out = 0`, `left = 1` by channel. `Normal`: `out += left · light`, `left *= 1 − alpha`. `Plus`: only the first. `Multiply`: only `left *= 1 − alpha + light`. At the end `out += left · decode(background)`.

**The frame is the mean of that over the shutter,** from its opening to one Flick before `opening + angle/360 · the frame's length`. The maps are taken at the opening, in the middle and at that last instant, and between them each of a map's numbers goes along the parabola through its three.

Flat and fixed drawings are composited among themselves and then lie on this picture once a pixel, by `I4`'s rule for an overlay: `c + (1 − a) · encode(light)`, with sRGB's curve carried on above white and the sum held at the brighter of white and `encode(light)`. What is still above white at the end is bent to the output's peak, with a finish or without one ([the camera page](2026-12-23-c4-one-camera-design.md) has the formula); a judge of the layers compares the light before that.

## The frame's description

```
struct SeenLayer {
  shared_ptr<const OverlayStep> content;    // what lies below the layer's node, in the node's own space; no header, no base
  vector<OverlayHeader> seen;               // the node's space → the frame: the camera's map × the node's own place and
                                            // what is above it; one, or three over the shutter
  float z, blur;                            // ahead of the eye; the disc's diameter in units of the frame
  float opacity, brightness; BlendMode blend;   // of the picture; its content is evaluated with both at 1
  uint32 entity;                            // the layer's node; in no hash
};
FrameDescription.world: vector<SeenLayer>    // back to front; hashed; empty for every scene of today
```

- So a layer's own movement (a boulder that rolls away as one drawing, a bird that glides) is in its map, keeps its picture, and is smeared if the layer is `Blurred`. What moves inside it is in its content and is never smeared.
- The snapshot has the same section, so that the bridge and the full evaluation stay the oracle.

## The graph

```
engine.layer2d    (content, cells, part)                   kept: C12's, unchanged
engine.layers2d   (this frame's changing layers)           ← the kept parts they hold; one picture each, at the frame's pixels
engine.lens2d     (content, cells, part, width)            ← a picture's parts; light, premultiplied
engine.world2d    (maps, widths, opacities, blends, …)     ← all of them, as lists; the picture in light, opaque
engine.composite                                           ← world2d on a port of its own, in the background's place
```

**Every layer reaches the lens and `world2d` as one picture.** A content that holds still for longer than the kept layers' reach is one kept picture; for a layer in the world it is kept whenever it is blurred, smeared or worth two covers. Else the frame draws it: what of it holds still is read from kept parts, the rest is drawn afresh, and they are joined in encoded values, as inside any overlay.

**`engine.layers2d`** draws all changing layers of a frame in one run of the front passes, since a run for each costs about half a millisecond on an L4. Their cells are the frame's pixels, held as half floats, reaching past the frame's edge as far as blur and shutter need. So a scene at rest shows each layer exactly as drawn. It is the function of `engine.overlay2d` over each layer's step, on a picture with an origin and a size of its own, and gives the same words (`motion.overlay.v2`), not cut at white. Its product belongs to the frame and never enters the shared store. `render-research` builds it after kept layers have landed. `lens2d` and `world2d` read a kept picture by `layerIn` and a frame's own by `overlayRecord`.

**`engine.lens2d`** turns a picture's cells into light, averages them down, and gathers over a disc whose edge counts by how much of a cell it covers. Averaged as encoded values, fine dark and bright detail would come out too dark, so the averaging starts from cells near the picture's own.
- *Widths:* a standing layer has one width over the frame, so a wide disc is made at exactly that width, anew on each frame of a focus pull and kept while the width holds. Two widths mixed leave a ring between their edges, which pulses around a small lamp during a pull (found by the first trial with steps of `2^(1/4)`). Mixing stays for small discs, where no ring shows, and for layers that lean.
- *Towards sharp:* a disc under 0.7 pixels across is none; from there to twice that the sharp picture passes over into the first copy. A copy's cells are an eighth to a quarter of its width and never finer than the picture's.
- *Towards wide:* the source's cells are chosen by the blur and not by today's size, so a layer that sweeps past the lens asks for no more cells than a sharp one, and a push doesn't rename copies that still hold.

**`engine.world2d`** works by tiles of 16 × 16 pixels from the front, as `coverage2d_stack.slang` does, and stops where layers cover all of a tile or pixel: `out += left · light`, `left *= 1 − alpha`; `Plus` adds and covers nothing; `Multiply` multiplies `left` by channel. The background is behind all. Nothing stops at white. Asked for entity ids it is given pictures that hold them (all drawn afresh, as today's step without kept layers), and writes the front one's.

**Over the shutter:** the average over the whole open interval, with no gap that shows, no change of sharpness at a tile's edge, and none in time when a movement starts slowly. The layers are laid on one another at each moment and the results are averaged, as the root's rule on coverage and backdrop asks. Averaged each alone first, two pieces of scenery that meet at an edge and move together would let the background through along it, up to a quarter of its light. So all smeared layers in a pixel share the same parts of the interval; inside a part each may be averaged alone. *Advisory:* one count of reads for a layer in a frame, two at least once anything moves, about two a pixel of its fastest movement in view for short streaks and one for long ones, at the middles of equal parts; for streaks longer than about 32 pixels, reads stretched along the movement and not across it.

**What it is off by, and the known miss: fast turns and strongly bent paths** (2026-12-26). Each half of the open shutter is read as one straight line, so where a path bends inside a half, streaks stand beside where they run, and break where one tile of 16 × 16 pixels meets the next. Smaller tiles don't help: at 8 and 4 pixels the errors below stay as large.

A camera that travels gives straight paths. The engine's frames at 1080p, shutter 180 degrees, against every pixel by itself at 128 instants, on a lettered sheet with hatching and hairlines at three distances (codes of 255: mean, 99.9th percentile, most):

| The camera | mean | 99.9 % | most | seen at true size |
|---|---|---|---|---|
| pans, eased, 3.5 units in 2 s | .05 to .06 | 1.3 to 3.1 | 8 | nothing |
| dollies slowly, eased, 3 units in 3 s | .13 to .14 | 6.7 to 8.3 | 48 | nothing |
| dollies and pans at once, near its fastest | .17 to .18 | 17 to 18 | 51 | ink that lies along the movement is a little too dark in places, only beside the exact picture |

Turns and bends, in a CPU model of the laying on a lettered card at 640 × 384, against the average of many exact instants:

| Movement during the open shutter | mean | 99.9 % | most |
|---|---|---|---|
| hand-held, 12 pixels, bent by half a pixel | 1.5 | 21 | 33 |
| pan of 45 pixels, bent sideways by .6 | 1.0 | 23 | 35 |
| turn of 6 degrees | 1.1 | 17 | 50 |
| close pass, 40 % nearer, 250 pixels | 3.3 | 49 | 63 |
| turn of 20 degrees | 5.5 | 65 | 94 |
| arc of 80 pixels, strongly bent | 9.3 | 76 | 103 |

Slow dollies and what lies along a movement miss the bar of 6 at the 99.9th percentile by a little, turns and arcs by much. The form that replaces it reads along each pixel's own path.

![A lettered card that turns by 20 degrees while the shutter is open: exact, as laid today, and the difference](../ledgers/c4-world-layers/turning-card.png)

**The composite** takes the picture in light as its backdrop: flat and fixed drawings lie on it by today's rule. The finish later comes between what is flat and what is fixed. Whether forms are fused is decided by time on an L4.

## What shows that it is right

| | |
|---|---|
| Camera's arithmetic | against direct projection in binary64, over random poses, rolls, frames, lenses, shifts and moments; the identity at the layout's camera to the bit; no jump on passing between world, flat and fixed; two layers at one distance keep their order through a turn |
| A scene without entries | frame keys, bytes and L4 time as before |
| Laying down | a CPU reference: exact cover convolved with the exact disc, added over 64 instants in light. Sharp and still: within 1 code. Elsewhere within 2 codes in the mean and 6 at the 99.9th percentile. Closed forms: a point 70 times white has its total light and its radius; a straight edge; a translucent layer |
| Motion, by eye and by numbers | a slow pan and push; a pan that eases in through 1 pixel a frame; a focus pull through sharp; a figure's feet on smeared ground while the camera speeds up. The contrast of neighbouring pixels moves by at most 5% where a copy or a size of cells changes, and no step is seen |
| Darks | a blurred lamp over near black, in the finished video: no bands |
| Determinism | a frame drawn alone in a new process has the bytes it has in a sequence; both backends within the registered tolerance |
| Time | on an L4 at 1080p and 4K, each node apart: the study's shot 3 as an engine scene, average and busiest frame, beside its picture. Estimated 5 ms, and 10 to 15 ms, at 1080p |

## Building order

1. **Package, evaluator, description, snapshot,** with the CPU reference that draws a description's world.
2. **`engine.world2d`** over sharp kept layers, then over the shutter.
3. **`engine.lens2d`.**
4. **The SDK's words** on `c3/core`: `at_distance`, `move_to_distance`, `travel`, `focus`, `aperture`, `fix_in_frame` after a play, `camera.project` of a drawing through `Seen`.
5. **`engine.layers2d`** (`render-research`), before the time is judged.
6. The unseen shot, drawn by the engine alone.

1 and 4 can go on together; 2 starts against descriptions written by hand.
