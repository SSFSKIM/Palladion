# Layers in the world: how the engine holds and draws them

> **Parent:** [one camera for everything](2026-12-23-c4-one-camera-design.md), step 1 of its building order (`C4`, `M2`). The owner chose to build it on 2026-12-24 ("All four"). Status: **proposed**. Rests on [kept layers](2026-12-23-n5-kept-layers-design.md) (`render-research`, on `c12/n5-kept-layers` until it lands) and on root `I4`, "Layers in the world".

## In short

- The camera's arithmetic is done once, in the evaluator. The renderer never sees a camera, a distance or a focus: it gets a list of pictures from back to front, each with the map that lays it down at each shutter step, a width of blur, an opacity and a blend.
- A picture that holds still is `C12`'s kept layer, drawn once. One that changes is drawn by the same node for its frame alone. So there is one producer of layer pictures, and no second way to draw 2D.
- One new pass lays the pictures down as light. A second new node makes a blurred copy of a picture, which stays valid while the layer only moves.
- A frame without a layer in the world has the graph, the bytes and the time it has today.

## The package (binding once `C3` and the Phase 1 writer agree)

```
/// A node that has this is a layer of the world, with all under it. Without it a drawing is flat.
table WorldLayer {
  /// How far from the camera the layer is laid out, in units: finite, above 0. It alone sets the layer's scale.
  distance:double (id: 0);
  /// The moment whose camera it is laid out for.
  laid_out_at:TimeAnchor (id: 1);          // SceneStart unless stated
  /// The point of the layer, in the layout's coordinates, that a turn of the camera leaves in its place in the world.
  anchor:Vec2 (id: 2);
  /// Whether the shutter blurs it.
  shutter:bool (id: 3);
}
Node.world:WorldLayer                      // absent: flat
PropertyId.Distance                        // 1: how far it stands now; not stated: WorldLayer.distance
PropertyId.FocusDistance, .Aperture        // 1 each, of the Camera node, in units
PropertyId.Brightness                      // 1: multiplies the light of the node and its subtree, inherited as Opacity is; 1
```

- **The camera is the scene's `Camera` node,** whose pose, `VerticalFov` and clip planes exist, and the view group's transform on top of it, which is `camera.frame`. A package with a `WorldLayer` and no perspective `Camera` is refused. The SDK writes one for a 2D scene that uses distances: 20 units before the frame's plane, looking straight at it.
- **Focus is a number for the engine,** the distance ahead of the camera. The SDK writes a point or a drawing as an expression, as it does for `camera.project`.
- **`Aperture` is the diameter of the lens in units.** That is the same number as the page's "how large a far point becomes when the frame's plane is in focus", because the frame's plane is 20 away and seen at true size there.
- **Refused by name:** a `WorldLayer` inside another; on content that is not `Screen` and `DisplayReferred`, or not under the view group; under a clip, a mask, or anything else that makes one picture of several (`isolate`, a `LayerOpacity`, a blend); a blend of the layer itself other than `Normal`, `Plus` and `Multiply`; with 3D content in the scene, until step 2. The layer node itself may have a clip, a mask and a `LayerOpacity`.
- **What acts on the finished picture:** `Opacity`, `LayerOpacity` and `Brightness` on the layer's node, and `Opacity` and `Brightness` above it. There a brightness multiplies the light. What is inside the layer acts on its draws. So a layer that fades or flickers as a whole is still one kept picture.
- **`Brightness`** is how an author says that something is brighter than white (`brightness=70` on a flame). On a draw inside a layer it is a factor on the encoded, premultiplied colour, sRGB's curve taken at the brightness: exact for white, somewhat deeper in the darks, and one multiplication for a colour, a gradient and a picture alike (agreed with `C2-shapes-svg`, who builds it in the paints). A shadow takes none. Above 1 on a flat drawing it is refused by name.
- **Reads are unchanged:** what lies in a layer is measured in the layout's coordinates.
- **Shutter:** the SDK states it. By the owner's choice drawn figures stay sharp, so its default is true for a layer in which nothing moves by itself over the film, else false.

Left for later, each a field beside these: a second distance for a leaning layer; what a layer does when the camera turns, if it is not to face it.

## The arithmetic

`H` is the frame's height (8). At an instant the camera has a pose `P` and an angle `fov`; the view group's transform is `frame(x) = R(θ)·m·x + e`.

- `K = (H/2) / tan(fov/2)`: units of the frame for a unit of the world at distance 1. 20 for the SDK's camera.
- The frame's zoom and shift move the eye in the pose's axes: across by `c = −R(θ)⁻¹·e / m`, and ahead by `f = 20·(1 − 1/m)`, the frame's plane being 20 ahead of the pose.
- A point at `(X, Y)` across and `D` ahead of the pose is seen at `R(θ)·K·((X, Y) − c) / (D − f)`.
- **Laid out** at the moment `t₀` with distance `d₀`: the layout's point `x` is seen at `frame₀(x)`, so it stands at `(X, Y) = c₀ + R(θ₀)⁻¹·frame₀(x)·d₀/K₀`, `D = f₀ + d₀`, in the axes of `P₀`. With `Distance = d` only `D` changes, to `f₀ + d`: the thing keeps its true size and its place across.
- **Seen now:** where the pose has only moved, the same formulas give a map `s·x + b`. Where it has turned, the anchor's place in the world is taken through the new pose, the layer faces the camera there, and its size is by the anchor's distance ahead.
- **Blur:** a disc on the screen of diameter `A·K·|z − s| / (z·s)`, `z` the layer's distance ahead of the eye, `s` the focus.
- **Near the lens** the opacity falls from 1 to 0 as `z` goes from 1 to 0.5, and nothing nearer is drawn.
- **Order:** by `z`, the farther first; at one `z` by paint order.

