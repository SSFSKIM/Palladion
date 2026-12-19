# The whole-set census: which owner scenes build, by mirror (M1 for V10, C3, 2026-12-16)

**Every figure here is a run of a mirror, not an SDK build.** The SDK cannot build the owner's Manim scripts, because
it has no construct or play. So every distinct owner scene was run through the pinned release (Manim CE 0.20.1,
30 fps, raster stubbed, on palladion-cpu) under P1's rider (`../p1/`). Each SDK refusal predicate was decided on the
release's observed state (`run`) or by name and pattern (`shape`), and P1's `admit_summary.outcome()` turned each
record into a verdict. This extends P1's census, which covered the 432 updater scenes [557 files], to the whole set.

**Every column counts the scenes that pass the mirrored refusals, which is an upper bound on what the SDK builds.**
The mirror decides admission predicates. It does not decide:
- the lowering refusals compile raises later (compile.py, composition.py, the morph and fade `_check_as`, creation
  `_check_whole`);
- engine rejections other than PROPERTY_CONFLICT;
- typeset errors.

**Measured since (item 5, "The lowering refusals, measured" below):** the ratio rerun mirrors the morph and fade
`_check_as`, composition and creation refusals at run time on all 793 [1,032] scenes that pass on exact. **605 [801]
still pass, and 589 [783] with V5's lag PR.** That supersedes K1's static estimate, kept here as it was made.

