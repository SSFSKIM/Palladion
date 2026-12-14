# The lift: presence follows the release's add at a play's begin (V3; design note, no code)

**What is wrong on trunk.** At a play's begin the pinned release puts on its scene list the mobject of every
animation that is not already in the scene's family (`Scene.add_mobjects_from_animations`; introducers through
`_setup_scene`). Presence (`AD5`) builds visibility and order from each play's declarations and models none of
this. So a remover whose subject nothing showed draws nothing (the closed silent-remover head: 64 of 779 corpus
cases, 172 natives that build); so does an `Indicate` of something removed earlier; a group's play leaves its
members where they were; and an `Indicate` of what nothing showed is refused as "never on screen" (20 cases).

**The finding that shapes this note.** The cure is already designed and built: it is `AD17`'s stage C, the
model's arm selected in every scene the model decides. `AD17` decided on 2026-12-11 that the picture follows the
scene-list model rather than gaining Manim's rules one at a time, and the model ports
`add_mobjects_from_animations` already. Run today through the test arm (`arms.MODEL`), that arm draws the
release's picture on every shape below that builds, and moves no recorded case from right to wrong. So the lift
adds no rule to the tree's presence. It is stage B' (today's ranks written to `PaintRank`), then stage C. A
one-`Add` remedy, or a tree rule for removers, would be the rule-at-a-time route `AD17` rejected, and three reads
showed it is not the release's picture in general.

## Release facts (pinned Manim, 10 fps: `release_adds.py`, `.json`, `.summary`)

Each run records, at every frame, the drawn named leaves in paint order with their stroke opacity. `bys` is on
screen before the timeline.

- **L1. The begin adds it on top.** A non-introducer's mobject that is not in the scene's family is appended at its
  play's begin, above everything on screen, and drawn through the play; a remover takes it off at the end.
  Runs: `first` (`FadeOut` of a never-shown `a`: `bys a` from the play's first frame, `a` at 1.0 to 0.011, then
  `bys`); `whole`, `alone`, `uncreate`, `fadetransform` (`a` fades, `t` after); `same_play` (`a` above `x y`).
- **L2. What is on stays where it is.** An object already in the family is not moved (`on_already`: `x y z`
  after `Indicate(x)`). An introducer of an object on screen does not move it (`intro_on`: `x` stays below `y`).
- **L3. An owner or group is added whole, and lifts its members.** Members already on the list leave their
  places and paint with the added mobject. Runs: `partly` (`p` on below `x`; `FadeOut(VGroup(p, q))` draws
  `x p q`); `group_lift` (`AnimationGroup(Indicate(x), Indicate(y))` over `x y z` gives `z x y`);
  `member_then_owner`.
- **L4. Inside a group, the group's play adds it.** A `Succession`, `AnimationGroup` or `LaggedStart` has a group
  of its members' mobjects as its own, added at the play's begin. So a nested remover's subject is on from the
  containing play's begin, not from its member's start. Runs: `succession` (`Succession(Wait(.5), FadeOut(a))`:
  `a` drawn from frame 0); `lagged` (`a` and `b` both from frame 0).
- **L5. A removed object acted on again comes back on top and stays.** `readd`: after `FadeOut(x)`,
  `Indicate(x)` draws `y x`, and `x` is still on after the play.
- **L6. An earlier play's add holds until a removal.** Runs: `earlier`; `owner_then_member` (`Indicate(g)` then
  `FadeOut(p)` leaves `q` on).
- **L7. `TransformFromCopy(a, t)`'s mobject is the target.** `from_copy`: `t` is drawn from the begin, and `a`
  never is.

## The SDK today against the model's arm (`sdk_adds.py`, `.json`, `.summary`; the same shapes, built by pld-ir)

The default arm misses every fact above that puts something on:
- it draws nothing of `a`, `p`, `q` in `first`, `earlier`, `whole`, `alone`, `succession`, `lagged`, `uncreate`,
  `same_play` and `member_then_owner`;
- in `partly` it draws `p` but not `q`, and below `x`;
- in `readd`, `x` stays off;
- `group_lift` keeps `x y z`;
- it refuses `owner_then_member` as "never on screen".

The model's arm equals the release's presence and paint order on 16 of the 17 shapes, frame by frame. Timings
differ only where the two scripts chose different run times. `from_copy` is refused on both arms by an existing
refusal ("a morph's source and target are nodes of this scene"), and it is not this note's.

