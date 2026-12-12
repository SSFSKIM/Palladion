# The decisive pass: V5's request to V10 (copy to C3), revision 2

Revision 2 rewrites fields 2, 3 and 6 after the architectural re-read. Revision 1 is kept as `decisive-fields.v1.md`. Fields 1, 4 and 5 and the scene list stand; field 3 becomes the old fields 2 and 3 merged.

**Purpose.** Section (g) of the bake amendment (V5's `plan-text.md`, revision 5) decides between X and Y at M2. The rule: X if X's refusals, under the narrowed split rule, fall in fewer than about 5% of the scenes with a bake; Y otherwise. The steps record bounds X's refusals only from above, at 233 of the core's 431. This pass records the facts that decide each case.

**Raw facts, not classes.** V10 records raw facts of the pinned release's run. V5 maps them to SDK properties and to X's refusals in post-processing, with a table that lands beside the result. That keeps the SDK out of V10's instrument.

**Exact or named.** A field V10 cannot record exactly is named as such in the output, not approximated.

**Population.** `decisive-scenes.json` (beside this file). It holds every scene of the steps population that ran without raising and in which the steps record holds a baked updater:
- one that V5's `untraceable.json` names (`qualname@line`) and the run met;
- or a step V5 does not name.

Counts: core 557 scenes and 893 baked updaters; sample 294 and 477; control 1 and 1. Each row lists its `baked` keys, and `unnamed_steps` separately.

**Per baked updater `U`** (by key), in each scene:

1. `windows`: the frames at which `U` is called at least once, grouped into maximal runs of consecutive frames, as `[first, last]` inclusive.
   - `suspended_frames`, separately: the frames at which `U` is in its mobject's updater list but is not called, because a play suspends it.
   - The frame index is the renderer's frame, as in the steps pass.
2. `verbs`: for each call, the `Mobject` methods `U` called, directly or through a helper, as (object id, method name, frame, dt). Record the outermost call per object, not the nested ones a method makes.
   - Also record attribute writes that bypass a method (`m.points[...] = ...`), as (object id, `points` assignment).
   - `writes`: per call and object, whether the call changed that object's data. That is the steps pass's own write test, kept per call.
3. `shared`: one entry for each animation instance `A` that changes a Manim attribute of an object `O` which `U` also writes, at any frame.
   - **The animation:**
     - `play` (its index), `class`, and the kwargs `shift`, `scale`, `target_position`, `rate_func` name and `run_time`;
     - for `_MethodAnimation`, the method chain's names and the types of its arguments;
     - for a group, the member that touches `O`, recorded as above.
   - **Its target:** `anim_mobject`, the id of `A`'s own mobject, and `descendant`, which is true when `O` is a strict descendant of it. An animation of a parent shows in Manim as a write of the child's points.
   - **Its frames and timing:**
     - `frames`: `[a0, a1]`, the frames at which `A` interpolates.
     - `timing`, against `U`'s windows and suspended frames: `within` (inside one window, or over suspended frames between two calls of one window), `between` (in a gap between two windows), `before` (wholly before the first window) or `after` (wholly after the last).
     - `writes_during`: the number of `U`'s calls in `[a0, a1]` that write `O`. That is the case where the step runs beside the animation.
   - **`after_gap`:** the frames from `a1 + 1` up to `U`'s first call after `a1` that writes `O`. For each frame, record whether `U` was called, the dt of each call, and whether that call wrote `O`. Frames at which `U` was suspended or detached count as not called.
   - **`overwrite`**, at the probe call, which is `U`'s first call after `a1` that writes `O`. This is the one counterfactual field.
     - *Method:* snapshot the scene and `U`'s kept state just before the probe call, then replay the call once as is (i), and once per perturbation below (ii).
     - *Perturbations, each applied to `O` alone, one at a time:*
       - translation x, y and z separately, by `O.shift(1e-3 * axis)`;
       - scale, by `O.scale(1 + 1e-3)` about its centre;
       - angle, by `O.rotate(1e-3)` about its centre;
       - fill colour and stroke colour, one unit in each RGB channel, on `O`'s whole family;
       - fill opacity and stroke opacity, `+1e-3`, clamped.
     - *Outcome, per perturbation:* compare `O` after (ii) with `O` after (i), in the perturbed quantity only. Translation is read as the centre component, scale as the width, angle as the direction of the first segment, and colour and opacity as the first family member's.
       - `overwrite`: they are equal, so the call set the quantity outright.
       - `carry`: (ii) differs from (i) by the perturbation itself, to 1e-12 relative. Either the call advanced the quantity from its old value or left it alone; `verbs` tells which.
       - `other`: any other difference, with the value recorded. An example is a reflection that depends on the old position.
     - *Hand-known toys V10 can check this against:*
       - an outright `m.move_to(pos)`: x, y and z `overwrite`; scale, angle, colour and opacity `carry`, since it leaves them alone;
       - a relative `m.shift(v * dt)`: x, y and z `carry`;
       - `m.set_x(f(t))`: x `overwrite`, y and z `carry`;
       - an outright `m.set_color(c)`: fill and stroke colour `overwrite`;
       - `m.rotate(w * dt)`: angle `carry`.
     - If the snapshot cannot be taken for a scene, record `overwrite: "not recorded"` with the reason.

   V5's reading, for the record: X builds a shared entry only where two things hold. First, every component of the SDK property `A` writes is `overwrite` at the probe call. Second, `after_gap` holds only the boundary's dt = 0 calls; a frame where `U` is not called, or a call with dt > 0 that does not write `O`, fails it. Otherwise X refuses. This is the narrowed rule's exact condition, and the count is of it.
4. `follows_bake`, for each other updater `W` whose write `U` reads (the steps record's `writers` relation), while `U` is attached: whether `W` reads, at those frames, any object a baked updater writes.
   - Record `W`'s key, whether `W` is baked, and the objects concerned.
5. `family_change`: for each call, whether the drawn family changes across it. The drawn family is the set of ids in the family of every object in `scene.mobjects`.
   - Record the number of calls where it changes, and the peak number of objects present in the drawn family after a call that were not present before `U`'s first call.
   - Also record whether `U`'s own mobject's family changes size.
   - This replaces the add-or-remove flag, which a throwaway built for a `become` sets.
6. `boxes`: each call in which `U` reads a box-derived value of an object `C`, families of one object included. Record (`C` id, method, frame).
   - The methods are `get_center`, `get_left`, `get_right`, `get_top`, `get_bottom`, `get_corner`, `get_edge_center`, `get_critical_point`, `get_x`, `get_y`, `get_z`, `width`, `height`, `length_over_dim`, `get_boundary_point`, and `next_to`, `align_to` or `move_to` with `C` as the reference.
   - At that frame, also record three sets of ids:
     - in `C`'s family, those written by any baked updater of the scene;
     - in `C`'s family, those an animation interpolates;
     - `C`'s ancestors that an animation interpolates. Manim has no world transform, so this is how a box read over an animated parent shows.
   - *Toys V10 can check this against:*
     - a step reading the centre of a dot it moves itself, with no animation on it or its parents: first set {dot}, the other two empty;
     - the same, with the parent group under `.animate.shift`: third set {group}.

**Output.** One JSON line per baked updater, beside the steps record, and the population counts as the steps summary gives them.

**Pilot.** Run the pilot on the MacBook first, under the load guard. Suggested pilot scenes:
- `ap2-u9c03-first-law-pv-diagrams` `S02_InternalEnergy` (`Gas._step` with `Indicate` on members);
- `apchem-u3c03-ideal-gas-kmt-real-gases` `S01_Hook` (`GasSim._step` with `s.mobs.animate.set_opacity`);
- `apchem-u3c03-ideal-gas-kmt-real-gases` `S11_DaltonPartialPressures`;
- `ap1-u6c01-rotational-energy-rolling` `S03_WorkByTorque` (`lazy_redraw` with `become`).

The host run follows V10's ordered pass and needs main's word, through C3.
