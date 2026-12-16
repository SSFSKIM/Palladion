# P2: refusal classes of the real SDK, admitted and measured against Manim CE 0.20.1

This is the real-SDK half of C3 V10's visibility measurement. The bar is root `I1`'s tolerance:
1 px at 1080p on exactly-defined values (135 px per unit at a frame height of 8, so 0.0074 units),
and visual equivalence for everything else.

The SDK is at main `b60c79f4b2afe792c97d384d2b0f03a6495f7ad6`; the runs are on the CPU build machine.

## Method

- **Taxonomy** (`classes.json`): every raise statement under `python/palladion/`, tests excluded,
  grouped by `file::function qualname::exception type[code | admission clause]`. Each site carries:
  - its admit form, or null with a reason;
  - the engine's registry codes of severity error, as `engine::pld-ir build::<CODE>`.

  A case's class comes from its exception, never from the message text:
  - the innermost traceback frame inside palladion, with its line normalised to the raise
    statement's first line;
  - the exception object's type, code and clause.

  A case counts as refused only where that frame is a raise statement; any other exception is an
  error. Verdicts are given per family (V10's mapping, `admit.family`).
- **Census** (`harness/census.py`): every case of each population is built the way the runner
  builds it (`to_wire(for_build=True)`, then `pld-ir build`).
  - A bake scene, which the runner's single run refuses with `BAKE_NEEDS_RUNNER`, is noted along
    with its cause. It is then built by both builder runs in one process, the route the bake tests
    take.
- **Admit switch** (`harness/switch.py`): a measurement switch kept in the harness. No SDK file
  changes.
  - At a class's raise sites the guard takes the path it protects: a line jump past the guard's
    block (or into its else branch), a jump to the enclosing loop's header, or a return of None
    from a function that the raise ends.
  - Every bypass is logged with the case.
  - A further refusal of the same family is admitted too, up to 6 rounds. Whatever stands after that
    is recorded as the case's result.
- **Values** (`harness/admit.py`): per frame, against the release's own records.
  - Grid: the x-centre of the written object and of `y`.
  - Updater-calls golden: per watched object, centre, width, height and whether it is drawn; the
    style columns are reported apart.
  - Oracle: presence and paint order per frame, plus each named object's box per frame.
    `harness/release_geo.py` is the oracle's release recorder with boxes added, run under the
    pinned Manim.
  - Scene-list goldens: presence and order at play boundaries only, since their records hold no
    geometry.
  - Each reader also records the signed SDK-minus-release x offset.
  - The SDK spelling of an oracle case carries no watched updater (`grammar.sdk_text`). The release
    recorder used for boxes (`release_geo.py`) therefore drops it too, via `ADMIT_NO_WATCH`. With the
    updater left in, every watched object drifts 0.1 units per second on the release side only.

- **Clocks.** Each population ran on the frame clock its scenes name, else on the SDK's default, which is the
  **exact** clock on main (`python/palladion/timeline/scene.py`, `Scene.__init__`, `frame_clock: str = "exact"`).
  - **exact**: the oracle (`tests/parity/oracle/adapter.py` `spell` defaulted to exact, and
    `populations._oracle` sets no clock), the grid (`release_grid.build_scene`, `Scene(fps=...)`), the scene-list
    goldens (`test_owners.Script`, `TL.Scene(fps=...)`), the authoring grid, S14 and the composed scenes.
  - **manim**: the updater-calls golden (`test_schedule_golden.scene`, `Scene(fps=FPS, frame_clock="manim")`).

  A play-form translation of a Manim script gets manim instead, under (a2) (`c3/v3-play-form`,
  `Scene._resolve_clock`, not landed): a scene that plays with `s.play`/`s.wait`, names no clock and holds no
  narration, elastic run time, `.at` or `.until`. The timeline form (`scene.timeline = ...`) stays on exact.

  So the oracle and grid readings below describe today's default and the `FRAME_CLOCK_FALLBACK` path. K1 reran them
  on Manim's clock at origin/main f304a1160 (same `python/` and `tests/parity` bytes as b60c79f4b; 2026-12-16):
  - the oracle's sample, its control and its census, with `adapter.set_clock("auto")`: manim, and exact only
    where the case pins an item;
  - the grid's sample, with `Scene`'s default set to manim.

  Each record names its `clock`, and the manim reading sits beside the exact one (`manim` in `results/*sample.json`,
  `results/grid_refuse_held_extra.jsonl` and `control/oracle_control.jsonl`; a column in `results/*tables.md`).
  The adapter's own default is now auto (`c3/v10-oracle-clock`).

Everything ran at nice 10 on `palladion-cpu`. Each job was started only below a one-minute load of 48,
checked in the same command (`harness/start.sh`), and each had its own runtime directory.

## The readers are checked on cases that build (`control/`)

| reader | cases that build | result |
|---|---|---|
| updater-calls golden | the 3 `follower:` cases | 0 px on every object and frame. As in `test_bake_parity`, they are built with `row9`, the release generator's writes. |
| scene-list goldens | 5 scenelist + 5 owners_manim | every boundary matches |
| oracle (boxes) | the 30 lowest seeds that build | see below |

For the oracle, 8 of the 30 cannot be read: 7 because listdiff does not lay out a pinned case, and 1
because the release refuses it. Of the 22 read:

- 10 are within tolerance, with an error of at most 3e-13 px;
- 12 are visibly different. These are the oracle's own trunk candidates: rows that already differ in
  presence, order or frame count, and v1-13, whose geometry differs by 67.5 px.

So a visible difference in an admitted oracle case cannot be pinned on the admitted class. Such cases
carry the verdict "oracle, not attributed".

All of the above is on the exact clock. On auto, 23 of the 30 resolve to manim and 7 (the pinned ones) stay on
exact, unreadable as before (`control/oracle_control.jsonl`, `manim`; per case in `../o12/README.md`):

- 9 are within tolerance (v1-56 is now refused);
- 3 are visibly different: v1-8, v1-19 and v1-60, all by O12's shape A;
- 10 are refused by name: 9 of the 12, plus v1-56;
- 1 is refused by the release too.

The other 9 of the 12 trunk candidates do not build on Manim's clock. Their differences are exact-clock shapes or
shapes the manim clock refuses by name (`../o12/`). One of them, v1-30, is refused by a nesting refusal that (a2) marks
`clock_only`, so a play-form translation of it falls back to the exact clock. The grid has no case that builds, so it has no control; its
reader is `release_grid.run`'s own value read.

**Signed offset.** The readers record the signed SDK-minus-release x offset. At value level it is
0 px: in the within-tolerance controls the median is 0.0 and |dx| < 1e-12 px. These populations draw
no text. The owner's 0.2–0.5 px leftward offset is therefore not in geometry values. It belongs to
rendering (a pixel-centre or rasterisation convention) or to glyph placement, neither of which this
measures.

## Census at b60c79f4b

| population | cases | builds | refused | rejected (engine) | error | not written |
|---|---:|---:|---:|---:|---:|---:|
| owner scene, SDK translation (S14_P14Solve; full and cut) | 2 | 0 | 1 | 1 | 0 | 0 |
| composed parity scene | 45 | 45 | 0 | 0 | 0 | 0 |
| scene-list golden `scenelist.json` | 524 | 132 | 93 | 20 | 0 | 279 |
| scene-list golden `owners_manim.json` | 528 | 246 | 245 | 37 | 0 | 0 |
| generated oracle (seeds 1–50000, plus 46 named, hand and golden cases), exact | 50046 | 23328 | 20973 | 3603 | 2142 | 0 |
| the same on auto: manim for 33960, exact for the 16086 that pin an item (K1, origin/main) | 50046 | 13159 | 33500 | 1245 | 2142 | 0 |
| release-parity grid | 2864 | 0 | 2864 | 0 | 0 | 0 |
| updater-calls golden | 44 | 3 | 41 | 0 | 0 | 0 |
| authoring grid | 1188 | 531 | 345 | 204 | 108 | 0 |

"Not written" counts scene-list cases that the SDK script form cannot spell: a `Transform`, a
replacement with its flag off, or such a step. "Error" counts exceptions not raised by an SDK raise
statement, mostly a constructor's `TypeError` on a spelling, which the oracle calls unspellable.

Each row is on the clock "Clocks" names (the updater-calls golden on manim, every other population on exact), except
the oracle's second row. On auto the oracle builds 13159, not 23328. The refusals that grow are Manim's clock's own:
- not-implemented in `timeline/compile.py`, 23294 (4669 on exact);
- `OrderRefused`, 1410;
- implicit add falls to 3930.

The engine's rejections drop to 1245. The per-family counts on auto are in `results/tally.json` (`families_manim`).
The family counts below are exact.

Three findings for C3:

- **S14 has no admit path.**
  - The full translation stops at a `Tex` that uses `\parbox` (`TypesetMeasureError`).
  - The registered cut fallback is rejected by the engine with `SCHEMA_MEMBER_UNIMPLEMENTED`: "a
    Glyph is bound to its item by the build's typeset stage, which has not typeset its parent by
    items (K9.b)".
  - Neither guard has a drawing path behind it that a Python switch can take.
- **No admission clause reaches a user on the runner's route.** An updater the admission refuses makes
  the scene a bake scene. The grid's refusals (`PINS`: clauses 1 and 5) therefore surface as the
  bake's `_Loop._refuse_held` (2601 cases) and `BAKE_ANIMATED_READ`. The single-run runner refuses
  such a scene with `BAKE_NEEDS_RUNNER` (noted per case); the census builds it with both builder runs.
- **The composed parity scenes all build**, so no refusal class reaches them.

## Verdict per family

`results/tables.md` has the full table: per family, the counts per population, the fine classes and
each sampled case. `results/stacked_*` is the stacked pass: where another family's refusal stands after
admission, that one is admitted too (at most three families). Each such reading names the families it
also admitted. The sample is 159 cases, plus 10 extra grid cases (`results/grid_refuse_held_extra.jsonl`).

Each verdict is first on the clock its population ran on (oracle and grid: exact). "On manim" is the same sampled
cases rebuilt by K1 on Manim's clock, the oracle's on auto, so a pinned case stays exact. It is the plain pass unless
it says stacked.

| family | cases | verdict |
|---|---:|---|
| implicit add (`presence.never_on_screen`, ValueError) | 8643 | visibly different in oracle cases only (presence on most frames), not attributed; 4 of 10 cannot be read. On manim (6 manim, 4 exact): 1 within tolerance, 1 visibly different (oracle, not attributed), 4 refused by another family, 4 cannot be read |
| not-implemented `timeline/compile.py` | 4673 | 7 of 10 stay refused: 3 by `_f1_cowrites`, whose raise ends a loop in a function that returns a value; the rest by another family. The 2 read differ visibly (oracle, not attributed). On manim: 7 stay refused, 1 cannot be read, none differs |
| bake `_Loop._refuse_held` (UpdaterRefused) | 2604 | On exact, **visibly different**: of 20 cases (17 grid across every stem, 3 updater-calls), 16 differ by 135–540 px in x, the SDK ahead of the release. 1 is within tolerance in x but its stroke width differs by 0.1 (style). 3 stay refused (`_Loop._calls` twice, `BAKE_ANIMATED_READ` once; the updater-calls 3, already on manim). **On manim** (the 17 grid cases): the difference is gone. 11 are within tolerance at 0 px; 2 stay refused by `_Loop._calls`; 4 are refused by the manim clock's nesting refusal (`LaggedStart` holding an `AnimationGroup`, which (a2) marks `clock_only`, so a play-form translation falls back to exact and its 202.5 px). The grid is written in the timeline form, which stays on exact under (a2) |
| engine `PROPERTY_CONFLICT` | 3277 | no admit path (C++ engine) |
| idiom (MANIM_IDIOM) | 1551 | no admit path |
| `TIME_VARYING_READ` | 1283 | no admit path, found by switching: 10 of 10 then fail in `expr._EvalRules.__missing__`, since nothing computes the read |
| not-implemented `animation/creation.py` | 1138 | mostly masked by implicit add and `PROPERTY_CONFLICT`; 1 read, visibly different (oracle, not attributed). On manim: 9 stay refused, 1 cannot be read |
| not-implemented `morph/fade.py` | 1059 | 5 of 10 stay refused at a second site in `check_copied` that the switch cannot take; 1 read, visibly different (oracle, not attributed). On manim: 9 stay refused, 1 cannot be read |
| not-implemented `morph/morphing.py` | 1041 | 7 read: 2 within tolerance (0 px), 5 visibly different (oracle, not attributed). On manim: 2 within tolerance, 7 stay refused (Manim's clock's own refusals), 1 cannot be read |
| TypeError `Compiler.succession` | 851 | stays refused: `_Emitter.kind` stands. Stacked, it fails with a `KeyError` in `_Emitter.kind`, so nothing draws |
| not-implemented `timeline/composition.py` | 735 | mostly masked; 1 read, visibly different (oracle, not attributed). On manim: 9 stay refused, 1 cannot be read |
| scene-list `ModelStopped` | 232 | 4 read, visibly different (oracle, not attributed); 4 cannot be read. On manim: 6 stay refused, 4 cannot be read |
| ValueError `_check_frame_clock` | 152 | an exact-clock refusal (it names `Scene(frame_clock="manim")` as the remedy). It stays refused by `_refuse_held`. Stacked with it, all 10 are visibly different (135–270 px), and `_refuse_held` alone already gives that difference. On manim it does not fire: stacked, all 10 are within tolerance (0 px) |
| `BAKE_ANIMATED_READ` | 114 | no admit path, found by switching: `RUNTIME_INPUT_READ` stands next; stacked, the read has no value (`KeyError`) |
| TypeError `FadeTransform.__init__` | 95 | 2 read, visibly different (oracle, not attributed). On manim: 4 stay refused, 1 cannot be read |
| ValueError `ReplacementTransform.__init__` (`remover=True`) | 78 | the release refuses too (2 of 2 read: "Could not find … in scene"). On manim all 5 stay refused by Manim's clock's own refusals, before the release's comparison |
| TypeError `TransformMatchingShapes.__init__` | 72 | no admit path: `MANIM_IDIOM` stands after admission |
| scene-list `OwnerRefused` | 35 | the switch cannot take it: the raise ends a loop in `owners.refuse`, which returns a value |
| `updater-refused:_refuse_frame_clock` | 16 | the switch cannot take it, for the same reason |
| `updater-refused:_Loop._calls` | 14 | no admit path (live play copies: a bake does not draw them yet) |
| ValueError `_Emitter.kind` | 13 | the switch cannot take it, for the same reason |
| `updater-refused:_refuse_return` | 3 | stays refused by `_refuse_held`. Stacked: 2 visibly different (175–203 px); 1 within in x but its stroke width differs by 1.3 (style). On manim (plain and stacked): all 3 stay refused, by `_Loop._calls` |
| not-implemented `timeline/presence.py` | 3 | the switch cannot take it, for the same reason |
| ValueError `morph/family.py` `tree.walk` | 2 | stays refused; stacked, 1 is within tolerance (presence at boundaries only) |
| scene-list `OrderRefused` | 1 | stays refused (another family) |
| engine `EXPR_READ_CYCLE`, `SCHEMA_MEMBER_UNIMPLEMENTED`, `AMBIGUOUS_PREDECESSOR`, `PACKAGE_INVALID` | 324, 163, 61, 40 | no admit path (C++ engine) |
| `TypesetMeasureError` (S14) | 1 | no admit path |

Ten families are not sampled. Each is reached only in the authoring grid, whose release record holds
only booleans (`ok` or the exception, `changes`, `rests`) and no values:

- `SUBJECT_GEOMETRY_UNAVAILABLE` (38);
- not-implemented in `mobject/handle.py` (28), `animation/_warp.py` (18), `animation/_direct.py` (14),
  `animation/reveal.py` (12), `morph/matching.py` (4), `animation/specialized.py` (2),
  `mobject/lowering.py` (1) and `animation/dashed_reveal.py` (1);
- `AttributeError` `Node._prop` (1).

`ChangeDecimalToValue` and `ChangingDecimal` (17 each) are authoring-only as well. They are argument
errors in `tex/changing.py`.

**Style.** Value readings do not settle colour, opacity or stroke. The only style difference seen is
the grid's stroke cases admitted through `_refuse_held` or `_refuse_return`: a stroke width off by
0.1–1.3, on exact; on manim those cases are refused (`_Loop._calls`). The updater-calls style columns were never
read on an admitted case, because none was admitted.

## What is not measured, and why

- **Engine rejections** (3603 oracle, 204 authoring, 57 scene-list, 1 S14). The check is in C++;
  measuring it would need an engine build with the check off.
- **Guards whose raise ends a loop in a function that returns a value** (`owners.refuse`,
  `_refuse_frame_clock`, `_Emitter.kind`, `presence.presence`, `_f1_cowrites`). The harness switch
  has no path to take there; the next step is an environment flag on the scratch branch.
- **Pinned oracle cases.** listdiff does not lay them out, so their presence and boxes cannot be read
  (`unreadable` in the tables).
- **Attribution for oracle cases.** The oracle's trunk baseline differs visibly in 12 of 22 cases
  that build on exact (3 of 12 read on auto, all O12's shape A). A visible difference after admission is reported,
  not attributed.
- **The authoring-only families** listed above.

## Raw outputs

Raw outputs listed by sha256 in `raw.sha256`, not committed:

- the census, 55,241 records, 20.7 MB;
- the oracle release records with boxes, 5.9 MB;
- the control's release records;
- both admit passes, raw. `results/sample.json` and `results/stacked_sample.json` hold the same
  records with their verdicts, each with its `clock` and the manim reading (`manim`).
- K1's manim census of the oracle (`../o12/raw.sha256`, `k1/`). K1's admit outputs are committed in
  `../o12/results/manim/`.

## Files

- `classes.json`: the taxonomy (1006 SDK classes, 87 engine codes; compact JSON).
- `harness/`: the census, the switch, the readers, the picker and the summariser.
- `tools/`: the inventory, the site shapes and the taxonomy builder.
- `results/`: the tally, the tables and the samples.
- `control/`: the readers' checks.
