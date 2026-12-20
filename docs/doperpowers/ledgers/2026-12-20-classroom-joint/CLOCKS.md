# Two clocks, not a global shift

**Keep the existing preset.** If a centred schedule advances beyond
these private CPU tests, make it a distinct colour policy, not an edit
to [step_times](../../../../cpp/eval/src/scene.cpp#L2200). The
[isolated packet](EIGHT-QUALITY.md) shows why picking cannot follow
the first colour sample. There is also an opening dependency **even
for renders that never request IDs**.

## Where the separation matters

* The existing [snapshot contract](../../../../cpp/ir/schema/snapshot.fbs#L47)
  ties every non-vector field to opening. [Realization](../../../../cpp/eval/src/frame_snapshot.cpp#L12)
  takes the Tier-1 draw set, materials, lighting, card contents,
  exposure and the camera-relative origin from that instant. Shifting
  the whole array would shift those inputs too. Keep an opening
  evaluation for them, then realize exactly *n* equal-weight display
  poses using that same frame of reference. The opening is not an
  extra colour sample. With no Tier-1 content the held background and
  frame size come straight from the evaluator. That special case is
  what [the full-view comparison](HOLDOUT.md) exercises.
* For colour, apply one schedule to all time-varying layers. In the
  [moving-glint test](TIME-QUALITY.md), moving just one layer to
  midpoints left a large error. Use integer Flicks at
  `start + floor((2j+1) * frame_length / (2n))` with a wide product;
  retain the existing left-edge rule for old presets. The tests here
  use exact divisions. A fractional step or a one-sample exposure
  needs its own comparison before adoption.
* Separate **visible identity** from **colour equivalence**. Today
  [the renderer](../../../../cpp/render/frame/src/frame.cpp#L517)
  writes entities at colour step zero, and [collapse](../../../../cpp/ir/schema/snapshot.fbs#L9)
  keeps first-step IDs even though those IDs do not distinguish
  colours. A pick needs the opening geometry, camera, ordering and
  entity mapping. Neither a constant plate nor equal midpoint IDs
  proves the opening. A clear Screen label can still require the
  opening 3D ray. Cache a selection, if at all, against that opening
  state and mapping, not just the colour result with midpoint IDs.
* [Preset settings](../../../../cpp/ir/schema/preset.fbs#L16) feed
  the [render key](../../../../cpp/ir/src/keys.cpp#L76). Schedule
  affects output; it does not belong among non-semantic tuning
  fields. Keep colour caching by realized values, not by absolute
  time. Absolute tick lists and package identities in the study are
  audit evidence, not a proposed production cache partition.

A useful acceptance case before any migration is two frames with
identical display samples but different opening occluders, followed
by an entity-only renumbering. The colour may reuse; the first pick
must follow the changed occluder and the next must follow the new
mapping. Also change a held material between opening and the first
midpoint with the mesh fixed: the material must still be sampled
at opening. Neither a Screen-only holdout nor the fixed-light 3D
panel establishes that last property. No schema, preset, evaluator
or device change is part of this study.