**Standing rule (main's):** every static shape-match count is labelled where it is reported. A strict tier, which can
only miss, is a **static floor**. A loose tier or a reported upper bound is **static, unmeasured**: it can miss
constructs it can't follow and overcount loose matches. No figure goes toward the owner until a mirror run or a build
has measured it. When a ruling turns on a count (an AD14 exposure, a lift's value), a measured figure is needed before
the ruling is final; a static figure only starts the discussion. Two cases set it:
- the lowering refusals: a static floor of 5–9 scenes against 188 [231] measured (793 [1,032] less 605 [801]);
- V5's lag PR: a static floor of 0–1 against 20 [24] measured.

K1's estimate of how many of the passing scenes those refusals would take, by a static shape match over the 792
[1,031] scenes that passed on exact before the rerun batch: **at least 5 [7] (strict: a static floor), probably about
9 [11] (with the medium tier: static, unmeasured), and at most about 362 [459]** under a trigger-based bound (static,
unmeasured). The sources it matched are the MacBook reference copy, where 778 [1,017] of the 792 were found; the
other 14 are uncounted. 745 [983] reach a lowering check at all.
- Both low tiers are morph-opacity refusals (morphing `_check_as`).
- Most of the upper bound is the one trigger a static match cannot read: the opacity-ratio check across morph ends
  whose node opacities differ.
- Strict hits: amc10-u3c02 S16_SystemsRules, amc10-u4c02 S03_WhyMultiply, apchem-u1c02 S06_CountTheAtoms,
  apchem-u4c05 S03_ElectronsMove, calcab-u6c03 S06_FTC1.
- The medium tier adds four ReplacementTransform plays with a FadeOut beside them: pilot-holdb-u3c01 S03_Derive,
  pilot-spot55f-u3c01-k2 S03_Derivation, pilot-spot55g-u3c01 S03_KineticEnergyEmerges, pilot-walkc-u9c01
  S08_IdealGasLaw.

K1's matches by trigger family (shape match, scenes [files]; the strict column is a static floor, the others are static,
unmeasured):

| family | strict | strict or medium | loose |
|---|---|---|---|
| morph | 5 [7] | 9 [11] | 354 [449] |
| fadexf | 0 | 0 | 18 [26] |
| group | 0 | 0 | 383 [519] |
| succession | 0 | 0 | 5 [6] |
| reveal | 0 | 0 | 710 [934] |
| stretch | 0 | 0 | 3 [3] |
| any | 5 [7] | 9 [11] | 745 [983] |

A static match cannot see membership that exists only at run time (groups built by helpers, Text submobjects), so
the strict and medium tiers can undercount.

The nearest SDK-run evidence, from owner idioms and generated timelines, is P2's `owners_manim` scene-list golden
(`../p2/README.md`, "Census at b60c79f4b"; `../p2/results/tally.json`). It holds 528 cases: the unported Manim forms
of the cases `test_owners.py` refuses, plus generated scene-list timelines. They are not owner scenes. Run on exact
through the real SDK:
- 246 build, 245 are refused and 37 are engine-rejected;
- its lowering refusals are morphing `_check_as` 106, fade 17, composition 6, succession TypeError 3, presence 2 and
  compile.py 1.

## Results

Counts are distinct scenes [files, every copy counted], from a run. `sum/summary.md` has every table, and
`sum/census-verdicts.jsonl` has every scene's verdict on each column, both settled by the rerun batch below and
corrected in place. 13 [13] scenes have no settled verdict:
- 12 [12] of precalc-unit-circle-voice36rnn: their module reads `audio/beats.jsonl`, which the reference copy does
  not hold (a gap in the reference set);
- 1 rider crash: apchem-u5c01 S07_TempCatalyst.

Coverage is shown as a range: the unsettled scenes counted as not building, then as building.

| column | passes the mirrored refusals | with AD18's named difference | coverage, low – high |
|---|---|---|---|
| **exact**, "builds today" (`Scene()`, main's default) | 793 [1,032] | 798 [1,040] (+5 [8]) | 798 [1,040] – 811 [1,053] of 4,232 [5,674] (18.9–19.2%) |
| **manim alone**, the work list for the manim lowerings | 784 [1,018] | – | 784 [1,018] – 797 [1,031] |
| **(a2) projected**: manim builds 784 [1,018], plus 9 [14] by fallback to exact | 793 [1,032] | 798 [1,040] | 798 [1,040] – 811 [1,053] |

- **"Builds today", with the lowering refusals measured** (item 5, below): of exact's 793 [1,032], **605 [801]**
  still pass the run-time mirror of the morph and fade `_check_as`, composition and creation refusals, and **589
  [783]** with V5's lag PR (`refuse_lagged_glyphs`). Every figure stays an upper bound on SDK builds.
- **P1's part (432 [666]) builds on no column.** All the scenes that pass come from the other 3,800 [5,008].
- **With every shape-match class switched off,** exact passes 1,224 [1,617] and manim 1,208 [1,594].
- **Verdicts on exact:**
  - refused 3,365 [4,551];
  - release error 61 [78], each confirmed by the bare release (`plain.py`) erroring too. 13 of them
    (pilot1-noplugin-alg1-slope-as-rate) error only because the reference set lacks `audio/durations.json`;
  - unsettled 12 [12]: the precalc-unit-circle-voice36rnn gap above;
  - rider crash 1 [1]: apchem-u5c01 S07_TempCatalyst;
  - regress-g2-w7-eval934 S09_Payoff, killed by the first run's width change, builds on its rerun.

**First refusal on exact, ranked by the scenes it blocks first.** Manim and (a2) are in the same order. On manim alone,
`traced:frame_clock` is first for 12 [18].

| first refusal | basis | scenes |
|---|---|---|
| MANIM_IDIOM:always-redraw | run | 1,549 [2,087] |
| MANIM_IDIOM:state | shape | 700 [898] |
| MANIM_IDIOM:transforms | run | 292 [416] |
| MANIM_IDIOM:hooks | shape | 163 [297] |
| MANIM_IDIOM:updaters | run | 87 [101] |
| MANIM_IDIOM:scene | shape | 79 [98] |
| MANIM_IDIOM:state | run | 73 [103] |
| MANIM_IDIOM:hooks | run | 55 [55] |
| BASE_EDIT_AFTER_TIMELINE | run | 54 [82] |
| TIME_VARYING_READ:construct | run | 50 [67] |
| scene-list:ModelStopped | shape | 44 [55] |
| admission:clause-2 | run | 41 [56] |
| MANIM_IDIOM:points | run | 37 [53] |
| bake:live-copy | run | 34 [44] |
| the other 17 classes | | 102 [161] |

**Groups on exact, each switched off whole:**
- **builds gained if the group alone is lifted:** the scenes that build with every class of the group switched off.
  The group is their only blocker.
- **fires on:** the scenes the group still refuses with every class outside it switched off.

| group | builds gained if the group alone is lifted | fires on |
|---|---|---|
| MANIM_IDIOM, every family | 1,094 [1,533] | 3,137 [4,247] |
| the updater path (admission clause 2, bake, traced) | 99 [128] | 1,532 [2,068] |
| TIME_VARYING_READ in construct | 0 [0] | 1,039 [1,370] |
| BASE_EDIT_AFTER_TIMELINE | 27 [42] | 326 [451] |
| scene list | 47 [56] | 224 [285] |
| PROPERTY_CONFLICT | 5 [8] | 55 [74] |

**Shape S on exact.** PROPERTY_CONFLICT, the mirror's stand-in for S, fires on 55 [74] scenes. `sum/summary.md`
names all 55. It is the only refusal of 5 [8] scenes, which count as builds on exact with AD18's named difference:
- amc10-u1c02 S04_NoDependence;
- amc10-u2c09 S17_P5Solve;
- amc10-u5c06 S20_FactorialFinish;
- apchem-u2c03 S06_ResonanceHybrid;
- apchem-u8c02 S02_ProtonTransfer.

**Named differences beside AD18.**
- **The place follower, on the default clock** (C3's ruling: a named difference, not a defect, since the default
  clock means true time; the scene keeps building there). A stepped place follower (an updater with no dt, e.g.
  `follower.add_updater(lambda m: m.move_to(dot), call_updater=True)`) is faded in, in the same play as an animation
  that moves its input. CE's FadeIn copies run the follow before the input's own animation moves it that frame, so CE
  draws the follower one frame behind its input; the build on the default clock (and main) draws it on its input at
  true time.
  - Evidence: the om_FadeIn_text and om_FadeIn_dot rows of tests/parity/goldens/play_copies_subjects.json, CE 0.20.1
    at 30 fps. The follower's y at frames 1, 2, 15 and 30: CE 0, 0.00266, 0.41631, 1.0; the build 0.00266, 0.00635,
    0.5, 1.0.
  - On Manim's clock, main (56f00d41a) already refuses it by name (traced: frame_clock, UpdaterRefused; baked: live
    copy), so the census's new refusals are 0.
  - Reach, measured (census mirror), own fps: 1 [1], pilot-spec2-fable S03_TwoParticleCM (589), its input moved by a
    sibling FadeIn(heavy, scale=0.5) at scenes.py:232 and :234.
- **PLAY_PAINT_ORDER, on both clocks.** Where the list model stops, the build keeps the tree's paint order while CE
  moves members to the top of its drawing order. The warning's fixed part: "this build keeps {members} at their place
  in the drawing order; Manim CE may move them to the top here ({case})". The cases: "case members: a subject holds
  members" and "case adds: the play adds or introduces a subject".
  - It fires once per scene (C3's ruling): its site is the scene's first firing play, by the C3 codes' location
    convention, followed by "and N later plays"; then the handles across the scene, deduplicated and capped at 8,
    with "and K more"; then the case phrases that fired anywhere in the scene, joined by "; ". The register counts
    cases per scene, not per play.
  - Reach, measured (census mirror), own fps, against warn_order at bbe6d0b67 (`items/po/`): it fires in 563 [757] |
    16 [18] | 188 [231] (589 | 605 less 589 | rest), an upper bound since the stopped model is not decided CE-side;
    CE's order differs from the tree's in 277 [374] | 7 [8] | 130 [164]; the picture may differ (an upper bound, by
    padded bounding boxes) in 126 [173] | 2 [3] | 71 [88]. Grouped: undrawn parents unrecorded (at most 2 [2] | 0 |
    1 [1] scenes could change bucket).

**always_redraw** (`sum/redraw.md`, `redraw_census.py`):
- **What it fires on.** The SDK raises on the name `always_redraw` itself (`compat/table.py`, the `always_redraw` row:
  `names`, `raise`). The mirror fires on every always_redraw call by the author: a run, or a shape match where no call
  was seen.
- **Fires on:** 1,928 [2,614] scenes. It is first on 1,549 [2,087] and the sole refusal of 187 [255] (161 [221] on
  manim).
- **Next refusal.** Where it is first, the next refusal once it is switched off is:

  | next refusal | scenes |
  |---|---|
  | TIME_VARYING_READ:construct | 545 |
  | MANIM_IDIOM:state (shape) | 273 |
  | builds | 187 |
  | bake:live-copy | 119 |
  | admission:clause-2 | 78 |

- **Size, at the census's 30 fps:** median 3 sites per scene (p90 8, max 27). A redraw runs a median of 773 frames
  (p90 1,492, max 3,508).
- **The expression form's reach** (item 3, `items/out/redraw.md`; `redraw.py`'s T/B/U split over the whole set, a
  shape match on the source: static, unmeasured). Over the 1,549 [2,087] scenes where always_redraw is first (0
  sources unplaced):

  | per scene | scenes |
  |---|---|
  | every site T | 358 [470] |
  | every site T, counting an admitted show-or-hide select as T | 372 [485] |
  | some site B | 1,039 [1,416] |
  | no B, some U | 151 [199] |
  | no site found | 1 [2] |

  Per site: T 2,422 [3,167], B 2,345 [3,072], U 788 [1,048]. The leading B reasons are a branch on a varying value
  (1,795 sites), a loop whose count varies (782) and points (761). Over every scene the class fires on, 1,928
  [2,614], every site is T in 472 [638]. 2,364 [3,119] of the 5,555 [7,287] sites have an object that a `self.play`
  in the same function animates, in 950 [1,276] scenes.

**The cumulative lift ladder** (`sum/ladder.md`, `ladder.py`). Each rung switches off more classes, cumulatively, and
counts the scenes that then pass every mirrored refusal, an upper bound on SDK builds at every rung. The ladder covers
the 4,157 [5,582] scenes with a record and no error. It was computed before the rerun batch, so rung 0 reads 792
[1,031] and 783 [1,017]; settled, they are 793 [1,032] and 784 [1,018], and the rungs above move by at most that
one scene.

| rung | classes switched off | exact | manim |
|---|---|---|---|
| 0 | none (as run) | 792 [1,031] | 783 [1,017] |
| 1 | MANIM_IDIOM:always-redraw (run and shape) | 979 [1,286] | 944 [1,238] |
| 1' | + TIME_VARYING_READ:construct where every read is (b1r) | 1,110 [1,439] | 1,062 [1,373] |
| 2a | rung 1 + TIME_VARYING_READ:construct, (a) only | 979 [1,286] | 944 [1,238] |
| 2ab1 | rung 1 + TIME_VARYING_READ:construct, (a) and (b1) | 1,177 [1,532] | 1,124 [1,461] |
| 2 | rung 1 + TIME_VARYING_READ:construct, (a) and (b) | 1,188 [1,544] | 1,135 [1,473] |
| 3 | + MANIM_IDIOM:state (run and shape) | 1,415 [1,849] | 1,345 [1,753] |
| 4 | + bake:live-copy | 1,415 [1,849] | 1,345 [1,753] |
| 4ab1 | rung 4 with TIME_VARYING_READ:construct lifted for (a) and (b1) only | 1,402 [1,834] | 1,332 [1,738] |
| 4a | rung 4 with TIME_VARYING_READ:construct lifted for (a) only | 1,152 [1,520] | 1,109 [1,460] |

- **Next refusals at rung 4:** MANIM_IDIOM:transforms 511, MANIM_IDIOM:scene (shape) 478, BAKE_ANIMATED_READ 401.
- **Two kinds of TIME_VARYING_READ:construct read.** (a) is a read at a known instant of the timeline; (b) is
  per-frame code. The split is a match in the record, not in the source. A construct-time read is (b) when its file
  and line are also where an updater of the same scene read a tracker as a number during a step. That makes the count
  a lower bound on (b), because an updater keeps only its first step read.
- **Counts by kind:**
  - reads: (a) 1,516, (b) 3,792;
  - scenes: (a) only 28 [31], (b) only 667 [867], both 344 [472].

  A scene with both kinds counts as (b).
- **(b) splits further:**
  - (b1) is a read made inside an updater's creation call: its frame lies between the plays where the updater that
    owns its site was added. (b1r) means always_redraw added that updater; (b1u) means another updater did.
  - (b2) is every other (b) read.

  The (b) reads count 3,228 b1r, 465 b1u and 99 b2. A lift for (b2) under I1 gains 11 [12] scenes at rung 2.

**Own frame rate of the always_redraw scenes** (`sum/own-fps.md`, `own_fps.py`, a shape match: static, unmeasured).
The rate is read from
the last full-render manim call that names the scene in its video's `render_commands.txt`. A `config.frame_rate` set
in the source is not read. Of the 1,549 scenes where always_redraw is first:

| fps | scenes | share |
|---|---|---|
| 15 | 617 | 40% |
| 30 | 615 | 40% |
| 60 | 306 | 20% |
| other | 11 | 1% |

Over the 1,928 scenes where it fires, the shares are 40%, 38%, 22% and 1%. The census ran every scene at 30 fps.

**`become`.** It fires on 176 [249] scenes, 110 [172] of them by the author's own call. The state family is first,
with become among its labels, on 115 [150]. become is the family's only label, and lifting the family makes the scene
build, on 5 [6]. Inside updaters (item 3, `items/out/become-scan.md`, a shape match on the source crossed with the
census: static, unmeasured): 74 [96] scenes hand `add_updater` a callable that calls become, with 0 sources unread.
On both clocks the state family fires on 73 [95] of them, is first on 45 [45], and is the sole refusal of 0 [0].

**Glyph-to-glyph morph scenes by verdict, on exact** (`../counts/glyphs_all.jsonl`, a shape match: static,
unmeasured; [files] counts the copies that have such a morph):

| verdict | whole | indexed | either |
|---|---|---|---|
| builds | 173 [217] | 41 [48] | 206 [257] |
| refused | 876 [1,119] | 182 [237] | 976 [1,254] |
| release error | 15 [18] | 1 [2] | 15 [18] |
| unsettled | 1 [1] | 0 [0] | 1 [1] |
| crash | 1 [1] | 0 [0] | 1 [1] |
| all | 1,066 [1,356] | 224 [287] | 1,199 [1,531] |

On manim alone, 204 [255] build. (a2) equals exact.

**Cross-check against P1.** For the 421 scenes where the census ran the copy P1 ran, verdict and first class were
compared on both clocks.

| | scenes | why |
|---|---|---|
| agree | 420 | |
| differ | 1 (apchem-u5c01 S07_TempCatalyst) | P1 counted a release error. The census reruns every rider error through `plain.py`, the bare release, which completes this scene, so it is a rider crash. P1's record is corrected in place. |

**The rerun batch (item 1, settled; `items/out/queue-items.log`).**
- **61 bare-release runs (`plain.py`), every one erroring, so 61 [78] confirmed release errors:** ClearanceError 16,
  os._exit from the owner's own checks 15, module FileNotFoundError 13, KeyError 12, AttributeError 2, and one each of
  NotImplementedError, module ValueError and FileNotFoundError. The KeyErrors are mostly base classes such as `Beat`
  and `PoseBeat`, whose construct reads a subclass's key.
  - The 13 module FileNotFoundErrors are pilot1-noplugin-alg1-slope-as-rate: `audio/durations.json` is not in the
    reference set.
  - The module ValueError is regress-g2-w5-eval928 `prof/p3d.py` `P`, a profiling script that reads `sys.argv` as an
    integer. Its class chain defines construct, so it is in the population; it is named here as a non-scene.
- **13 census reruns:**
  - precalc-unit-circle-voice36rnn, 12 scenes: still a module FileNotFoundError with `.jsonl` linked (`drive-census.py`
    only). The reference copy does not hold `audio/beats.jsonl`, so this is a gap in the reference set, not the
    harness gap first named here. They stay unsettled.
  - regress-g2-w7-eval934 S09_Payoff, killed by the first run's width change: builds.
- **S07_TempCatalyst** stays a rider crash: the bare release completes it.

## The lowering refusals, measured (item 5)

**A run of the mirror over the 793 [1,032] exact-pass scenes** (`items/out/ratio-summary.md`). The ratio rider
(`items/ratio_hooks.py`, inserted into `admit-census.py` by `items/mkratio.py`) decides at run time, on the release's
state, the lowering refusals the census leaves out:
- the morph's `_check_as`: ratio, ratio_width, ratio_paint, fade_beside, adjacent;
- bands, fade_copied, fade_delayed, reveal, group, succession, stretch;
- tfc_offscreen: a TransformFromCopy whose source is in no family on the scene.

P1's admission records are unchanged: every scene reran, and no admission verdict moved. Hook errors: 0.

| trigger | fires on | alone among the decided |
|---|---|---|
| ratio | 31 [37] | 21 [27] |
| ratio_width | 123 [149] | 85 [100] |
| ratio_paint | 4 [6] | 2 [3] |
| adjacent | 36 [45] | 13 [15] |
| bands | 1 [1] | 1 [1] |
| group | 9 [10] | 7 [8] |
| tfc_offscreen | 37 [50] | 14 [20] |
| fade_beside, fade_copied, fade_delayed, reveal, succession, stretch | 0 [0] | 0 [0] |

- **Still pass** (no decided trigger fires): **605 [801]** of the 793 [1,032].
- **The morph's `_check_as` as a lift:** it fires on 166 [202] and is the sole refusal of 141 [170].
- **Runtime membership,** over the `_check_as` fire records: glyph pairs (glyphs of a Text or Tex) 191, other pairs
  84; groups built in construct 192, by a helper 83. A static match sees neither.

**V5's lag PR** (c3/v5-lag-glyphs ec739621b, `refuse_lagged_glyphs`), mirrored by its settled rule
(`ratio_summary.lag_refused`):
- the reveals (Write, Create, DrawBorderThenFill, Uncreate) and FadeTransformPieces declare their glyphs and are
  admitted;
- the refusal is asked only in the seven non-reveal families: fading, growing, Wiggle, the homotopy warps, pointwise,
  rotation (Rotating exempt), CyclicReplace and Swap;
- it refuses a lagged form over a typeset walked whole with several inked glyphs, or with none beside a drawn member;
  the warps also refuse several declared glyphs among their members.

Each lagged leaf over a typeset is recorded by site: form, family, subject kind, effective lag_ratio, inked glyphs
per typeset (`items/out/lag-split.md`, `lag-split.json`).
- **Refused: 20 [24] of the 793 [1,032], at 32 sites**, against K1's static floor of 0–1 [0–1]. 16 [18] are among the
  605 still-pass scenes, so with the PR **589 [783]** still pass. 659 [857] scenes have a lagged leaf over a typeset;
  the rest are reveals, which declare.
- **By family:** every refusal is a FadeIn (20 [24], 32 sites); the other six families refuse none.
- **By subject:** MathTex or Tex inside a group 11 [12], 13 sites; a Text inside a group 6 [9], 16 sites; a bare
  MathTex or Tex 3 [3], 3 sites (Tex blocks of 137–352 glyphs in amc10-u5c04 S08, S10 and S12); bare Text,
  MarkupText and parts 0.
- **By how the subject was built** (the source at each site):

  | construct | scenes [files] | sites |
  |---|---|---|
  | a literal `VGroup(...)` of calls, with or without `.arrange()` | 5 [8] | 7 |
  | an element of a list or group (`rows = card[0]`) | 3 [3] | 3 |
  | tuple unpacking | 3 [3] | 3 |
  | a helper's return value | 2 [3] | 7 |
  | a comprehension or `*list` | 2 [4] | 3 |
  | a `VGroup` of subscripts | 1 [1] | 1 |
  | not read: the site is the author's own `play` override | 6 [6] | 8 |

  In amc10-u1c01 and amc10-u3c05 the scenes' base class overrides `play` in `style.py`, and the rider's author frame
  is that override (style.py:44 and :62), not the scene's call. The refusals stand; their construct is unread.
  `lag-split.md`'s table names the element case "a slice or index".
- **Against K1's rule as relayed** (a subject bound to Text, MathTex, Tex or MarkupText with literal strings over one
  glyph, or a literal group holding one transitively, with an explicit lag_ratio > 0), applied to each site's source:
  it finds 4 [6] scenes, 6 sites. The first is linalg-u1c02 S10_Inverse, repair/scenes.py:1227 and 1229:
  `on = VGroup(Text("on:"), sock_icon(), MathTex(r"\to"), shoe_icon()).arrange(...)`, then
  `FadeIn(on, lag_ratio=0.3)`. So K1's 0–1 came from a narrower implementation or population than the rule; its
  staging is gone. What hides the other 16 [18] from the rule: the play override 6 [6]; helper returns 3 [5]; an
  element of a list or group 4 [4]; tuple unpacking 3 [3]; `*list` 2 [4].

