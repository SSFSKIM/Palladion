### Section (g)'s figure: where X refuses what Y builds, over V10's decisive record (V5, 2026-12-12)

**Result.** In the core's 557 scenes with a bake, X refuses at least **87 scenes (15.6%)** and at most **152 (27.3%)**. A second figure, **133 (23.9%)**, maps every verb and class the record names. It is an estimate that over-counts where a step verb is unmapped, because it counts such a verb as writing every property, so it is not a bound. The rule's line is about 5%, or about 28 scenes, and every bound lies far above it. So **the rule chooses Y**. It does so whether the entries the record could not decide are all refused or none are. It still does when either of the two X-only clauses is set aside: the box and traced-follower reads alone refuse at least 67 core scenes (12.0%). It still does when the scenes that refusal 4 refuses under both designs are left out: at least 50 (9.0%). The sample agrees: at least 58 and at most 93 of 294 (19.7% to 31.6%). The control's one scene is not decided, by one box read (`ever` only).

**Source.** V10's decisive record: 852 units, 2,509 bake lines, fields of revision 2 of `decisive-fields.md` plus V10's additions. It is read only by `xrefusals.py` (beside this file), run on palladion-cpu. The population is the record's own. Core: 557 scenes, 184 files, 95 videos. Sample: 291 of 294 scenes ran. Control: 1. A repair or patch copy of a file is its own unit with its own scenes, as the population counts them, so a scene and its repair copy count twice. In distinct videos, the core lower bound is 37 of 95. The mapped estimate gives 50.

**What is counted.** These are the refusals X makes that Y does not, from section (a). The record decides three of them:

| Clause | X's refusal (section (a)) | Decided by | Label |
|---|---|---|---|
| R5, a split | 5, `BAKE_SPLIT_BY_CLIP`, with the narrowed rule's exception | `shared` entries timed `within`, `straddles` (taken as within) or `between`, where the SDK properties the animation writes on O's node meet those the step writes. The entry is refused unless every probed component of the met properties is `overwrite` at the probe call **and** `after_gap` holds only the boundary's dt = 0 calls before it. A `not probed` entry is refused. | run of each item, through the mapping below |
| R2b, a box of the third kind | 2, `BAKE_READS_ITS_OUTPUT` | `boxes`: a box whose family a baked updater has written by that frame, and whose family or an ancestor an animation interpolates then | run of each item |
| R2f, a traced follower of a bake | 2, `BAKE_READS_ITS_OUTPUT` | `follows_bake`: a writer the step reads that is not baked and that reads objects a baked updater writes | run of each item |
| refusal 3, a moved span; `BAKE_READ_CHANGED`; a layout pose; a mixed container; refusal 1 | 3, the consistency check, 2, 1 | not covered by the record | none: each would only add to X's count |
| refusal 4 (`family_change`) | both designs | reported, not counted as X's | run of each item |
| reads of a true morph (`transform_reads`, Transform family proper) | both designs read the morph's drawn state | reported, not counted (3 core scenes) | run of each item |

**The mapping** from Manim's verbs and classes to SDK properties. It is a table read from the SDK's lowering: a VGroup has no node, so its edits and fades reach its members' nodes; `set_opacity` and `set_fill(opacity=…)` write a path's `fill_opacity` and `stroke_opacity`; a fade writes node opacity.
- **Animations.**
  - A fade writes node opacity, plus translation and scale when it has `shift`, `target_position` or `scale`.
  - `Indicate` writes scale, translation, fill colour and stroke colour.
  - `.animate` writes per method in its recorded chain.
  - `Transform`, `ReplacementTransform`, `UpdateFromAlphaFunc` and `Create` write all.
- **Step verbs.**
  - Moves write translation.
  - Scales and stretches write scale and translation.
  - `rotate` writes angle and translation.
  - The paint setters write their colour and opacity properties.
  - `set_value` writes the tracker.
  - Control-point edits, `become`, `set`, setters, direct attribute writes and unknown verbs write all.
  - Where the step writes O only through an owner's verb, its verbs on every object count.

Two figures come from it. The **strict** figure leaves a meeting that exists only through an "all" undecided; it gives the lower and upper bounds. The **mapped** figure counts such a meeting as a split. It is an estimate that over-counts where a step verb is unmapped, not a bound.

**Figures** (scenes). The lower bound is the scenes a decided entry refuses under the strict mapping. The upper bound adds the scenes left undecided. The mapped estimate is neither:

| Population | X refuses, strict (lower bound) | mapped estimate (over-counts unmapped verbs) | upper bound | of the strict lower bound: R5 / R2b / R2f (a scene may have several) | also refused by refusal 4 (strict) |
|---|---|---|---|---|---|
| core (557) | 87 (15.6%) | 133 (23.9%) | 152 (27.3%) | 34 / 28 / 46 | 37 |
| sample (294; 291 ran) | 58 (19.7%) | 83 (28.2%) | 93 (31.6%) | 29 / 9 / 32 | 36 |
| control (1) | 0 | 0 | 1 | — | — |

**The 32-object snapshot cap, and what is undecided.**
- 96 core scenes have at least one `not recorded` shared entry (16 in the sample). In 32 of the core's, a decided entry already refuses the scene under the strict mapping.
- `after_gap` decides most of the rest without the probe.
- The cap alone leaves **6 core scenes** undecided (0 in the sample): ap2-u9c03-first-law-pv-diagrams `S09_ConstantVolume` and `S13_Adiabatic`, and apchem-u5c05-multistep-profiles-catalysis `S02_TwoSteps`, each in its file and its repair copy, with 4, 4 and 12 undecided entries.
- The other undecided scenes are undecided for two reasons:
  - a box `written_by_baked` only `ever` (5);
  - the mapping: a meeting that exists only through an unmapped verb or an "all" class (54).
- **The outcome is the same with every undecided scene refused and with none refused, so this pass decides the rule.** No rerun with the cap lifted is needed for it.

**A probe component of `other`.** A component the animation does not change needs no overwrite: the narrowed rule asks for an overwrite only of what the animation leaves behind. The classifier counts an `other` in any met component as a refusal, so it over-counts R5 where the animation leaves that component alone. The record gives the changes per animation, not per component, so the count below is an upper bound on the over-count. It counts the R5 entries refused only because of an `other` (every other met component `overwrite`, and `after_gap` passing):
- core: 49 entries, and no refused scene rests on them alone;
- sample: 8 entries and 1 scene, an `S01_Hook`.

So the strict lower bound of 87 core scenes is unchanged by this. The over-count could not move the outcome in any case, because without R5 the core floor is 67 scenes (12.0%).

**Lower-bound notes.** 29 core scenes have a bake line that V10 truncated (300 boxes or 400 shared entries). Their figure is a lower bound.

**Checked.**
- *V10's hand-known toys,* by reading the classifier against `bake3_toys-view3.out`:
  - an outright `move_to` timed `before` is no split;
  - a relative `shift` suspended through `.animate.shift` is refused (probe `carry`);
  - `set_x` and `set_color` overwrite only their own components;
  - a box read of a dot whose parent `.animate.shift` moves is R2b;
  - a box read of a dot it moves itself, with nothing animated, is not.
- *Hand-read scenes:*
  - ap2-u9c03 `S02_InternalEnergy` has 8 `Indicate` entries beside a step that sets position and colour outright, and they pass on the probe, as the amendment's B3 run says. Its other 14 entries are a `FadeOut` of a group during whose play the step calls `put_start_and_end_on` on a member. The mapped output refuses the scene on those 14 under R5: the table maps `put_start_and_end_on` to every property, so it meets the fade's node opacity, and no call writes O after the fade. The strict output leaves the scene undecided ("R5 mapping (step verb)"). By the SDK's lowering, `put_start_and_end_on` moves the line by a similarity (translation, scale, angle), which a fade's node opacity does not meet, so the scene would build. It is a case where the mapped estimate over-counts.
  - apchem-u3c03 `S01_Hook` (`.animate.set_opacity` over a gas whose step moves and turns its molecules) is no split, because opacity and position do not meet.
  - apchem-u7c06 `S07_CommonIonParticles`, a many-particle scene, is refused on its probed entries: a relative position under `.animate.scale().move_to()`. 312 of its entries are capped.
  - apchem-u7c02 `S10_Limestone`, fade-only, has a step that writes control points directly under a `FadeIn` that scales. It is undecided in both figures: in the strict one by the mapping, and in the mapped one because the met property, node opacity, has no probe.
  - ap1-u3c02 `S03_Drop` is refused: a tracker the step advances while `.animate.set_value` writes it.

**Section (g)'s other inputs,** as the page states them. None is computed here.
1. V1's two answers: given, and neither condition fires as stated.
2. C1's questions under "If Y": open.
3. The rebuild proxies under Y: upper bounds only (98 of the core's 557 with a `Do` move or an export).
4. "No wrong frame ships": V1's answer given.

The build-time input: X's overhead is not measured, and Y's is not either.

**Files,** in this directory (`docs/doperpowers/ledgers/2026-12-12-p1-c3-v10-decisive-runs/`, beside V10's decisive record): `figures.md` (this file); `xrefusals.py`, the classifier; `xrefusals-summary.out`, its strict and mapped outputs with the per-entry debug lines cut; `survey.py`, `survey2.py` and their `.out`, the surveys of the record's fields the mapping was checked against.