## What the head is

1. **B' (`AD17`'s stage, `V3`).** The model's order writer stops folding ranks into `z_index`
   (`arms.provisional_z_rank`) and writes `PaintRank` (#271). That retires the refusal of an expression
   `z_index`. Two rank steps of one node at edges that solve to one frame must not overlap as clips (the
   provisional writer's known fault). It changes no picture, which the head shows by the supported examples'
   frames.
2. **C.** `Compiler(arm=...)` defaults to the model's arm, so `_model_presence` draws every decided scene. A scene
   the model stops on is drawn by today's tree code throughout, byte-equal (`AD17` binding 2). The model is
   unchanged.

## What decides paint order

The model's lists at each play boundary: the scene list and then the foreground, flattened, each object at its
last place. That gives L1–L5 by construction. An object an earlier play added keeps its place through later
plays (L2). It moves only:
- by `scene.add` or a bring-to-front, as today;
- by a re-add after its removal (L5);
- by an owner's or a group's add that lifts it (L3).

Nodes the model has no name for (a morph's node, a fade's copy, matched pieces) are placed directly after the node
whose slot they take, else on top (`_model_order`). Below an owner's node, order stays today's, a named difference
(`AD17` binding 1).

## Each route (`census_model.py`, `ratchet_arms.py`, at 28919d1e5)

- **Solved route** (the default with a solver). The model orders events by the tree, then the windows, then the
  solve (the solve-orders page). Decided: 58 of the 64 corpus cases and 141 of the 186 flagged natives.
- **Windows route** (no solver). The same 58: the corpus timelines are root `Sequential`s. Over the ratchet, 4 fewer
  cases move to a match than on the solved route (260 against 264): an order the solve would give is a stop here.
- **`frame_clock="manim"`.** No solve is read, so orders come from the tree and windows alone. 21 of the 64 are
  refused before presence by the option's own refusals (two writers of one object in one play, a `Succession`
  member that is not last); 42 are decided and 1 stops (padding). *Not run: an engine build of the model's arm
  under the option.* The head's tests take one shape per fact under the option too.

## What it opens (counts over 28919d1e5's code; release records where a case has one)

**The ratchet** (`listdiff`, 773 readable recorded cases, default arm then the model's arm):
- 264 move from differing to matching;
- 17 move from refused to matching (the older refusal's cases, below);
- 136 match on both arms;
- 338 are refused on both arms, unchanged;
- 18 differ on both arms with the same causes, and every one is a stop scene;
- **none moves from matching to differing**: that is `AD17`'s forbidden move.

**The silent remover's 64 corpus cases.** 58 are decided, and each decided case the ratchet reads matches. By
shape:

| Shape | Decided |
|---|---|
| plain | 18 of 19 |
| member of a root `Parallel` | 15 of 15 |
| nested deeper | 14 of 19 |
| partly shown | 11 of 11 |

Two decided cases stay refused, with a true reason, by "a morph's source and target are nodes of this scene". Six
stop and stay silent; the stop rule logs them and does not refuse them:
- gen0446, own0198 and own0715: "Could not find … in scene". The release raises, so there is no picture to equal.
- gen0468: a play breaks apart `TransformMatchingShapes`' internal groups.
- gen0484: padding.
- own0601: on one frame a begin is taken before an end.

**Natives** (186 flagged: 172 that build and 14 refused). 141 are decided: 115 of 157 nested deeper and 26 of 29
partly shown. 45 stop:
- 30 take a begin before an end on one frame (`AD18` retires that stop);
- 7 hit "Could not find";
- 4 break apart a matching transform's groups;
- 4 hit padding.

Natives have no release record, so the head's census of the two verdicts (`AD17` proof part 3) is what judges
them.

**The older "never on screen" refusal** (20 cases: `Indicate` 17, `AnimationGroup` 3).
- 17 build and match the release on the model's arm (14 `Indicate`, 3 `AnimationGroup`): the arm attaches what it
  draws, so the check finds it on screen.
- own0065 is decided and then refused later by the morph-source refusal.
- gen0484 (padding) and own0768 (a `Succession` holding a `Succession`) stop. They keep the refusal, whose facts
  stay true there, since the tree never shows the subject.

**Stays as it is, by name.** A remover of a never-shown subject in a stop scene stays silent (6 corpus cases, 45
natives). It is cured as each stop's own head lands: the one-frame orders by `AD18`, padding by the alignment port.

## Tests the head adds or moves

- **One per release fact.** L1 to L6 as built frames against a committed record of `release_adds.json` (the
  record convention of `silent_remover_manim.py`, kept beside the tests, which never import Manim). Each test
  compares presence and order per frame and the subject's stroke opacity at the first, middle and last frames of
  its play. One test per route (solved, windows, the option) on `first` and `succession`. L7 is a refusal on both
  arms, so it gets no test here.
- **Ratchet.** `listdiff_residue.json` and `listdiff_windows.json` lose the 264 (260) and 17 entries, written by
  the ratchet's writer. `base_outcomes.json` moves 17 cases from refused to built, plus every decided case whose
  picture changes. Those are listed in its `moved` with their causes.
- **Re-pins.** A test that pinned trunk's picture is re-pinned only against a release run (`AD17` proof part 5).
  Two of the five supported examples are decided; any moved frame is declared before the slot and shown right.
  V5's four expected failures for the add rule (#252) come off under V5's leave.
  `test_composition.py::test_hiding_a_part_of_an_owner_never_on_screen…` is re-read: an author's `Hide` is a
  native, and its expectation may move.

## The ledger directory filed with this head (proposed: `docs/doperpowers/ledgers/2026-12-12-p1-c3-v3-lift/`)

The aim is that issue #2's figures can be checked from the repository. Nothing from the Manim reference set goes
in; every file runs from a checkout's root, with pld-ir found as `solve.tool()` finds it.

| File (from) | Scrub |
|---|---|
| `census-report.md`, `refined.py`, `refined.jsonl`, `fine-corpus-by-class.json`, `fine-corpus-names.json` (`scratch/sr-census/`) | `refined.py`:13, the worktree path |
| `probe/{case,probe,probe2,remedy}.py` (same place) | pld-ir and worktree paths (`case.py`:8-9, `probe*.py`:5, `remedy.py`:6) |
| `shapes.py`, `shapes.json` (`scratch/sr-release/`): the 19/15/19/11 and the natives' 143/29 | none |
| `silent_remover_manim.py`, `.json` (0de058cc2's tests directory); `manim_side.py`, `manim.json`, `sdk_side.py`, `sdk.json`, `compare.txt` | none |
| `gen0434_release.py`, `.out` | tqdm progress bars in `.out` |
| `chains.py`, `chains.json` | temporary-directory paths in `chains.json`, to `<tmp>` |
| this directory's `NOTE.md`, `release_adds.*`, `sdk_adds.*`, `census_model.*`, `ratchet_arms*.*`, `summarize_*.py` | `census_model.json` (27 site paths, to repo-relative) |

- **Left out.** The whole-suite plugin outputs (`hits-*.jsonl`, `counts-*.jsonl`: 4 MB, host paths). No figure on
  #2 rests on them; the census report quotes their totals.
- **The third read's cases.** No file holds them; they exist only in the reader's account. The head writes its
  four kinds as scenes. The first (an earlier play's subject is a member of the removed owner) is here as
  `member_then_owner` and `owner_then_member`, and the model's arm equals the release on both. The other three (a
  `Remove` or a replacement in between, `TransformFromCopy`'s source, a remover whose interval holds no frame) were
  not run.

## Open questions for C3

1. Is the lift `AD17`'s B' and then C, as this note argues, rather than a rule in the tree's presence?
   Recommended: yes, since `AD17` already decided this, and the arm is measured above.
2. Should the one-`Add` remedy text in the closed head's tests be dropped for good? Recommended: yes, since with C
   the author writes nothing.
3. Under the option, is C's engine build a precondition of the head or a test in it? Recommended: a test in it,
   one shape per fact.
4. Do the 6 silent stop scenes go on #2 as a line of their own after C lands? Recommended: yes, keyed to the stop
   that leaves each one silent.

---

**V3's review (2026-12-12).** The ratchet counts are recounted from `ratchet_arms.json`. Solved route: 338
refused on both arms, 264 differs to match, 136 match on both, 18 differ on both, 17 refused to match. Windows
route: 260 differs to match and 22 differ on both, the rest the same. Neither route has a pair going from match
to differs. `AD17`'s stage A is `V3`'s #280 on trunk, so stages B' and C are `V3`'s heads by the composite's
`AD17` section. This note asks for no new decision about the route; what it adds is the measurement and the
release facts L1–L7 that stage C's proof cites.