## Items 3 and 4

**Fade rows** (`items/out/fade-rows.jsonl`, `items/fade_redraw.py`, synthetic scenes in the release): per frame, the
redrawn object's suspension, its become calls and each animation role's members, while a tracker moves under
FadeIn, FadeOut or Indicate. In the argument-bound form (`add_updater(lambda m: m.become(f()))`), the original is
suspended and takes 1–2 become calls while the copies (`starting_mobject`, `target_copy`) take the redraws. In the
captured form (always_redraw), the original takes them all. With `suspend_mobject_updating=False` it is never
suspended. Growth and FollowerUnfrozen run with `frozen_frame=False`.

**Label box** (`items/out/label-box.jsonl`, `items/label_box.py`, the release): typical owner labels redrawn with a
changing string. After each become, CE's box of the redrawn object is compared with the box of the new string built
fresh: centre, width, height, and where a follower's `next_to` places it, in px at 1080p. There are eight cases
(decimal_mathtex, decimal_text, name_text, subscript_mathtex, each placed `next_to` a dot and by `move_to`), with 61
becomes each. The largest difference is **0.0 px at 3-decimal rounding** in all eight, so any difference is below
0.0005 px.

**Unit A over the mirror** (item 4, V13's Unit A, `items/out/unita-core.md`, `unita-cand.md`; a run of the mirror, not
an SDK build; admitted means lifted with an empty residue):
- the 29 core scenes: 29 [37] refused, every refusal in the seven LIFTS; Unit A admits 10 [12] on both clocks;
- the census candidates (every scene the census refuses on a clock where switching LIFTS off builds): 97 [126];
  Unit A admits 29 [41] of the default cohort's 97 [126] and 28 [40] of the manim cohort's 96 [125].
- The leading residue reasons are a non-pose change (48 candidate scenes), a family change (46), Indicate (16) and
  `VGroup.add` (16).