So the picture under the layout's own camera has the layout's map exactly, and depth changes nothing (rule 1). That is computed as an identity and not as a rounding: where the map equals `frame₀` in the formulas, it is `frame₀`.

*Advisory:* the map takes the place of the step's `OverlayHeader`: the draws of a layer are `InView`, and its stroke scale is the header's times the map's size over the layout's.

## The frame's description

```
struct SeenLayer {
  shared_ptr<const OverlayStep> content;    // its draws in view, their groups; no header, no base
  vector<OverlayHeader> seen;               // layout → frame, per shutter step; one where they are equal or it isn't shuttered
  float blur;                               // the disc's diameter in units of the frame, in the middle of the shutter; 0: sharp
  float opacity, brightness; BlendMode blend;   // of the picture; its content is evaluated with both at 1
};
FrameDescription.world: vector<SeenLayer>    // back to front; hashed; empty for every scene of today
```

- The content is taken at the frame's own instant, as flat 2D is. So nothing that a figure does by itself is ever smeared; only its layer's way through the frame is, if it is shuttered.
- The rule of kept layers (`scene/src/layers.h`) runs over a content as over any step, with the layer's node as the space that moves.
- The snapshot has the same section, so that the bridge and the full evaluation stay the oracle.

## The graph

```
engine.layer2d   (content, cells, part)                    kept: C12's, unchanged
engine.lens2d    (content, cells, part, blur)              ← the layer's parts; light, premultiplied, at blur/8 to blur/4 a cell
engine.world2d   (the maps, blurs, opacities, blends)      ← both, as lists; the picture in light, opaque
engine.composite                                           ← world2d on a port of its own, in the background's place
```

**A changing layer** goes through `engine.layer2d` too, as a content made for its frame: its draws' transforms are composed with the exact map to the frame's pixels, its cells are those pixels, and a field in the layer's name keeps them as half floats, as the overlay does. It is read cell for pixel. So it costs what drawing it flat costs, reaches past the frame's edge as far as blur and shutter need, and a scene at rest shows each layer exactly as drawn. `render-research` builds the exact form, and after it several contents in one run, since a run for each costs twice as much for 14 layers at 4K.

**`engine.lens2d`** reads the picture's cells, turns them into light, averages them down and gathers over a disc whose edge is weighted by how much of a cell it covers. The averaging happens in light and from cells near a pixel's size: dark and bright detail averaged as encoded values would come out too dark. The width goes in steps of `2^(1/4)` in the layer's own units, and `world2d` mixes the two steps around the wanted one, so a camera move or a focus pull makes a new copy only every few frames.

**`engine.world2d`** works by tiles of 16 × 16 pixels from the front, as `coverage2d_stack.slang` does, and stops where a layer covers all of a tile or pixel. For each layer it takes one of three reads: a sharp picture (`layerIn`), a blurred copy (smooth between cells), or either over the shutter. Then `out += left · light`, `left *= 1 − alpha`. `Plus` adds and covers nothing; `Multiply` multiplies `left` by channel. The background is what is behind all.

**Over the shutter** a layer is read at as many instants as it moves pixels in the tile, at most 32, evenly between the maps of the shutter's steps, and the reads are averaged as light. Past two pixels of movement each read may be one coarse sample along the way, since the average hides what the filter would add. Lens and shutter may be taken in either order, since the disc is one size for the layer.

**Light above white.** Cells hold encoded values on sRGB's curve carried on above 1 (agreed with `render-research`). Nothing in a world layer stops at white.

**The composite** takes the picture in light as its backdrop: flat drawings lie on it by today's rule. A frame whose flat part is empty needs no composite of its own; whether the forms are fused is decided by time on an L4.

## What shows that it is right

| | |
|---|---|
| Camera's arithmetic | against a direct projection of points in binary64, over random poses, frames and lenses; the identity at the layout's camera to the bit |
| A scene without `WorldLayer` | packages, frame keys, bytes and L4 time as before |
| Laying down | a CPU reference that decodes, adds samples over a 256-point lens and 64 instants from exact coverage: within 1 code for what stands still and is sharp, within 2 codes of 255 in the mean and 6 at the 99.9th percentile elsewhere (the filter of a kept picture alone is 0.07 in the mean) |
| Motion | a slow pan and a slow push: the contrast between neighbouring pixels stays within 3% over the clip; no step where a blurred copy or a size of cells changes |
| Both backends | within the registered tolerance; kept and freshly made the same bytes |
| Time | on an L4 at 1080p and 4K, each node apart: the study's shot 3 as an engine scene, average and busiest frame, beside its picture. Estimated 5 ms and 10 to 15 ms at 1080p |

## Building order

1. **Package, evaluator, description, snapshot,** with the CPU reference that draws a description's world. Needs the record's shape.
2. **`engine.world2d`** over sharp kept layers, then over the shutter. Needs kept layers.
3. **`engine.lens2d`.**
4. **The SDK's words:** `at_distance`, `move_to_distance`, `travel`, `focus`, `aperture`.
5. The unseen shot, drawn by the engine alone.

1 and 4 can go on together; 2 starts against descriptions written by hand.

## Open

Whether several small changing figures need more than one run a frame: by time, in step 2.
