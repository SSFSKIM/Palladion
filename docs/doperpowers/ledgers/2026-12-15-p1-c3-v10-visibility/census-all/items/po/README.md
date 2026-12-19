# PLAY_PAINT_ORDER's reach over the 793 (M1 for V10 and V3, C3, 2026-12-17)

Measured (census mirror), own fps. CE 0.20.1 facts from a head-independent paint-order recorder; the cases are
decided against warn_order at c3/v3-group-readd bbe6d0b67 (presence.py), as V3 stated it. Counts are distinct scenes
[files], split 589 | 605 less 589 | rest of the 793. Nothing here is an admission rule of our own.

V3's head moves past bbe6d0b67 (with a merge). A re-decide from these records follows, with no rerun: every play's
facts are in `po.jsonl`, and `po_summary.py` holds the mapping.

## The recorder and the dry

`po_hooks.py`, built into admit-po.py f6217d1f… by `mkriderfps.py` (admit-census.py plus this file). At each play it
takes CE's drawing order three times: at entry, right after begin_animations, and at the play's end. The order is
the camera's own get_mobjects_to_display (families flattened, members with points, last occurrence kept, z_index),
and during a play it is the static mobjects and then the moving ones, as CairoRenderer draws them.

Per play it records:
- every subject at any depth, with its class, members, introducer and remover flags, and its state at entry (top
  level, in a family, on the scene before and removed, or never added);
