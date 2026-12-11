# The proposed data contract between the evaluator and the renderer (draft, lead's notes)

Prototype that realizes it: `spikes/framevalues/src/` (program.h's header says how). Everything below
reconstructs production's FrameSnapshot byte for byte on every frame of every scene measured.

## 1. Logical form (what the key is defined over)

Exactly today's flat FrameSnapshot, canonical by value (frame_snapshot.cpp's normalisations kept: a
resource goes out by hash only where its path operations are the identity at every shutter step;
draws that cannot show are left out; opacities clamped; stroke draws NonZero; miter limit only for
Miter; the sentinel camera; per-step vectors collapse to one entry exactly when bit-identical).
`FrameSnapshot` stays derivable from the description (reconstruct()) for every consumer that reads it.

## 2. Resident, per opened package and runtime-input values

- Paths: the package's PathData resources (by their package hash); static generated paths (a constant
  curve's sampling at the view's tolerance, a sampled curve, a constant ExprPath, each cut to the view
  where clipped) narrowed to float32 once, hashed by the same function as generated output
  (BLAKE3 over verbs and points).
- Draw slots: one per (node, fill|stroke) that can ever draw, in paint order at the resident ZIndex; a
  slot whose node has no varying step carries its whole record and leaf, made once.
- 3D: meshes and kernels by hash; Tier-1 and view sections whole when nothing in them varies.

## 3. Per frame

- Evaluation: per worker, one persistent EvaluatedScene per shutter step; the steps that vary since
  the worker's previous frame run again (all of `maybe` on a backward or first step). A frame in
  which no step ran is the previous frame's description.
- Records: a dynamic node's two records are made again only if one of its steps ran this frame; a
  record is {geometry ref (resource hash | generated output hash), transform f32x6, scene_map f32x6?,
  fill rule, stroke {width, join, cap, miter}?, colour f32x4 (alpha = fill or stroke opacity), opacity}.
  Entity ids travel beside the record, outside the key.
- The value block (what crosses to the GPU when a frame is not reused): for each dynamic slot drawn,
  slot id + the field groups its node can change (transform 24 B, scene map 24 B, paint 24 B,
  geometry ref 4 B or a 32 B hash on a resource swap); the resolved order (u32 per active draw) only
  when a ZIndex varies; 3D values (model 64 B/step, material, kernel params, camera steps).
- Generated geometry: records `{hash, verbs u8[], points f32x2[] local}`, uploaded once per distinct
  hash; looked up privately by generator inputs (M1: a geometry step's inputs; M2: a source's value
  identity plus the cut's inputs by bits), bounded, entries held by the frames that read them.
- Ordering: siblings by (ZIndex, then PaintRank once AD17 lands), stable by node order, NaN as 0,
  a node before its children; only the resolved order is in the description.

## 4. Key

leaf = BLAKE3(canonical record); overlay step hash = over the step's leaves in paint order;
steps collapse when their hashes are equal; view and Tier-1 hashed as today (canonical encoding);
frame key = H(view, Tier 1, overlay). Proposed sectioning: view (camera steps), 3D scene (draws,
lights, environment), one section per in-world card's content (plane-independent, so a moving card
with still content reuses its coverage), overlay per shutter step; C2's isolated groups, clips,
filters and blends later as their own sections. A reuse grouping (pages of leaves) is private.

## 5. Consumers (g1 section 6)

- Lint OFF_FRAME and the layout dump read EvaluatedScene; the worker's persistent scenes are
  EvaluatedScenes, so lint over every frame can ride the incremental evaluation; at listed frames,
  `SceneEvaluator::evaluate(t)` as today.
- Overlay to PDL (K4 exact reference), `pld-ir snapshot/keys`, the K4 closed-form fixtures and
  `pld-w3d`'s hand-built snapshots: the flat FrameSnapshot, reconstructed from the description (or
  hand-built and converted: every draw a resident record).
- The delegate's reuse and the frame cache: the frame key as above; `palladion keys` and C6's pins
  read keys only.
- Picking renders with the entity buffer: entity ids beside the records.
