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

K1's estimate of how many of the passing scenes those refusals would take, by a static shape match over the 792
[1,031] scenes that pass on exact: **at least 5 [7], probably about 9 [11], and at most about 362 [459]** under a
trigger-based bound. The sources it matched are the MacBook reference copy, where 778 [1,017] of the 792 were found;
the other 14 are uncounted. 745 [983] reach a lowering check at all.
- Both low tiers are morph-opacity refusals (morphing `_check_as`).
- Most of the upper bound is the one trigger a static match cannot read: the opacity-ratio check across morph ends
  whose node opacities differ.
- Strict hits: amc10-u3c02 S16_SystemsRules, amc10-u4c02 S03_WhyMultiply, apchem-u1c02 S06_CountTheAtoms,
  apchem-u4c05 S03_ElectronsMove, calcab-u6c03 S06_FTC1.
- The medium tier adds four ReplacementTransform plays with a FadeOut beside them: pilot-holdb-u3c01 S03_Derive,
  pilot-spot55f-u3c01-k2 S03_Derivation, pilot-spot55g-u3c01 S03_KineticEnergyEmerges, pilot-walkc-u9c01
  S08_IdealGasLaw.

K1's matches by trigger family (shape match, scenes [files]):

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
`sum/census-verdicts.jsonl` has every scene's verdict on each column. 75 [92] scenes have no settled verdict yet:
- 73 [90] whose rider run errored, waiting for the bare release's check;
- 1 rider crash;
- 1 harness crash.

The rerun batch below settles them. Coverage is shown as a range: the unsettled scenes counted as not building, then
as building.

| column | passes the mirrored refusals | with AD18's named difference | coverage, low – high |
|---|---|---|---|
| **exact**, "builds today" (`Scene()`, main's default) | 792 [1,031] | 797 [1,039] (+5 [8]) | 797 [1,039] – 872 [1,131] of 4,232 [5,674] (18.8–20.6%) |
| **manim alone**, the work list for the manim lowerings | 783 [1,017] | – | 783 [1,017] – 858 [1,109] |
| **(a2) projected**: manim builds 783 [1,017], plus 9 [14] by fallback to exact | 792 [1,031] | 797 [1,039] | 797 [1,039] – 872 [1,131] |

- **P1's part (432 [666]) builds on no column.** All the scenes that pass come from the other 3,800 [5,008].
- **With every shape-match class switched off,** exact passes 1,223 [1,616] and manim 1,207 [1,593].
- **Verdicts on exact:**
  - refused 3,365 [4,551];
  - no release error is confirmed yet: 73 [90] are unconfirmed;
  - rider crash 1 [1]: apchem-u5c01 S07_TempCatalyst;
  - harness crash 1 [1]: regress-g2-w7-eval934 S09_Payoff. The run's 19:47Z width change killed it, but its unit
    line was written, so the run did not redo it.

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
- **Not run yet:** the expression form's reach, from redraw.py's T/B/U split over the whole set, is queued.

**The cumulative lift ladder** (`sum/ladder.md`, `ladder.py`). Each rung switches off more classes, cumulatively, and
counts the scenes that then pass every mirrored refusal, an upper bound on SDK builds at every rung. The ladder covers
the 4,157 [5,582] scenes with a record and no error.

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

**Own frame rate of the always_redraw scenes** (`sum/own-fps.md`, `own_fps.py`, a shape match). The rate is read from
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
build, on 5 [6]. The record does not say whether become was called inside an updater; that source scan is queued.

**Glyph-to-glyph morph scenes by verdict, on exact** (`../counts/glyphs_all.jsonl`, a shape match; [files] counts the
copies that have such a morph):

| verdict | whole | indexed | either |
|---|---|---|---|
| builds | 173 [217] | 41 [48] | 206 [257] |
| refused | 876 [1,119] | 182 [237] | 976 [1,254] |
| unconfirmed release error | 16 [19] | 1 [2] | 16 [19] |
| crash | 1 [1] | 0 [0] | 1 [1] |
| all | 1,066 [1,356] | 224 [287] | 1,199 [1,531] |

On manim alone, 204 [255] build. (a2) equals exact.

**Cross-check against P1.** For the 421 scenes where the census ran the copy P1 ran, verdict and first class were
compared on both clocks.

| | scenes | why |
|---|---|---|
| agree | 420 | |
| differ | 1 (apchem-u5c01 S07_TempCatalyst) | P1 counted a release error. The census reruns every rider error through `plain.py`, the bare release, which completes this scene, so it is a rider crash. P1's record is corrected in place. |

**Unsettled scenes (the rerun batch, after the host-alone slots).**
- **48 rider-run errors, for `plain.py`:** S07 (done: a rider crash), ClearanceError 16, os._exit from the owner's
  own checks 15, KeyError 12, AttributeError 2, and one each of NotImplementedError, ValueError and FileNotFoundError.
  The KeyErrors are mostly base classes such as `Beat` and `PoseBeat`, whose construct reads a subclass's key.
- **26 module errors:**
  - precalc-unit-circle-voice36rnn, 12 scenes: a harness gap. `owner_set.shadow` links no `.jsonl` data file, and
    these scenes read `audio/beats.jsonl`. The rerun adds `.jsonl` to the linked suffixes in `drive-census.py` only.
  - pilot1-noplugin-alg1-slope-as-rate, 13 scenes: a gap in the reference set, not a rider crash.
    `audio/durations.json` is not in the reference set.
  - regress-g2-w5-eval928 `prof/p3d.py` `P`, 1 scene: a profiling script that reads `sys.argv` as an integer. Its
    class chain defines construct, so it is in the population. It is named here as a non-scene.
- **1 unit killed by the width change:** regress-g2-w7-eval934 S09_Payoff.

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
- `smoke.jsonl` and `smoke-plain.jsonl`.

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
    in this driver only, not in `tests/parity/registration/owner_set.py`.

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