- CE's moves to the top and its re-adds, per subject;
- the trigger facts (members, adds, the trim), and the owned re-add facts;
- per tree model, the elements CE draws above one the model keeps above them ("order differs");
- per tree model, whether such a pair overlaps with both visible at a rendered frame from that play on ("picture
  may differ").

**Two tree models.** Both follow CE between plays (author adds) and at plays that do not fire, and keep the tree's
order at plays that fire. A new element goes in after the element CE draws just below it. They differ in a re-add:
- **re-add at old slot** (primary, V3's build): a removed element keeps its slot and goes back there; an owned re-add
  (a subject whose last owner in the scene's tree still has another part on the scene) stays at its owner's slot;
- **re-add on top** (secondary): a removed element goes back where CE draws it.

**The dry** (`po_dry.py`, `podry.sh`): 14 synthetic scenes at 30 fps. Admit lines are identical with and without the
recorder (14/14, ids normalised), and each scene's record matches its stated expectation. It includes an owned re-add
(a member faded out of a VGroup, then FadeIn(member) alone: old slot differs, picture yes) and its control (the owner
faded out whole). **A CE fact:** an introducer whose subject is already on the scene does not move it
(Animation._setup_scene adds the subject only when it is not on the scene, CE 0.20.1 animation.py:257-261).

## The run

Queue item po (`item-po.sh`), 2026-12-17 13:00:55-13:06:58Z, under the queue lock and the rows lock, origin/main
4aa0eb368, width 8, exit 0.
- The pick is the kept file of each of the 793 (ratio-pick.json), each at its own fps (fps793-map.json).
- Admit lines are identical to the own-fps rerun's for all 793 (793/793, ids normalised).
- No scene errors; the per-scene overlap budget (120 processor seconds) was never reached.
- `po.jsonl.zst`: `po.jsonl` sha256 b4d0be4e76894c7ec11fe58a641a99d9a87b159c804648eee1be2040a325c1f0 (17,780,275
  bytes); the .zst's sha256 9ccd41612989d32d21249bb001ff4c65ce102abd78d04e7044c4458a48b4b316.

## The trigger, mapped to warn_order at bbe6d0b67

The walk covers every depth. A play fires on either case, unless the trim exempts it:
- **case members** (a subject holds members): a subject with submobjects at begin, at any depth. Several objects, a
  FadeTransform and an AnimationGroup's own Group count by construction.
- **case adds** (the play adds or introduces a subject): an introducer, or a re-add. A subject animated without being
  introduced, which the scene never drew, is no add.
- **The trim** exempts a play with no members case, exactly one distinct subject at any depth, that subject member-less,
  not grouped, and last drawn at the root.

The run's own trigger, decided at run time before the predicate arrived, counted a never-drawn subject animated
without being introduced as an add. **The two disagree at 10 plays in 8 scenes, all in the 589**: the run fires and
bbe6d0b67 does not (ValueTracker `.animate` plays and TransformFromCopy plays). CE moved nothing at any of them. So
the tree models' choices, and every order and picture figure below, are the same under bbe6d0b67 as recorded.

**Grouped: undrawn parents unrecorded.** The recorder did not track live parents the scene never drew. Grouped is
decided from the facts it has: an owned re-add, or a subject inside a family at entry. A subject held by a live parent
the scene never drew, or by an owner gone whole, counts as exempt here. The trim-exempt plays where CE moved or
re-added an element are 7 plays with a top-level subject, in 2 [2] scenes of the 589, and 1 re-add in 1 [1] scene of
the rest. So **at most 2 [2] | 0 | 1 [1] scenes could change bucket.** V3 settled it: no follow-up run.

## The reach (`po-summary.md`, `po-scenes.jsonl`)

Every figure is measured (census mirror), own fps.
- **"Fires" is an upper bound:** the stopped model (the SDK's list model giving up) has no CE-observable condition,
  so every scene counts as stopped. The SDK's model stops in 38 of 779 base cases, per V3.
- **"Picture may differ" is an upper bound:** an inverted pair's bounding boxes (each its own points, padded by half
  the stroke width) overlap with both visible; two shapes can overlap as boxes and not as drawn pixels.

**Tree model: re-add at old slot (primary).**

| bucket | fires | order differs | picture may differ |
|---|---|---|---|
| fires (any case) | 563 [757] \| 16 [18] \| 188 [231] | 277 [374] \| 7 [8] \| 130 [164] | 126 [173] \| 2 [3] \| 71 [88] |
| case members | 563 [757] \| 16 [18] \| 188 [231] | 277 [374] \| 7 [8] \| 130 [164] | 126 [173] \| 2 [3] \| 71 [88] |
| case adds | 563 [757] \| 16 [18] \| 188 [231] | 61 [94] \| 1 [2] \| 29 [34] | 29 [52] \| 1 [2] \| 9 [10] |
| fires only through an AnimationGroup's own Group | 29 [36] \| 1 [1] \| 8 [14] | 21 [25] \| 1 [1] \| 6 [12] | 13 [15] \| 1 [1] \| 3 [5] |
| trim exempt (a scene with an exempt play) | 263 [346] \| 7 [9] \| 116 [148] | 0 \| 0 \| 0 | 0 \| 0 \| 0 |
| owned re-add (all inside the trigger) | 2 [2] \| 0 \| 2 [2] | 1 [1] \| 0 \| 2 [2] | 0 \| 0 \| 0 |

The members bucket splits as Group/VGroup 512 [693] | 13 [15] | 180 [223], other mobjects with submobjects
563 [757] | 16 [18] | 187 [230], and an AnimationGroup's own Group 145 [210] | 5 [5] | 51 [66] (fires).

**Tree model: re-add on top (secondary).** The same but for re-adds: fires (any case) picture may differ 127 [176] |
2 [3] | 71 [88]; the owned re-add's picture 0. `po-summary.md` has every bucket under both models.

**A check on the models:** order differing at a play that does not fire (owned re-adds apart): 0 [0] | 0 [0] | 0 [0]
under both.

**The owned re-add** falls inside the trigger and changes no picture, so it stays a note.

**The first three cases as sub-splits** (primary model; fires | order differs | picture may differ, the 589 only):
- group (a group subject the play does not introduce): 501 [669] | 273 [369] | 122 [159];
- beside (a re-add or an introducer's setup in a play with other subjects): 519 [704] | 158 [223] | 72 [106];
- fresh (a new group in an introducer): 561 [755] | 41 [67] | 20 [41].

## What CE does at the plays whose picture may differ (`po-mech.md`)

Plays, not scenes, in the second column; a play may show more than one mechanism. Primary model.

| CE's mechanism | plays | scenes |
|---|---|---|
| a new group animated without being introduced, added at the top by CE: FadeOut | 78 | 43 [52] \| 1 [2] \| 26 [32] |
| the same, Indicate | 63 | 29 [35] \| 0 \| 19 [23] |
| a composition's own Group, added by add_mobjects_from_animations | 57 | 32 [45] \| 1 [1] \| 11 [17] |
| the same as the first row, `.animate` | 40 | 25 [32] \| 0 \| 13 [17] |
| the same, TransformMatchingTex | 25 | 9 [13] \| 0 \| 6 [6] |
| the same, ReplacementTransform | 22 | 4 [4] \| 0 \| 16 [21] |
| the same, TransformMatchingShapes | 20 | 3 [4] \| 0 \| 8 [8] |
| the same, FadeTransform | 10 | 2 [2] \| 0 \| 3 [3] |
| the same, Swap | 1 | 0 \| 0 \| 1 [1] |
| the same, Rotate | 1 | 1 [1] \| 0 \| 0 |
| a re-add (the tree keeps its old slot) | 2 | 1 [2] \| 0 \| 0 |
| other | 39 | 10 [29] \| 0 \| 3 [4] |

`po-summary.md` names each scene in the 589 whose picture may differ, with its first such play.
