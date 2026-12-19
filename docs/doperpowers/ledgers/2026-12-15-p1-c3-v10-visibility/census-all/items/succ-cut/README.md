# V3's Succession cut: its owner cost over the 793 (M1 for V10 and V3, C3, 2026-12-17)

Measured (census mirror), own fps, from the own-fps M1b leaf records (`../m1bf/`; CE 0.20.1); no run. The predicate
is V3's final rule as V10 relayed it, from V3's grid commit 2d0a69212. Counts are distinct scenes [files], split
589 | 605 less 589 | rest of the 793. Nothing here is an admission rule of our own.

**The refused form.** A restoring remover (FadeOut, ShowPassingFlash, FadeTransform, FadeTransformPieces,
TransformMatchingShapes, or ChangeSpeed of one) sits under a Succession inside an outer group, and not all of these
hold:
- c1: at every level up to the play, the remover's branch is its container's last member;
- c2: each container is a one-member group, or exactly Succession or Circumscribe, with lag_ratio 1;
- c3: on Manim's clock only, each container's rate is linear or smooth by identity;
- c4: the outermost group is the play's only top-level animation, or the play's other top-level animations have
  fixed run times no longer than it.

**How the records decide it** (`succ_cut.py`). The leaf records hold each leaf's index path and its chain of opened
Manim groups (class, rate by name, lag_ratio), and each play's opened groups with their member counts. Groups the
records do not open are decided from CE 0.20.1's constructors:
- Circumscribe (a Succession; indication.py:643-665): one ShowPassingFlash by default; Create then FadeOut with
  fade_out; FadeIn then FadeOut with both; FadeIn then Uncreate with fade_in alone (no restoring remover). Its rate
  identity and lag_ratio are the leaf's own;
- Flash (an AnimationGroup of ShowPassingFlash, indication.py:171-271): never under a Succession inside an outer group;
- TransformMatchingShapes is itself a listed remover; none sits in the form. No ChangeSpeed and no author group
  subclass occurs.

An opened group's rate is recorded by name only, and a group's own run time is not recorded. Neither decides any
candidate: every candidate fails c1 or c2, and every outer group is its play's only top-level animation (c4 holds).

**The cost: 1 [1] | 0 [0] | 7 [8] on every column** (exact, manim, and a2, which falls back to exact), all decided,
none undecided (`succ-cut.md`, `succ-cut.jsonl`).
- **The 589: ap1-u5c01-rotational-kinematics S08b_TheAnswer, scenes.py:1183** (play 14): a LaggedStart (lag 0.5, 3
  members) of three default Circumscribes. c2 fails on all three branches, and c1 on the first two; c4 holds.
  **Unmeasured, likely main-wrong** (V3): main's frames are not compared here.
- The rest, 7 [8]: amc10-u2c03 S01_Hook (scenes.py:53), calcab-u4c04 S12_Rule (:1462), pilot-r1a-u6c03 S07_Statement
  (:1147) and S08_Chain (:1231, :1253), pilot-spec2-opus-u5c02 S06_ExtendedBody (:1138, a fade_out Circumscribe),
  precalc-unit-circle S02_Ratios (:257), each a LaggedStart of Circumscribes; and amc10-u5c02 S01_Hook [2]
  (repair/scenes.py:101), a LaggedStart (lag 0.45) of 2-member Successions ending in FadeOut.
- **Read with exact Succession only** (Circumscribe not counted as one): 0 | 0 | 1 [2], amc10-u5c02 S01_Hook alone.
