# Solid figures: a rig that is evaluated, and words that move it

The design of `PC`'s first slice. Written 2026-12-25 by `PC-characters-3d`. For reading by `Palladion-advisor`, `palladion-architecture-design` (record and phases), `C2-rigs` (words), `C5-3d-content` (where a skin writes its points). Status: **draft for reading; the evaluator and the comparison with Blender are being built meanwhile, since every road needs them.**

## What it is for

An author writes "she hears it, looks up, and begins to smile", and a solid figure does it, in close-up, at the level of a film. In the study of 2026-12-24 an agent reached that level with an artist's rig in Blender: some 40 controls of its own naming, 45 minutes of learning the rig, a table of keys, and a mesh for each frame carried over. This page is what makes the same thing a script of ours, with a guide instead of the 45 minutes.

What must be true:

- **An author speaks of the figure, never of its bones.** The words are [the drawn figure's](2026-12-23-c2-rigs-authoring.md#the-same-words-for-a-solid-figure): `P.Act`, poses, expressions, `look_at`, `blink`, `reach`, `alive`.
- **An edit is a line.** The package carries the rig and what its controls do over time, not the points that come out.
- **An artist's rig moves as it does where it was made,** closer than a viewer can see in the closest shot.
- **Any frame alone,** at any moment, also between two frames.
- **Nothing assumes two legs or a face.** A rig is bones, steps and controls; "right hand" is a name that a figure's card gives.

## What the film rig is

Measured on Rain (Blender Studio, version 4; its `.blend` read by script in 5 s, `tools/figures/`):

| | |
|---|---|
| Bones | 2,166, of which 392 bend skin; 303 of those are curved ones of 2 to 16 pieces |
| What a shot uses | 57 controls moved in the study's shot; since the pelvis is one of them, 2,030 bones and all 2,349 constraints that matter move with it. So nothing is saved by cutting a rig down to a shot, and the whole is evaluated |
| Constraints that are on | 2,465 of thirteen kinds: action 457, copy rotation 453, armature 410, damped track 361, stretch to 335, copy location 278, transformation 72, and copy transforms, copy scale, three limits and four two-bone IK with poles |
| Drivers | 771, of which 762 are short formulas (89 different shapes: a product, a clamp, a power, a comparison) over a control's channel or a custom property; 205 drive shape keys, 134 a constraint's influence, 278 a curved bone's ends. None needs Python |
| Actions that a constraint plays by a control | 19, of 36 to 238 curves each: this is where the artist's face is. Moving the lip corner plays the sculpted way of thirty bones |
| Skin | linear blending (dual quaternions on the shoes alone); then on the head a lattice of 2 x 2 x 3 with five hooks, a corrective smooth of 1 to 4 rounds on head, scarf, top and jeans, Catmull-Clark twice; 139 shape keys on eleven meshes |

So a film rig is not exotic. It is some 5,000 small, known steps in a fixed order, and thirteen kinds of them make this one.

## The record

**One native record, evaluated when the frame is described.** Not nodes of the scene: 2,166 of them would each carry an id, a transform and a place in the paint order that nobody reads. And not formulas of ours all through: 5,000 matrix steps are half a million scalar operations. The record's *inputs* are formulas of ours, and so are its drivers.

```
/// A figure's bones and what moves them. A definition, as a Table is: it draws nothing.
table Rig {
  program:ResourceRef (id: 0);     // RigProgram, by hash: the same for every scene with this figure
  inputs:[RigInput] (id: 1);       // what this scene says; every other control is at rest
}
table RigInput { control:uint (id: 0); value:ExprRef (id: 1); }

/// A fourth source of a Surface: a mesh that a rig bends.
table SkinnedMesh {
  mesh:ResourceRef (id: 0);        // faces, u and v, colours, as a SampledMesh's constant part
  skin:ResourceRef (id: 1);        // the places at rest, weights, shape keys, and the stages below
  rig:uint (id: 2);                // the Rig node
}
// ReadChannel Bone: component c of the place of bone b in the rig's space (a prop in her hand, a camera at her eyes)
```

`RigProgram` is a list of steps over two arrays, places (a matrix each) and numbers:

| Step | |
|---|---|
| a bone from its parent and its own turn, place and size | with the ways of inheriting that a rig may ask for |
| a constraint | one of the kinds above, each with its numbers, spaces and influence |
| an action | a set of curves, played by a number, added to a bone's own channels |
| a curved bone | its pieces, from its ends and their handles |
| a two-bone solve, a turn toward a point | also what we add to a plain skeleton, which has no controls of its own |
| a channel of a bone read as a number, and a formula over numbers | the drivers, as `ExprIR` |

The order is settled at import, by what each step reads, step by step and not bone by bone, since fourteen of Rain's bones read a channel of their own through a driver. A real circle is refused by name.

**The stages of a skin,** in the order that a mesh names: shape keys (the ones with weight alone are touched), linear or dual-quaternion blending over the pieces of curved bones too (where a point lies along a curved bone is constant, so pieces are plain joints by then), a lattice, a corrective smooth, a thickness, subdivision by a table of weights made at import. Each reads points and writes points. A stage whose drivers stand at rest is skipped.

**What comes out are [posed points](2026-12-25-shapes-by-samples.md#the-meeting-point-posed-points),** and nothing after that knows of a rig. The speed is found by doing the whole a second time, with the inputs moved on by their own rate of change over half a shutter: right for every stage, and 0 where a pose is held or on twos. A frame's key names the program, the skin and the inputs with their rates, by value.

**Where:** steps on the processor, in doubles, in one pass over the list (goal: under 1 ms for Rain; unmeasured); stages on the card, once a frame, in the graph's node that writes posed points.

## From an artist's file to the record

- **From Blender:** a script that runs inside Blender once and writes a *figure file*: program, skins, materials' pictures, controls. Neither building nor drawing needs Blender. A constraint, driver or modifier outside the list is named with the bones it reaches, and the import stops unless told to go on without it. The list grows by what the next rig asks for.
- **From glTF and VRM:** the same record with few steps: bones, skin, shape keys. Such a skeleton has no controls, so the import adds ours (two-bone solves for arms and legs, a chain toward a point for back, neck, head and eyes). VRM says which bone is which hand, names its expressions and says how its eyes look; its constraints are three of our kinds.
- **The card.** A figure file has a card beside it, a short text that a person or an agent writes once per figure and that every author after them needn't know: which controls are "right hand", "head", "eyes"; which way is forward, up and aside for each; what stands for each face control below; its places ("mouth", "right hip"); limits. An import drafts it (VRM fully, a rig by the names of common rig makers), and the sheet of controls shows where the draft is wrong.

## The words, and what lies under them

Four layers, each of which an author can speak to, each defined by the one below:

1. **Expressions and features,** the drawn face's own names: `{"happy": .6}`, `{"brows": "afraid", "eyes": {"wide": .5}, "mouth": {"smile": .7}}`. An expression is the same pose of features for both kinds of figure; one table.
2. **A feature's shapes** (`wide`, `smile`, `glad`, `low`, `press`, ...) are for a solid face poses of layer 3, one table for all solid faces, and a figure's card may give its own.
3. **Face controls:** the 52 names that ARKit gave and that captures, VRM characters and speech tools share, and beside them what they lack: a lid that turns, a lip that rolls by its side, the ring round the eye, the tongue. A face with these shapes needs no card for its face. A face with fewer says so: "this figure has no `sneer`".
4. **The figure's own controls,** by the artist's names, documented by pictures: `girl.control("ACT-Lips_Corner.L").shift(...)`. For the last correction, which film always needs.

`girl` is a `Posed` as a drawn figure is, so its controls are `ValueTracker`s, `P.Act`, `P.mix`, `|`, `.mirrored()`, `.only()`, words of the narration as moments and `animate` hold without new code. New for both kinds, to be settled with `C2-rigs` and `C3-Manim-Advisor`:

- **`look_at(thing, head=.8)` as people do it:** the eyes go in two or three frames, a lid with them, the head sets out later and arrives later while the eyes turn back into it, a blink on a large turn. Of time alone, so it is worked out at any frame. For drawn heads the eyes are there at once and the head follows; the same word with more behind it.
- **An act may lead or trail by part:** `P.Act(girl, {...}, overlap={"eyes": -.1, "brows": .12, "mouth": .3})`. `overlap` has joints now; it gets features. That was half of what made the study's girl alive: brows 3 to 5 frames after the eyes, the mouth after the breath.
- **`alive`** for a solid one: breath in chest and collarbones, small moves of the eyes, blinks, a held head that isn't still. Of time and a seed.
- **Where a limb points,** in the body's own directions, as the words' page has it.

```python
girl = P.Figure("rain")
girl.sheet()                                               # a picture of every word she knows, made in seconds
scene.play(P.Act(girl, {0: BENT_OVER_IT,
                        1.6: {"brows": {"sad": .6}},
                        4.4: girl.look_at(clock, head=.3) | {"brows": "up", "eyes": {"wide": .5}, "mouth": {"oh": .2}},
                        6.5: {"mouth": {"smile": .8}, "eyes": {"smile": .4}, "head": {"tilt": 12*P.DEGREES}}}))
```

"She looks up earlier, and smiles less" is `4.4` to `3.8` and `.8` to `.5`.

**What an author sees:** `sheet()`, each word she knows as one picture; `strip(start, stop, every=)`, consecutive frames of the face as the camera has it and larger, since numbers read as fright and only a run of frames shows timing. Made with plain light, first picture under two seconds (goal), without the scene.

## The first slice, and how it is judged

1. **Points against Blender.** Every bone and every point of the head, eyes, lashes, brows, body, top and scarf, over the study's 217 frames, and each control at both its ends. Bar: the largest error under a tenth of a pixel in the shot's closest frame, which is about .03 mm on the face; elsewhere under .2 mm. A viewer can't see ten times that; the bar is set where an error of method shows and rounding doesn't.
2. **The study's shot again,** eight seconds, by the words above, drawn by the engine beside the study's own frames.
3. **A new author** (an agent that has our guide and nothing else) makes another eight seconds with her in under an hour by the clock, waiting for machines not counted. Judged on consecutive frames by somebody who didn't build this, then by the owner. Then the two edits, each a line.
4. **A second figure of another kind** (a free VRM character) does scene 2's script with the card that the import drafted, so that the words aren't Rain's.

## In steps

| | What | Needs |
|---|---|---|
| 1 | The script in Blender; the evaluator in numpy, all frames at once; bones, then points, against Blender | nobody |
| 2 | Card, face controls, shapes, look, blink; sheet and strip; the shot again. Drawn through `P.Mesh(points, faces, fps=)`, worked out in the builder: the road until 3 stands, for this shot only | `C5`'s step 1 of shapes by samples; `C2`'s `rig/` module |
| 3 | The record in the package; the steps in C++, held against 1; the stages on the card, writing posed points | schema (steward), `gpu-driven-rendering`: the node that writes posed points |
| 4 | glTF and VRM into the same record | 3; `C5`'s import of files |
| 5 | Guide, the new author, the second figure | 2 to 4 |

The numpy evaluator stays as the oracle, as the full path stays beside the frame program, and answers what a script asks while it is written ("where is her hand at 3 s").

**After the slice:** walking and hands that hold; cloth and hair by `P3-simulation` over her posed points; lines spoken; creatures (whose cards name wings and tails, and whose steps are the same); correctives learnt from an artist's poses.

## What I need from others

- **`palladion-architecture-design`:** the two tables and the read channel above, as a direction now, by fields when step 3 starts.
- **`C5-3d-content`:** that `SkinnedMesh` and `SampledMesh` share one constant part (faces, corners apart, each point's list of faces for its normal), and when step 1 can be tried on a branch.
- **`gpu-driven-rendering`:** where a compute stage of ours writes `posed.points.v1`, and whether a cage's refined points come in at their node or ours.
- **`C2-rigs`:** `Posed`, `Controls`, `Act` as the base for both; features in `overlap`; that `EXPRESSIONS` moves to where both read it.

## Open

- Whether subdivision is by a fixed table (twice, as the artist set it) or by size on the screen. The table first; the stage can be replaced.
- Where figure files are kept (Rain's `.blend` is 67 MB, what we need of it some 10): with the other example models, by hash.
- Whether small drawn rigs ever become the same record. Not needed: 40 joints as formulas cost .29 ms a frame.
