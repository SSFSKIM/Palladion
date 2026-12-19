# Boundary design: a traced plot held under its own play, and its partial trim there

**Status: parked (2026-12-16).** No scene in the owner's reference set reaches this form (the count below), and the lift is engine work below C3: a ClipEval memo that owns a source snapshot, a ParametricCurve draw path that resamples, and a provenance rule. C3's call is to build the fail-closed half now and park the lift. The SDK refuses a traced plot, or a surface drawn from a function, whose function reads something that changes while an animation of it plays, and names the plot of numbers to play instead (`FollowingFunctionRefused`, `MANIM_FORM_UNSUPPORTED`, in `Compiler._refuse_following_functions`; it lands with this page). Revisit when an owner scene reaches the form, or when C1 wants the snapshot mechanism for its own reasons. The design below is the lift as it stood after its architectural read.

**Purpose.** Manim's `Create(curve)` of `curve = always_redraw(lambda: ax.plot(lambda x: a.get_value() * x**2))`, played beside a move of `a`, suspends the redraw: the plot is revealed with `a` frozen at its value as the play starts, and the updater rebuilds it when the play ends. In Palladion the plot is a `ParametricCurve` whose function reads `a`; item 28 (#495) holds an expression path's points under such a play but not a traced plot's, so the plot follows while revealed. That is a visibly different frame that nothing names (#495's shipped-with "curve following under its own play"; probe at 6ed8e01ff: no geometry clip, the build and every frame pass). Holding it by #496's identity warp alone would freeze an adaptive sampling (faceting once the plot is enlarged) and still meet PLOT_TRIM_UNDER_WARP under a partial reveal. The form here instead freezes the function's state.

**Engine predicate (binding).** While an identity WarpClip (`ClipEval::warp_identity`) is in force on a `ParametricCurve` node, and the path that warp captured was that curve's own sampling, the node draws the curve sampled at the draw's own tolerance exponent, under the snapshot taken at the warp's capture. The snapshot holds the values of the curve's reads, the runtime inputs, and the curve's evaluation instant (time zero, with no reads, for a constant curve). The snapshot is owned by the clip's memo, not by the replaceable reuse slot (`p.last`), and an identity that captures a curve already held this way carries the same snapshot through. Its trim and dash are taken by the curve's parameter as for an unheld curve, so PLOT_TRIM_UNDER_WARP no longer fires here. The capture is *of the curve* when no warp was in force at the capture instant, or when the warp in force was an identity whose own capture was of the curve. Otherwise (the path came through a non-identity warp, or a held one) #496's pass-through of the captured path stands, and a partial Proportion trim on it stays refused.

**The bit-for-bit claim, pinned by an engine test** (cpp/eval/tests/curve_trim_test.cpp, `AHeldCurveIsTheUnheldCurveInItsCaptureState`). At every instant of the hold and at any exponent, the held node's geometry (verbs, points and parameters, with trim and dash) is bit-identical to an unwarped twin of the curve evaluated with its reads, inputs and instant set to the snapshot, at that exponent. At the capture exponent this is also #496's captured path. Companion cases:
- identity after a shear: the pass-through stands, and the refusal stays;
- identity after identity: the snapshot is carried;
- a constant curve;
- a time-only curve;
- a morph taken at a held, partly revealed instant (morph_bake.cpp).

**SDK half.** A freeze-planning predicate of its own (not `_follows`, which `Compiler.released`, `Compiler.warp` and the morph refusals consume) counts a `ParametricCurve` as followed geometry when its function's outputs read live state or a runtime input. `_moves_during` walks those outputs for such a node, not `node.points`. Nothing changes for a plot that is never suspended, or whose reads stand still through the play (no clip is added), and authored warps' release and the morph eligibility are untouched. With #496 the frame proof (`_frame_unproved`) and `PointsNotHeldWarning` are removed for every identity hold.

**CE rows it rests on, and what parity means.**
- Coverage `always-redraw` (general, C3) under AD7's suspension: frozen during the play, resumed at its end.
- `Create` (same, C3) on a plot is V7's progress mapping onto the parameter. CE cuts the selected Béziers, not the function, so geometric parity is V7's visual tolerance, not exact. Parity is therefore claimed as: the engine's frozen-input twin (exact, above); and the CE comparison of the scene above at frames 0, 6, 12 and 18 and after the play, within V7's tolerance.

**Owner count.**
- 94 of the owner's 4,334 reference files wrap a plot call in `always_redraw`.
- 19 of those reveal such a name with a Create-like play (`Create`, `Uncreate`, `Write`, `ShowPassingFlash`, `DrawBorderThenFill`, `ShowCreation`).
- None of the 19 reveals it in a `self.play` that also animates a tracker's value. Motion that reaches the plot through a time-driven updater is uncounted.
- The change is for the form's correctness, not for a counted scene.

**Stays refused or named.**
- A partial Proportion trim under any non-identity warp, or under an identity whose capture was not of the curve. The fix line keeps `VMobject().add_subpath(plot.points).match_style(plot)` for a numeric plot, and adds for a plot that follows a value: plot it at the value you want first (a numeric function), then warp and reveal that.
- Named limitations:
  - After a reveal whose rate does not end at 1, the trim stays partial, where CE's resumed updater rebuilds the plot whole.
  - A plot made off-screen before a tracker change is evaluated at the new value, where CE's not-yet-run updater shows the old one.

**Out of scope.** #496's stage 2 (displacement for non-identity warps); a surface following under its own play.

## Read

An adversarial read of the first draft (2026-12-16) returned **needs attention: 7 important findings and 1 nit**. The first draft cut the curve's captured sampling under an identity warp. Each finding changed this page as follows:

1. **Provenance.** That the last warp is an identity does not prove the path is the curve's own: an identity after a shear captures the shear's cubics (warp_test.cpp pins this on #496). The predicate now requires the captured path to trace back through identities alone to a sampling of the curve. Otherwise the pass-through stands and the refusal stays.
2. **Captured reads.** An identity's captured reads are those of its own expression, and `(x, y)` has none, so they cannot restore the curve's state. The clip's memo now owns a snapshot of the source evaluation, apart from the replaceable `p.last` slot. A later identity carries it through.
3. **Tolerance.** Freezing an adaptive sampling breaks the draw-time bound: a curve captured small and then enlarged shows facets, about 2 px at 1080p in the read's example. The page now freezes the function's state and resamples at each draw's exponent. The bit-identical claim is now against an unwarped twin in the capture state, at that exponent.
4. **`_follows`.** Widening `_follows` would change `Compiler.released`, `Compiler.warp` and the morph refusals. The hold now has a predicate of its own, and authored warps and morph eligibility are untouched.
5. **`_moves_during`.** This seeds `node.points`, but a ParametricCurve has `components`. Motion is now read from the curve's outputs, a Time-only curve included. The fail-closed refusal builds on this point.
6. **CE parity.** CE cuts the Béziers, not the function, so exact CE parity was a false claim. Exact equality is now claimed only against the engine's own twin. CE parity is claimed within V7's visual tolerance.
7. **Lifecycle.** A reveal whose rate does not end at 1 leaves the trim partial, while CE's resumed updater rebuilds the plot whole. This is now a named limitation, as is a plot made off-screen before a tracker change.

The nit: the remedy the page kept, `plot.points`, fails for a plot that follows a value. The fix now adds a numeric plot first.

C3 took the read's turn of the design to engine work, together with the owner count of zero scenes, as the reason to park the lift. The second read proposed for the rewritten page was not run.