**Dry checks** (item 3's step 0 and item 3b; nothing in them is a record):
- the fingerprint rider leaves P1's admit lines byte-identical apart from object ids, `draws` and `incidental`
  included (item 3b). Item 3's first check found the rider's own clock and family reads counted in those two fields;
  `fp_hooks.py` now clears P1's current call around its own work;
- `become_diff.py`'s self-test passes all 12 cases, and every attribute it keeps or writes is in a live Circle's,
  glyph's and VGroup's `__dict__`;
- the repo's Python (`palladion.ir.container`, `schema_fb`, at origin/main 7d49f32a9) does not import into the pinned
  release env: `flatbuffers` is not in it. The env stays as pinned.

## Item 6: the redraw fingerprint run

**A run of the mirror over the 1,928 [2,614] always_redraw scenes** at each scene's own fps (`items/fp_hooks.py`,
unchanged, inserted into `admit-census.py` by `items/mkfp.py`; `items/item6/`). Counts are measured (census mirror).
Byte figures are fitted, emitter at 872d3d50a (`python/palladion` and `cpp/ir` archived from origin/main
872d3d50a6e22505c8aa800b9dfabfdac5ef9ea4), each named by its baseline: PathData resource bytes (the path's resource as
the SDK writes it) or Path node marginal bytes (a scene's wire bytes with the Path added, less the scene's without it).
Nothing here is an unqualified model byte.

- **Coverage:** 1,926 [2,611] scenes have a fingerprint line. Two have none, both stopped by the scene's own checks:
  `ap1-u1c03-frames-projectiles|repair/scenes.py|S03_Subscripts` (ClearanceError: one placement defect) and
  `leanval-u1c01-vectors-1d-motion|scenes.py|S11_SameSpeed` (QuantityError). 1,710 [2,381] have an always_redraw site
  that recorded a become; the other 216 [230] built an always_redraw but recorded no become at an attributed site
  (the hook did not record why). 5,728 sites (always_redraw 5,688, author become-in-updater 40); 4,681,905 redraw
  calls; hook errors 0.
- **Run:** palladion-cpu under the queue lock, origin/main 7b0bb1a0a at the start, 2026-12-16 23:10Z to 2026-12-17
  00:47Z at width 8; 45,837 s of unit time (median 13 s, p99 148 s, max 714 s). `item6/run/` holds the start record,
  one line per unit and the load every 20 s; `item6/item6.log` the summary passes and the deletion.
- **Bytes** (`item6/bytes.md`, `bytemodel-summary.json`; each refit fixed + per CE point, least squares over all 1,205
  distinct sampled entries):
  - the budget fit (b), Path node marginal bytes with the paint and provenance line already in the scene: **270.53 +
    12.3585 per CE point** (relative error median 0.56%, p90 4.06%, max 6.51%). Its tail above p90 (89 entries) is the
    container's 64-byte alignment: 50 have PathData resource bytes an exact multiple of 64 (residual -32), 39 sit 8 to
    16 bytes past a boundary (+16 to +64), mostly 12- and 16-point shapes;
  - (a) first use: 601.07 + 12.3127 per CE point (median 0.36%, p90 0.78%, max 2.23%), that is (b) plus 330.5 bytes
    paid once per scene for each new paint or provenance line (11.0% of the sampled entries);
  - PathData resource bytes: 57.07 + 12.3127 per CE point (median 1.53%, p90 2.23%, max 3.79%);
  - over every site (a site's first node by (a), the rest by (b)), Path node marginal bytes per scene, median / p99 /
    max: raw 1,155,909 / 53,818,044 / 177,082,847, translation key 296,382 / 27,145,105 / 175,377,856; the scenes and
    dominating sites are in `item6/extras.md`.
- **The become check** (`item6/summary.md`, `extras.md`): every (a) and (b) call at an attributed site was compared
  with `become_diff.py`'s model; (a) 1,827,102 and (b) 1,888,872 checked. **106 flagged, all at 2 sites with NaN/inf
  points; the 6 samples are exact with NaN counted equal; the other 100 are unmeasured, same evident cause.**
  `become_diff.compare` used `allclose`/`array_equal` without `equal_nan`, so a NaN that CE copied faithfully read as a
  difference. The sites: S20_PileUp `ar S20_PileUp.py:103` (a curve evaluated outside its domain) and lenses
  S06_ObjectApproaches `ar scenes.py:509` (a ray with no finite end). No sampled difference is above 0 px. Every
  never-written attribute (z_index, joint_type, cap_style, the stored opacities and the rest of `KEPT`), every written
  one and identity, class and tree: 0 differences. Aliased calls 0; match_*/stretch calls at attributed sites 0.
- **The floor's first cut** (every always_redraw site of the scene all (a) or (b), no match_*/stretch call, no
  redrawn member carrying its own updaters): **661 to 801 scenes [934 to 1,131], a measured bound, of the 1,710
  [2,381].** The per-site (a)/(b)/mixed split and the overlap with the 3,998 structurally stable sites were not kept
  (below); the bound is from the scene sets that were: a divergent site 940 [1,304], a member with its own updaters
  109 [143], author sites 31 [54].
- **Creation reads:** 1,080 scenes, 48,836 reads, 960 scenes with the tracker animated. The hook did not record the
  value read or the tracker's value at the first redraw, so how many reads differ is not known.
- **The raw file:** fp.jsonl (2,004,304,039 bytes, sha256
  fbe953d01fdb34f39bb7263e3992fb25528d9ac48b93c4c5cc172baa36c3d3c6, 7,712 lines) was deleted by exact path once the
  samples had reached the byte validation; kept are the site table and the two sample sets (`item6/*.zst`).
- **The summary was run twice:** the first pass used an older `fp_summary.py` that printed the reviewer's estimate as
  a byte column. It was re-run with the current one, which prints CE points instead, before the raw file was deleted;
  only the second pass is kept.
- **Files** (`items/item6/`; sha256 prefixes): the hook `../fp_hooks.py` 7d214936cc4bd89b with `../mkfp.py`
  23e07cd93a5d8c7a (admit-fp.py 2471190211e41364) and `../become_diff.py` d28094025be79ff5, all as committed with
  items 3-5; `item6.sh` e7fafc05505fb950 and `item6sum.sh` e5b9f2772d572dac (the queue items); `fp_summary.py`
  bb1892a39cc183f0 (summary.md and the kept tables); `bytemodel.py` de0e3393866ed645 (bytemodel-summary.json,
  bytemodel-rows.jsonl.zst), run in a repo deps env on eng2 over the archived emitter; `fp_bytes.py` 0d4588d9c72d242b
  (bytes.md); `fp6_extra.py` 3b5d957baf40eda8 (extras.md). Inputs: `fp-pick.json`, `fps-map.json`.

**Storage, for any run whose raw output will be deleted:** the summary step writes into the kept per-site (or per-row)
table every count, flag and per-read value that a later question may turn on: class counts, structure flags, the
values a check compared, not only the totals the summary prints. A raw file is deleted only after the kept table
answers every figure the record states or is likely to be asked. Every numeric comparison in a hook or a check is
NaN-equal (`equal_nan=True`, or NaN against a number counted as an infinite difference), so a NaN copied faithfully is
not a difference and a NaN cannot hide one.

## Runs over the 793 after item 6

Each is a run of the mirror over the 793 [1,032] exact-pass scenes (`items/ratio-pick.json`), at width 4 on
palladion-cpu under the queue lock, origin/main 872d3d50a, with a rider inserted into `admit-census.py`
(`items/mkrider.py`, or `items/morph/mkmorph.py` for morph). Every scene reran and its dry proved P1's admit lines
identical with and without the rider (ids normalised). "The 605" and "the 589" are item 5's still-pass and lag-PR sets
(`items/lists/`). Each run keeps its JSONL output zstd-compressed beside its summary.

### Morph: V5's c3/v5-morph-after-write at 11a766cc9 (`items/morph/`)

The four morph refusals P1-P4 decided on CE's state at each morph (`morph_hooks.py` over `ratio_hooks.py`), 2026-12-17
00:51-01:02Z.
- **Refused by any of P1-P4: 0 [0]**; the 605 [801] and 589 [783] stand. 1,596 morphs; 732 gated (a faded-copy pair),
  14,323 pairs, every gated rate `smooth`.
- **P3 and P4 are a measured floor:** CE freezes a Wait with no time-based updater (scene.py:423-434), so a
  non-time-based updater does not run there; frozen Waits carrying one (not suspended): 4 [7] scenes, 54 Waits.
- The dry: `P1PosWrong` main-wrong (stroke off by 0.0145), `P1PosStroke1` main-right, the frozen-Wait counter 1/1/1 on
  `FrozenUpd`. Hook errors 0.
- Its compares are scalar (rate values, clamped alphas, a width and an opacity); none is NaN-equal, and none read a
  point array.

### Stale at play, and its re-check (`items/stale/`, `items/stale/recheck/`)

