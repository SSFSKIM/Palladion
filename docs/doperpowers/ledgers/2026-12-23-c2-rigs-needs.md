# What a film-level character needs from the core (2026-12-23)

Found by `C2`'s rigs before anything of theirs was built, on the owner's word that day: "report any dependency, and avoid building from imperfact base". Measured on the closed forty-seventh (d69579b24) on palladion-cpu, whose load was 20 to 37 of 64 cores, so the times are good to a factor and not to a few percent. The probes are in `perf/tools/rigs/` on `c2/rigs`.

## Ready: the engine that evaluates a scene

Joints, inverse kinematics, limbs that bend without creasing and springs were written with what the core has, expressions and step clips, and no new engine code.

| At 60 frames a second | Script | Build | Description of a frame |
|---|---|---|---|
| One character: 40 joints, 200 rigid parts, 40 bent parts of 121 points, 30 springs | 0.2 s | 0.1 s | 0.29 ms |
| Four of them | 1.2 s | 0.4 s | 1.4 ms |
| One without bent parts, for two minutes | 0.05 s | 0.16 s | 0.10 ms |
| Frame-by-frame drawing at 24 a second: 240 drawings of 40 shapes | 0.9 s | 0.2 s | 0.07 ms |

So the two engine members I had proposed for limbs, a bend on `Node` and a stroke whose width varies, are **withdrawn**: a limb comes out as a filled path of expressions. (The *drawn line* is another matter, need 6; and so is a whole *drawing*, need 11, which came up later that day.) Not measured: what drawing such a frame costs the GPU.

## Not ready: needed before rigs are built on it

`C3`'s design of the core (`docs/doperpowers/specs/2026-12-23-c3-core-design.md`, on `main` the same day) meets 1 and 2 in its first two steps, for every object. Asked of those steps besides: values that a layer owns, so that a copied character has joints of its own; an outline, and whether a thing is there, that follow values on any object after it was made. Need 10 is its rule 7: any layer, nested, a list of holds, and stated in the package.

| Need | Today | Whose | Until then |
|---|---|---|---|
| **1. A part keeps a turn, a place and a size of its own that follow values.** An upper arm turns about a shoulder that moves | The core's nodes do it. The SDK's objects refuse: `rotate by an expression ... makes the points vary` | `C3`; for imported parts `C2-shapes-svg`, whose parts have nodes of their own | Rigs wait. Going round the SDK's objects to the core's nodes would make rig parts that don't answer as other objects do |
| **2. Depth that changes during a shot.** An arm passes from behind the body to in front of it, inside one character | A `z_index` that follows a value is accepted (its picture was not checked). `.animate.set_z_index` is refused, and entering or leaving changes the order | `C3`, whose design of what lies in front comes on 2026-12-24 | Rigs take that rule and add none |
| **3. Layers and clips in the SDK.** Shade cut to an arm; a character that fades as one | In the engine from schema 42; its authoring is being built | `C2-shapes-svg` | Light on form waits |
| **4. Gradients that bend with a part** | No gradient in the SDK on this tree | `C2-shapes-svg`; its ends take values, so a rig can carry them | – |

## Missing

`light-transport` offers to take 5 and 6 after its blurs (2026-12-23); `palladion-architecture-design` places them.

| Need | Why | Today |
|---|---|---|
| **5. A picture that bends.** The owner: "Both, on one rig" | Painted layers on the same bones as vector parts | An image as paint is placed by one affine map and can't bend. It needs a paint read through a mesh, in the 2D function and in the package: one draw whose paint holds a mesh of 300 to 550 triangles for an arm (`perf/tools/rigs/mesh_count.py`), its corners values, the part's edge still a vector path |
| **6. A line with texture along it** | The living hand-drawn line | The renderer turns a stroke into a filled outline first, which can carry neither a brush nor a tapered end. It needs a stroke that stays one: a width along it, and a paint that knows its place along it and across it |
| **9. The place on the undrawn body.** Paper grain, brush marks and patterns that stick to a bending arm | Texture that sticks is what separates a painted film from a filter over a video (`cinematic-2d`'s research, its first decision) | A paint knows its place through one affine map of the draw. A bent part's points have lost where they were at rest. 5 gives it for pictures; every other paint needs it too |
| **10. A clock for each part.** A face on ones, the body on twos, a pose held for three frames | Drawing rate belongs to a part and a moment (the same research, on Spider-Verse) | A rig can hold its own values, with nothing new. But kept pictures and motion blur must know the held moment too, which no design says yet |
| **7. A blur of something that bends** | Soft shade on a moving arm | Blurred again on every frame. Right, but its cost in a frame full of characters is not known |
| **8. A held drawing under motion blur** | Motion on twos with a moving camera | The package can hold a value for a whole frame (`SampleMode.Hold`); the core's `step` doesn't offer it. Small |

### 11. A drawing bent by marks (added the same evening; the first engine change rigs do need)

`cinematic-2d` finished its shots, and what makes them film is drawings: made by an image model, cut or traced into shapes, bent for a short way, and exchanged for the next drawing on the fastest frame. Its scholar's body and head are bent by 22 and 40 named marks, and its splash is drawn keys that code bends; three splashes made of code alone looked like plants.

Such a bend is linear in the marks: each point is a fixed weighted sum of their places. So are a cage, a lattice, a mix of drawings that pair up, and corrections at a pose. Written point by point as expressions (30 marks, `perf/tools/rigs/marks_cost.py`, palladion-cpu, the closed forty-seventh):

| Points | Script | Wire | Build | Description of a frame | The same product in numpy |
|---|---|---|---|---|---|
| 1,000 | 1.9 s | 3.1 s, 5 MB | 0.2 s | 0.57 ms | 0.008 ms |
| 4,000 | 8.1 s | 12.1 s, 22 MB | 1.0 s | 2.0 ms | 0.035 ms |

A traced drawing has thousands of points and the storm 32,000. So the package needs a path whose points are **a constant matrix (a resource) times values that change**. The corners of need 5's mesh are the same product. One native member serves marks, cages, mixed drawings, corrections and painted meshes.

## What the research changed

*Klaus* was "all hand-drawn frame by frame" (its director), and *Wolfwalkers* used rigs for crowds and props. A rig that only moves parts smoothly is what reads as a puppet. So a rig here makes one drawing for each exposure: its outline may be replaced by a drawn one at any moment, and corrections drawn at a pose stay on top when the motion is changed. The table above shows the core can carry a character drawn anew every other frame. Who makes such drawings (an agent in code, an image model whose pictures become shapes) is open, and belongs with `cinematic-2d`'s study.

## Order

1. Now, without the core: the arithmetic and its checks, and test clips for the owner.
2. When 1 and 2 stand: `P.Rig`, poses, limbs, `reach`, walks, springs, in Python alone.
3. When 3 and 4 stand: light on form, imported characters.
4. 5 and 6 need an owner and a design in the renderer; painted characters wait for 5.

**Moved up on the evening's finding:** need 11, need 5 and tracing (`C2-shapes-svg`) come before procedural limbs, since the drawings are what a viewer misses most.