**The run** (V11's stale-at-play probe, `stale_hooks.py`, 01:03-01:13Z): at each play's entry every animation's
mobject family member with an updater is a subject; a forked child runs its own updaters at dt 0 (on the object itself)
and measures the move, stale above 1 px at 1080p. Paint is compared alpha-first, background stroke and sheen included.
Of 21,239 plays, 5 had a subject: 6 rows, 2 stale off-list, so OFF-LIST-STALE 1 [3]
(`ap1-u2c05-friction-springs|patch/2026-11-03-t195/scenes.py|S13_TwoKindsOfForce`, play 5, line 2835: a FadeIn of two
never-added Dots whose updaters at dt 0 move them 854 px and 142 px).

**The re-check** (`stale2_hooks.py` beside the same probe, 01:32-01:33Z, the 6 files behind the 5 probed plays, S13's
three files first). V11's finding: Animation.begin suspends only the play's mobject, while Animation.update_mobjects
keeps updating its copies (`starting_mobject`, `target_copy`), which `Mobject.copy` gives the subject's updaters. An
updater writing its argument refreshes each copy and CE draws the subject fresh; one writing a captured object
(always_redraw's `mob.become(func())`) leaves the copies stale. Per subject: each updater's writer kind (which object
changes when it is called on a deepcopy), and the drawn state against fresh (the same family after its own updaters at
dt 0, on the object itself) after the first frame, at the last in-play frame and at the frame after, NaN-equal and
alpha-first.

| predicate | rule | OFF-LIST-STALE |
|---|---|---|
| old | an off-list subject whose own updaters at dt 0 move it more than 1 px at the play's entry | 1 [3], 2 rows |
| corrected | an off-list subject drawn more than 1 px from fresh at the play's last in-play frame | **0 [0]** |

S13's rows (all three files): writer kind "argument" for both Dots, drawn 0 px at all three points. The other four
rows are fresh under both. The first frame is reported, not judged: it carries the animation's own in-flight change (a
FadeIn's scale), which a fresh state built by `become` lacks. The dry separates the classes: ArgWriter (S13's shape)
drawn 0 px, not stale; CapturedWriter and V11's Row and Grow (`v11_offscreen_classes.py`) captured, drawn 155 to 1,253
px at the last frame, stale.

- The run's point compare was a plain max, so a NaN coordinate would have read as "fresh"; its summary reclasses such a
  row as unmeasured (0 rows here). Its paint compare would have read a NaN as "same"; that is not recoverable from the
  kept rows, which hold only the boolean. The re-check is NaN-equal throughout.
- With the corrected predicate, the 605 [801] and 589 [783] stand.

### Nested co-write (`items/nc/`), measured (census mirror)

V3's census-mirror predicate (`nc_hooks.py`, 01:14-01:24Z): at each play's begin, every leaf with its real interval in
play time (a group's members through `anims_with_timings`, scaled by run_time / max_end_time); a pair of whole-style
writers is flagged where their families intersect, their intervals overlap by more than 1e-9 and one of them is nested
in a group below the play. Pairs of two top-level writers (the flat form, P1's own rule) and pairs with a points-only
writer are counted apart.
- **Flagged: 0 [0]**; of the 605: 0 [0]; of the 589: 0 [0]. Main is untranslated, so a flag would be unsplit.
- Counted apart: the flat form 3 [4] (605: 2 [3], 589: 2 [3]), 4 plays, 16 pairs; points-only 0.
- No pre-filter narrowed the 793: helper-built groups are visible only at run time, and no earlier record keeps
  per-play leaves for the whole set.
- amc10-u6c02-right-triangles S03_Triples (lines 310 and 314) is not in the 793: the census refuses it on exact, its
  first refusal MANIM_IDIOM:hooks (shape).
- **One admission verdict moved under the recorder:** apchem-u8c04-structure-strength-ph-pka|scenes.py|S01_Hook gains
  a PROPERTY_CONFLICT between two ChangeDecimalToValue leaves (play 11, points) that no other run of the mirror shows.
  Evident cause, not proved: P1 keys a sampled write by `id()` of each family member, ChangeDecimalToValue rebuilds its
  number's digit submobjects every frame, and the recorder's own references shift allocation, so a freed digit's id can
  come back as the other number's new digit. The scene has no flag either way, and the 605/589 come from item 5.
  **For later runs:** while a sampled write is keyed by `id()`, hold a reference to every sampled member for the play,
  so its id cannot be reused, or key by an identity that outlives the object.
- **PROPERTY_CONFLICT across the census** (`conflicts-check.md`, `conflicts_check.py`, read from census.jsonl, no run):
  it fires in 55 [74] scenes, 141 recorded pairs; none has a per-frame rebuilding class on either side (ChangeDecimalToValue,
  ChangingDecimal, ShowIncreasingSubsets, ShowSubmobjectsOneByOne, the letter-by-letter and cursor classes), and none an
  UpdateFromFunc. AD18's 5 [8] (refused by it alone) pair `.animate` with Indicate, FadeIn, Write or `.animate`, which
  interpolate members built at begin and keep them alive, so id reuse cannot make them. census.jsonl keeps the classes,
  play, frame and channels of each pair, not the member's id, so whether a member was made during the play is not
  recorded.

### The 605 and 589 lists (`items/lists/`)

The per-scene lists behind 605 [801] and 589 [783], one line per scene (`{"scene": "video|file|Scene", "files": n}`,
sorted), by `mklists.py`: the 793 [1,032] (census-verdicts.jsonl, exact == builds), less item 5's run-time mirror
refusals (ratio_summary.py's DECIDED on each scene's ratio line, P1's outcome() on its admit line), then less
refuse_lagged_glyphs (ratio_summary.lag_refused), the same logic the summaries use, loaded from them by AST. The totals
are asserted. `s605.jsonl` 605 lines, sha256 bb20e2c368f8cd7981c41ef6095a356c02609d4191bef75c65d56a6bbb8e36db;
`s589.jsonl` 589 lines, sha256 1f499979a45d8046885c7b2be079a887238a499b5dd2097d0b5442cb9a158477.

### Copies facts (`items/cp/`): copies facts recorder, CE-side; no SDK head

`cp_hooks.py` records CE's own facts inside Scene.play, 2026-12-17 02:07-02:18Z, origin/main db8e4943f; it decides
nothing. The facts are those V5's copies fallback reads (its 5b5a44630 rows, now superseded) and those V10 added; the head
V5 names decides its predicates on this record later. Per play over a carrier (a family member of a leaf's mobject or
target with updaters):
- each leaf's class, its nearest Manim class, and whether its class is Manim's or the scene's; rate facts (the class
  default or not, reversed), also for each enclosing group;
- the constructor arguments that differ from their defaults, with the channels each writes (a static map of CE's
  classes), and where those meet the channels the carriers' own updaters write (a sentinel probe);
- each carrier's kind, state and writes;
- three comparisons: all frames as written against every held mobject suspended; the first frame against the copies
  stripped of updaters with every rate forced to 0; and against the copies stripped with the rates as written.

Two more kinds of row are kept: resumes whose own updaters move the object (constant or follows), and an author's stops
of updaters (drawn, moved, follows, overwritten). Compares are NaN-equal at 1e-6.

Measured (census mirror); every scene here is in the 589 unless stated:
- **Plays over a carrier: 5 of 21,239, in 4 [6] scenes.**
- **All frames differ: 2 [4].** In both, CE updates the play's copies with the carrier's updaters, so the first frame
  differs too, with the rates forced to 0 or as written:
  - `S13_TwoKindsOfForce` (line 2835): a FadeIn(scale=0.4) of two never-added Dots whose updaters write translation,
    max 6.3 units. This is consistent with the stale re-check above, which found CE draws them fresh.
  - `S03_TwoParticleCM` (lines 232 and 234): a FadeIn of a Text whose updater writes translation, max 0.21.
- All frames equal: 2 [2]. These are the linalg-u3c01 `style.py:66` FadeOut of everything, whose only carrier is a
  ValueTracker that writes nothing drawn.
- None: author-defined leaf classes, arguments meeting a carrier's writes (the only differing argument is a FadeIn's
  `scale`), or single-frame plays.
- Resumes that move the object: 1 [1] (S03, from Animation.finish; it follows points).
- Author stops: 2 [3], of which 1 [2] is in the 589 (`calcab-u6c04 S07_SineArch` is not in the 605). Both are
  clear_updaters on a follow. At each check the stopped updaters would leave the object still; they follow points, and
  no later updater is attached.
- Hook errors: 0. Unmeasured comparisons: 0. Scenes past the per-scene caps: 0. The old spec rows' shapes (`fires`,
  `apart`, `counts` in `cp.jsonl`): none on this run.
- The dry (`cpdry.log`): P1's admit lines are identical with and without the recorder (34/34, ids normalised). It runs
  the 5b5a44630 rows as fact cases, plus one case per added fact (`FactAuthorQuiet`, `FactShiftOverTranslation`).

### M1b's per-scene rule (`items/m1b/`), measured (census mirror)

The measured head is c3/v5-m1b-r7 at 64d96ec8a (V5's mirror-spec.md): a baked scene is refused if any play, a group's
members each on its own, is (M) a morph or (R) a remover that is not the listed FadeOut. The next head narrows all six
served entries (add, fade_in, fade_out, set_value, set_fill, shift) to the exact subject classes their CE rows exercise
(C3's ruling). Counts under it are pending a mirror of that narrowing over the 793 (589 / 605 / rest); each leaf's
subject class, module, Manim MRO and family classes are kept in `m1b-scenes.jsonl.zst`, so that mirror runs offline.
Run 2026-12-17 03:03-03:15Z, origin/main db8e4943f; CE at 30 fps; the route is P1's exact-clock outcome()[3].
- **Route over the 793** (`m1b_routes.py`, from item 5's ratio.jsonl): bake 3 [5], traced 9 [14], no updater route
  781 [1,013]. The baked 3 [5] is the static floor 2 [3] (S10_YourTurn; regress-g2 G, Wait only) plus
  rescue-escalated-calcab-u4c01 S03_Velocity [2], outside the 605.
- **Hits: 2 [4]; in the 605 and the 589: 1 [2].** S10_YourTurn: first (M) TransformFromCopy at repair/scenes.py:1065,
  9 (M) plays, 0 (R). S03_Velocity: first (M) ReplacementTransform at repair/scenes.py:263, 6 (M) plays.
- **§4 CE-term split; main's frames not compared:** main right 1 [2], S10_YourTurn, whose updater reads no member of
  any played family (918 reads, both files agree); main wrong 0 [0]; not comparable 1 [2], S03_Velocity (main does not
  build it). **S10_YourTurn [2], inside the 589, is the single accepted AD14 loss so far**, under the per-scene rule
  that refuses whatever the updaters read; admitting it would need a read-set predicate the rule does not allow.
- Narrowing of the removal entry (lag, reverse, suspension, rate): 0 [0]. A FadeOut whose only departure is scale:
  13 [15] over the 793 (589: 9 [11]), 0 [0] baked, 0 [0] losses. Every baked scene with a play is already a hit, so no
  narrowing of the served list can add an M1b hit on this population.
- A CE fact: in CE 0.20.1 ShrinkToCenter is not a remover (is_remover() is False), so it is no (R) hit on CE's side.
- The dry (`m1bdry.log`): admit lines identical under admit-census, the leaf rider and the read rider (23/23, ids
  normalised); the spec's §6 rows read as designed. The read run first reached 1 of the 5 baked files (its pick used
  population.json's group key); item m1bx2 resumed it over all 5. `a5_hooks.py` is A's sketch, used here only as the
  read and phase recorder under `m1b_reads.py`.
- `run/m1b.jsonl.start` has a second line, 03:13:28Z: `item-m1b.sh` was replaced on the host while it ran (the pick
  fix), bash read on from its old offset and re-entered the m1b start, which resumed with nothing to run (`units 793,
  done 793, to run 0`). No unit was rerun or changed.

### The 30 fps caveat and the own-fps rerun (`items/fps/`)

Every census-family rider runs CE once per scene at 30 fps (admit.py's settle()), whatever the scene's own rate.
- **Which classes can move** (`classes.md`, a static read of P1's code): no decision in outcome() counts frames or
  compares frame numbers (frame indices are presence tests or sort keys for the first class), but the rider samples on
  the grid in three places: each leaf's write set at its first interpolate call past 0.25, 0.5 and 1 ([S]), the
  per-call unions over an updater's calls ([C]), and tvr_construct's 20-entry cap ([K]). Through them PROPERTY_CONFLICT,
  TIME_VARYING_READ, the admission clauses' dynamic fields, several traced and bake classes and the route can move.
- **Own fps** (`fps793.py`, a shape match on each video's render_commands.txt, the kept file's last full-render manim
  call; fps-map.json covers none of the 793): 30 for 349, 15 for 298, 60 for 142, 10 for 4; no source sets frame_rate.
- **Static exposure** (`fpsexp.py`, `exposure.md`, census.jsonl's admit lines): own fps not 30 and the 30 fps record
  carries an event in a frame-moving class, 8 [12] inside the 589, 0 [0] elsewhere (the updater scenes); not 0, so the
  793 were rerun.
- **The own-fps rerun** (2026-12-17 03:26:54-03:32:56Z, origin/main db8e4943f, width 8; `mkrfps.py`: item 5's ratio
  rider, admit-rfps.py b2a05401..., identical to item 5's admit-ratio.py but for settle()'s frame rate, taken from each
  unit's FPS; a smoke at 15, 30 and 60 fps halved, kept and doubled the play frame counts): census_summary.py on the
  own-fps record, compacted (`rfps-verdicts.jsonl`), against the 30 fps verdicts (`rfps_diff.py`, `diff.md`).
  **Nothing moves:** 0 [0] verdict, first-class or updater-path moves in each of exact, manim and a2; the 605 and the
  589 re-derive to 605 [801] and 589 [783] with no scene in or out (`s605-own-fps.jsonl`, `s589-own-fps.jsonl`); the
  route split (`routes-own-fps.jsonl`) is unchanged, bake 3 [5], traced 9 [14], none 781 [1,013]. The 30 fps census
  stands for the 793 at their own frame rates. Scenes outside the 793 were not rerun.

### M1b's play tuples and the copies recorder at own fps (`items/m1bf/`, `items/cpf/`)

C3 asked for the narrowing to be decided on own-fps traces. Both CE-side recorders were therefore rerun over the 793 at
each scene's own fps. `mkriderfps.py` builds the rider as before but takes settle()'s `config.frame_rate` from each
unit's FPS: fps793-map.json, and for the read rider's five files `fps793-files-map.json`. Both items started at
origin/main 2b85ce409. Neither recorder decides anything.

**M1b leaf facts and play tuples, measured (census mirror)** (queue item m1bf, 2026-12-17 03:38:28-03:44:53Z, exit 0).
The leaf rider ran at width 8 and the read rider at width 2 (admit-m1bf.py 6a2c55a2…, admit-m1bxf.py 5e40a35f…).
- **The hooks.** `m1b_hooks.py` here is the 30 fps hooks plus one play tuple per leaf: the play's class; the subject's
  exact-class tree (at most 400 nodes); the rate, and whether it is the class default; the author's constructor
  arguments, bound by signature (self, the mobject and methods left out); lag_ratio, reverse, suspension and run_time;
  the remover and introducer flags; and any methods. The narrowing is matched offline against the derived records of
  the head V5 names.
- **Admit lines** are identical to the own-fps rerun's (`rfps.jsonl`) for all 793, ids normalised.
- **M1b at 64d96ec8a's predicate** (`m1bf-summary.md`): every count is the one in the 30 fps section above. Against
  `items/m1b/summary.md` the only differences are the clock sentence and the order of two tied rows.
- **The tuples** (`tuples.jsonl.zst`, and `tuples.md` by route): 15,560 leaves of Add, FadeIn, FadeOut and
  _MethodAnimation in 759 scenes.
- **The dry** (`m1bdry.log`, 03:37Z): admit lines are identical under admit-census, the leaf rider and the read rider
  (23/23, ids normalised), and the leaf facts are identical between the two riders. The log ends with each dry case's
  tuples.

**Copies facts recorder, CE-side; no SDK head, at own fps** (queue item cpf, 03:47:19-03:53:21Z, width 8, exit 0, 793
units, admit-cpf.py 4bcc1fd0…).
- **The hooks.** `cp_hooks.py` here adds three facts to the 30 fps recorder:
  - for each leaf of a play over a carrier, the subject and target trees (exact classes, `*` on members with updaters,
    " (scene)" on the author's classes);
  - each carrier's index path in its tree;
  - at each author stop, the stopped object's tree.
- **The dry** (`cpdry.log`): admit lines are identical with and without the recorder (34/34, ids normalised).
- **The facts summary** (`cpf-facts-summary.md`): the same as `items/cp/summary.md` except for each play's frame count
  and the total number of plays. The comparisons, maxima, carriers, resumes and stops are the same.
- **Plays over a carrier:** the same 5 [6 leaves] in 4 [6] scenes as at 30 fps, and none at only one rate. Every
  carrier is the root of its subject's tree ([]).
- **The subject table for V5** (`cpf-subjects.md`): ValueTracker 2 [2], Dot 1 [3] and Text 1 [1], all inside the 589.
  The author stops are a VGroup of seven Circles, 1 [2] in the 589 (S10_YourTurn), and a Dot, 1 [1] in the rest
  (S07_SineArch).
- **Plays per scene** (`plays_by_rate.py`, `plays-by-rate.md`): 21,239 plays at 30 fps and 21,230 at own fps. 16 [16]
  scenes differ, and none of them has a play over a carrier.
  - Each of the 16 reads the scene clock (`renderer.time` or `self.time`) in its video's sources; the table lists the
    lines.
  - In the one read in full, calcab-u1c02's repair/beat.py:70, a helper waits until a narration time:
    `if t > self.renderer.time: self.wait(t - self.renderer.time)`. CE advances renderer.time one frame at a time, so
    how many such waits a scene plays depends on its frame rate.

**Tables rewritten from their records** (queue items regen-tables and regen-tables2, `items/regen-tables.sh`, no CE run).
- `exposure.md` and `cpf-subjects.md` now give each group its own column. The old two-column header made a Markdown
  renderer drop the 605 and rest cells.
- `m1bf-summary.md` now names the own-fps clock; its first write said 30 fps.
- Every .jsonl these scripts write came out unchanged, byte for byte.
- `m1b_summary.py` takes the clock from M1B_CLOCK, which defaults to 30 fps.

**Raw records.** Once C3 cleared them, they were deleted from palladion-cpu on 2026-12-17. Before each deletion, the
`.zst` on main was checked to decompress to the raw file's sha256:

| record | sha256 |
|---|---|
| m1bf.jsonl | 28236163… |
| m1bxf.jsonl | c9102dde… |
| tuples.jsonl | 5937df18… |
| m1bf-scenes.jsonl | cdabb6f1… |
| cpf.jsonl | c0f2575c… |
| `items/fps/`'s rfps.jsonl | ee5e9f8e… |

### A restoring remover inside a group (`items/rr/`), measured (census mirror), own fps

V3 asked, through V10, whether four scenes meet the shape of a group refusal proposed for C3's next row. The shape:
- one play holds a restoring remover nested in an AnimationGroup, LaggedStart or LaggedStartMap. A restoring remover
  is a FadeOut, ShowPassingFlash, FadeTransform, FadeTransformPieces or TransformMatchingShapes leaf, or a ChangeSpeed
  over one, whose is_remover() is True;
- its real interval ends before its group ends;
- and either (a) another leaf of the same group animates its subject or a member of its family after its end, or (b)
  the subject is used later, by a later play or by a later scene.add of it or of a group holding it.

CE restores such a subject at the group's clean-up.

**The recorder.** `rr_hooks.py`, built into admit-rr.py 07eb29ae… by `mkriderfps.py`, records each leaf at each play's
begin. Real intervals come from each group's anims_with_timings: group time is mapped back over the group's own real
interval through its rate_func (linear: scaled by interval / max_end_time), recursively. For each restoring remover it
records:
- its group chain and frames;
- the group's other leaves whose families meet its subject's and that run past its end;
- the first later play with such a leaf;
- every later author scene.add of a mobject whose family meets it.

Families are matched by ids, with every member held so no id is reused. `rr_summary.py` applies the shape as stated.

**The dry** (`rrdry.log`, 9 synthetic scenes):
- Admit lines are identical with and without the recorder (9/9, ids normalised).
- Each scene's record matches its stated expectation. Meeting: a sibling Indicate (a); a later FadeIn, a later
  VGroup add, a smooth-rated group and a LaggedStartMap member (b). Controls: no later use, ending with the group, a
  ShowPassingFlash of a copy.
- **A CE fact:** ChangeSpeed(FadeOut(a)).is_remover() is False in CE 0.20.1, while its FadeOut's is True. So a
  predicate that reads the leaf's own is_remover() never counts a ChangeSpeed over a remover; it has to read the
  wrapped animation's flag.

**The run.** Queue item rr, 2026-12-17 04:16:20-04:16:40Z, under the queue lock and the rows lock, origin/main
5b322e53a, width 4, exit 0.
- The pick is the kept file of each scene (`rr-pick.json`, from ratio-pick.json), each at its own fps.
- Admit lines are identical to the own-fps rerun's for all 4 (ids normalised).

**None of the four meets** (`rr-summary.md`). Each has restoring removers that end before their group: frames fall
in the gap, and the summary gives each interval and gap. But no sibling in the group, no other leaf of the play, no
later play and no later author add touches their subjects.

| scene | group | fps | removers ending before the group | (a) | (b) |
|---|---|---|---|---|---|
| quant-firms S10_OrderBook | 589 | 60 | 6 (L169, L171) | 0 | 0 |
| fin-quant-b S19_LiveTrading | 589 | 60 | 24 (L112 ×5 plays, L145 ×3) | 0 | 0 |
| calcab-u8c02 S03_UnitsOfArea | rest of the 793 | 30 | 3 (L351) | 0 | 0 |
| fin-quant-b S08_OrderBook | rest of the 793 | 60 | 6 (L206, L214) | 0 | 0 |

### PLAY_PAINT_ORDER's reach (`items/po/`), measured (census mirror), own fps

A head-independent recorder of CE's drawing order at each play (queue item po, origin/main 4aa0eb368, width 8, admit
lines 793/793 against the own-fps rerun), decided against warn_order at c3/v3-group-readd bbe6d0b67, with two tree
models (re-add at old slot, primary; re-add on top). The headline is under the named differences above;
`items/po/README.md` has every bucket, both models, the first three cases as sub-splits, CE's mechanisms per play, and
the grouped gap. A re-decide against V3's next head follows from these records, with no rerun.

### V3's Succession cut (`items/succ-cut/`), measured (census mirror), own fps

From the own-fps leaf records, no run: 1 [1] | 0 [0] | 7 [8] on every column. The 589's scene, ap1-u5c01
S08b_TheAnswer (scenes.py:1183), is unmeasured, likely main-wrong (V3). The predicate is from V3's grid commit
2d0a69212.

## Run

- **Host and settings:** palladion-cpu, `~/c1/c3-v10-m1/`, the pinned env of `~/c1/c3-v10-suspension/` (read
  only), jobs at nice 10, a fresh `PALLADION_RUNTIME_DIR` (mode 700), the one-minute load checked below 48 in the
  same command at each start.
- **Revision:** origin/main **9a8847dd8c347706a93fdafa227704cb6f6f717c** at the start. `run/census.jsonl.start`
  records each start, pause and width change. `run/census.jsonl.done` holds the exit code, `run/census.jsonl.log`
  one line per unit, and `run/census.jsonl.loads` the load every 20 s.

| step | UTC (2026-12-16) | load | width | units done |
|---|---|---|---|---|
| start | 16:45:34 | 0.23 | 8 | 0 |
| paused for main's host-alone BOLT slice | 18:37:46 | | | 3,603 |
| resumed | 19:26:18 | 1.21 | 8 | 3,603 |
| width change: load above 40 for 2 min during a gate | 19:47:57 | 36.85 | 8 → 4 | 4,108 |
| done, exit 0 | 19:57:19 | | 4 | 4,232 |

- **The 19:47:57 line in `run/census.jsonl.start`** says "paused … for a host-alone slot", but it was the width
  change: the stop script's wording is fixed.
- **Stops:** each one went by recorded pids, each checked against its command line first. Nothing of the run was
  left afterwards.
- **Unit lines:** 4,232, one per distinct scene, with no duplicates. Exit 0 for all but the one killed unit (-15).
- **Summarised on palladion-eng2**, single process at nice 10, from a copy of the record. The host was booked
  host-alone at the time. The copy had the same size as the original and passed zstd's checksum.

**Follow-up runs (2026-12-16, UTC).** These were queue items on palladion-cpu, each run whole under the host's queue
lock (`items/queue-item.sh`: no live host hold, a one-minute load below 48 checked in the same command) at nice 10,
in the same env. Each item's log is in `items/out/`.

| item | what | UTC | start load | origin/main | exit |
|---|---|---|---|---|---|
| 1 | the rerun batch: 13 census reruns, 61 bare-release runs | 20:52:29 – 20:53:54 | 1.16 | | 0 |
| 3 | dry checks; T/B/U, become scan, fade rows, label box | 21:41:24 – 21:48:00 | 30.73 | 7d49f32a9 | 0 |
| 3b | the dry checks after two fixes | 21:48:00 – 21:48:02 | 2.94 | | 0 |
| 4 | Unit A: 29 core, then 97 candidates, width 8 | 22:05:10 – 22:10:34 | 1.70 | 48924e21d | 0 |
| 5 dry | the ratio rider on 20 synthetic scenes and S10/S13 (the last of four tries) | 22:23:04 – 22:23:25 | 2.91 | b994b4e36 | 0 |
| 5 | the ratio rerun of the 793, width 4 with the load guard | 22:24:38 – 22:35:00 | 0.68 | b994b4e36 | 0 |
| lag split | `items/lag_split.py` over item 5's record and the sources | 22:36:12 | 1.99 | | 0 |

The built riders: admit-ratio.py 9174e12d…, admit-unita.py 42aca9e8…, admit-fp.py 24711902… (item 3b). Item 4's
inputs were V13's (unit_a.py 1db1c686…, core-pick.json 410734d1…, unchanged from cdb0118e2 to 777463c15). Item 5's
pick, ratio-pick.json (4cab478d…), is the 793.

**Env and parity.** The env is the one P1 ran: a 3-scene smoke of P1's scenes through this rider reproduced P1's
admit records, differing only in Python object ids, and S07's error byte for byte. The env manifest, sha256 of every
file, is on palladion-cpu in `~/c1/c3-v10-m1/manifest-*`:
- venv: 22,376 files, list sha256 5d8ddec1…;
- TinyTeX: 6,599 files, d47e1bfb…;
- reference set: 322,877 files, fb11839a….

**Kept on the host** (palladion-cpu `~/c1/c3-v10-m1/`):
- `census.jsonl`: 2,595,310,693 bytes, sha256 14974fde853f3f5ef85085916a41ccb2dc1af316fdcc07f7f247be77375c23af;
- the full `verdicts.jsonl` that `census_summary.py` writes: ef774890…;
- `pop/population.json`: abe64977…;
- `smoke.jsonl` and `smoke-plain.jsonl`;
- from the follow-ups: `census-rerun.jsonl`, `plain.jsonl`, `ratio.jsonl`, `unita-core.jsonl`, `unita-cand.jsonl`
  and `redraw-out/sites.jsonl`.

`pick.json` here is the census's pick, one entry per distinct scene (3b60f129…).

**Reproduce:**
1. `census_pick.py REF ../counts/glyphs_all.py pop`
2. `mkcensus.py ../p1/admit.py admit-census.py`
3. `start-census.sh census.jsonl 8 pop/pick.json REV`
4. `census_summary.py census.jsonl plain.jsonl pop/population.json ../p1/sum/scenes.json
   ../counts/glyphs_all/glyphs_all.jsonl ../p1/admit_summary.py sum`
5. `compact.py sum/verdicts.jsonl sum/census-verdicts.jsonl`

## Method

**Population.** The whole owner set, 4,232 distinct scenes [5,674 entries], as `../counts/glyphs_all.py` enumerates it:
- every class whose class chain in its file defines construct;
- in every `.py` file under each INDEX.md video's `source/`, with `media/` skipped.

`census_pick.py` executes that enumerator by AST, unchanged. It gave 4,232 [5,674] over 929 files and 333 videos, with
0 files unparsed. Distinct scenes are the union of copies.py's rules (i) and (ii), as glyphs_all.py unions them. Each
distinct scene keeps its latest copy, by copies.py's rule: the file's mtime in the reference set, ties broken patch/
over repair/ over the base file, then by path. That copy is the scene's one unit, run in its own process. Counts give
distinct scenes first, then in brackets every entry of the population with its copies.

**P1's part** is every distinct scene any of whose copies is one of P1's 557 updater-scene files: 432 [666 over the
whole set]. For 421 of the 432, the census runs the same copy P1 ran, and those carry the cross-check below.

**Predicate revision.** The mirror decides the SDK predicates of **b60c79f4b**, as P1's rider does
(`admit.py`'s `DECIDERS`). Nothing under `python/`, `cpp/` or `rust/` changed between b60c79f4b and the run's
origin/main (`git diff --stat b60c79f4b <rev> -- python cpp rust` is empty). So these are main's predicates at
the run, as far as the mirror reaches. The rider was not re-pointed.

**Rider and driver** (`mkcensus.py`, `drive-census.py`):
- **`admit-census.py`** is P1's `admit.py` (sha256 fb1ab830…) with one asserted replacement. `mkcensus.py` regenerates
  it byte for byte (1614d3f1…). A named scene is chosen among its module's own `manim.Scene` subclasses, whether it
  defines construct itself or inherits it from a class of its file. P1's units named only classes that define it
  themselves, and those select the same class either way. A named class that is not such a subclass gets an `absent`
  line saying why, and its verdict is `not-a-scene`.
- **`drive-census.py`** is P1's `drive-admit.py` with three changes:
  - a pick may name any copy of a file, not only the first file with its bytes, because a copy's data files are its
    own video's;
  - it is resumable: each unit's lines go out in one write and an fsync, and on restart a partial last line is cut and
    every unit with a unit line is skipped;
  - mode `plain` runs `plain.py`;
  - for the rerun batch only, `.jsonl` joins the data-file suffixes that `owner_set.shadow` links. This change lives
    in this driver only, not in `tests/parity/registration/owner_set.py`;
  - for the follow-ups: modes `ratio`, `fp` and `unita` run `admit-ratio.py`, `admit-fp.py` and `admit-unita.py`
    (FPS per unit from `FPS_MAP` in `fp`). Before each unit it holds on a live host hold, a `PAUSE` file, the load
    or the disk floor. With `WIDTH_GUARD=1` it drops to width 4 for good once the five-minute load passes 40, and a
    `WIDTH` file caps the width. The check and the start of a unit are one step under its lock.

**The follow-up code** is in `items/`:
- `queue-item.sh` and the `item*.sh` scripts, one per queue item;
- the riders' hooks and generators: `ratio_hooks.py` and `mkratio.py`; `fp_hooks.py`, `mkfp.py` and
  `become_diff.py` (item 6, the redraw fingerprints; tried dry in item 3);
- the summaries: `ratio_summary.py`, `lag_split.py` and `unit_a_runs.py`;
- the release-side rows: `fade_redraw.py`, `label_box.py` and `become_scan.py`;
- the dry scenes: `ratio_dry.py`, `fp_dry.py` and `become_diff_selftest.py`.

V13's `unit_a.py` (1db1c686…) is in its admission ledger, `2026-12-16-p1-c3-v13-admission/`, on V13's branch and not
yet on main. `redraw.py` is in `../redraw/`.

  Budgets are P1's: per unit, 5,400 s of processor and a 9,000 s deadline. The sandbox is P1's: `unshare -rn`, no
  network, no program but TeX.
- **`plain.py`** is the bare release. It keeps admit.py's guards, config (dry run, 1920x1080 at 30 fps) and raster stub,
  and none of its hooks.

**Verdicts** (`census_summary.py`). P1's `outcome()`, `fired()`, `ROWS` and held4's `judge` are taken by AST from
`../p1/admit_summary.py`, unchanged. Each distinct scene gets one of:
- **builds**: no mirrored refusal fires on its path.
- **refused**: refused, with its first class in build order (construct, then scene list, then updaters, then engine).
- **release-error**: the rider's run errors, and so does the bare release run of the same scene.
- **crash**: a rider or harness crash, on a line of its own and never folded into the others. Either:
  - the unit timed out, or exited leaving no record; or
  - the rider's run errors where the bare release completes.

  Its verdict under the SDK predicates is unknown.
- **not-a-scene**: the class is not one of its module's `manim.Scene` subclasses, so the release has no scene to run.

**Three columns, from the same records:**
- **exact**: `outcome(d, "default")`. Main's `Scene()` default is `frame_clock="exact"` (`timeline/scene.py:55`, the
  same at b60c79f4b). This is "builds today".
- **manim alone**: `outcome(d, "manim")`, `Scene(frame_clock="manim")`. It is the work list for the manim lowerings.
- **(a2) projected**, by C3's rule for (a2)'s generic fallback: on manim, a scene an SDK refusal stops is recompiled
  on exact. So a scene builds when it builds on manim, or is refused on manim and builds on exact; any other scene
  takes exact's first refusal. No refusal is kept out of the fallback: under the owner's AD18 ruling (2026-12-12,
  choice A), exact composes two animations of one object per property, as a named difference. The rule is
  approximate where a play-form scene would fall back through (a2)'s `clock_only` fallbacks to exact
  (c3/v3-play-form 7b7cecfcd), which are not modelled.
- **Shape S and PROPERTY_CONFLICT.** Shape S is two animations writing one object in one play.
  - On manim, its refusal `Compiler._f1_cowrites` (manim clock only, `timeline/compile.py`) is not mirrored. P1's
    `class_map.json` lists it as a lowering of compile.py.
  - The mirror's stand-in for S is PROPERTY_CONFLICT: two leaves of one play, overlapping in time, writing one aspect
    of one member. It refuses on both clocks.
  - So the mirror's exact column may still refuse some AD18 named-difference scenes through PROPERTY_CONFLICT. The
    scenes it fires on are named below, and those refused by it alone count as builds on exact, with the named
    difference counted beside them.

**What bounds the figures (from P1's README, which lists the rest).**
- **Lowerings and engine codes:** no lowering that compile.py does not implement is mirrored, and no engine code
  other than PROPERTY_CONFLICT.
- **Bake refusals not mirrored:** `_first_write`'s late first write, `_cuts`, `_refuse_unkeyed`, `_refuse_sdk_writes`,
  `_instant_between`, `_play`, BAKE_FIRST_SAMPLE_CONFLICT, and the callform refusals.
- **SDK model state:** not mirrored either.
- **Every column is an upper bound.** A scene that passes here meets none of the mirrored predicates, and the
  unmirrored ones can still refuse it.
- **Manim is the most inflated column, then (a2).** On the manim clock, the not-implemented lowerings are the
  dominant refusal: in K1's oracle census they rose from 4,669 refusals on exact to 23,294 on manim (the records in
  `../p2/`).
- **Shape-match classes:** a refusal decided by shape can be a false positive. Each column states the figure with every
  shape-match class switched off.

**Frame counts against the owner's final renders.** When Manim CE serves a play from its partial-movie cache,
`CairoRenderer.play` adds the play's run_time to `renderer.time` instead of advancing it by its frames' 1/30 s, so a
later cue wait can move by a frame. The owner's linalg-u1c02 S14 renders 1,090 frames, not the 1,091 of the plain
clock, and S02 and S03 are the same. The owner's render logs say which plays were served from the cache ("Using cached
data"). So any frame-count comparison against the owner's final renders reads those logs. The SDK does not emulate
this, and neither does this census, whose runs are dry runs with no cache.
