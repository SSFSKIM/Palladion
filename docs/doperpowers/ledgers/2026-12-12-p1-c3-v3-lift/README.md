# The lift: presence follows the release's add at a play's begin (C3 `AD17` stage C)

This directory lets issue #2's figures for the silent remover and the lift be checked from a
checkout. `NOTE.md` is the design note: the release facts L1–L7, the census, and the ratchet
read before C. Its tables name the files here. Every script runs from a checkout's root under
`tools/env`, and finds pld-ir as `solve.tool()` finds it. Nothing here comes from the Manim
reference set. A `*_manim.py`, `release_adds.py`, `family_slot.py` or `gen0434_release.py`
runs under the pinned Manim interpreter, and the tests never import Manim.

| Files | What they hold |
|---|---|
| `census-report.md`, `refined.py`, `refined.jsonl`, `fine-corpus-*.json`, `probe/` | the silent-remover census over the corpus and the natives |
| `shapes.py`, `shapes.json` | the census by shape (plain, root `Parallel`, nested, partly shown) |
| `silent_remover_manim.py`, `.json`, `manim_side.py`, `manim.json`, `sdk_side.py`, `sdk.json`, `compare.txt`, `gen0434_release.*`, `chains.*` | release runs against SDK builds for the closed head's shapes |
| `release_adds.*`, `sdk_adds.*`, `summarize_*.py` | the release facts L1–L7 at 10 fps, and the SDK's two arms on the same shapes |
| `census_model.*`, `ratchet_arms*.*` | the model's decisions per route and clock, and the two-arm ratchet before C (at 28919d1e5) |
| `family_slot.py`, `.out` | the pinned release's draws for a morph of a family over what is on screen, which `test_transform_family` is pinned to |
| `proofs/` | stage C's proofs against B's closed head: per-frame engine keys of every case (`engine_keys.py`, run in each checkout), the option's two-arm ratchet, compile cost, and the examples' frame evaluation |
| `third_read.py`, `.out` | `test_release_adds`' shapes and the third read's four kinds, at C, on both arms, against `release_adds_manim.json` |

## At C

- **Tests.** `test_release_adds` holds the release facts as committed tests, against
  `python/palladion/timeline/tests/release_adds_manim.json` (the newer record, with each play
  at its own run time). In `third_read.out`, the default arm equals the release on all 16 fact
  shapes. Two of the third read's kinds are equal too: a removal in between, and a remover
  whose play is shorter than a frame. Before C's fix, the second of these kept its subject on
  for the rest of the scene (`PresenceMixin._hold_a_frame`).
- **The other two kinds.** A replacement in between and `TransformFromCopy`'s source differ only
  in the morph's name, in the same slot. One difference remains, and it is not presence: after
  `ReplacementTransform(p, t)`, Manim's `p` has `t`'s points (V5's named difference: here the
  source never changes).
- **The tree's arm.** It misses 14 of the 16 fact shapes and refuses two more. The two it
  draws right are L2's, where what is on stays where it is.
- **The six silent stop scenes, re-checked at C** (issue #2's line: each draws by the tree,
  silent, until its stop's head lands):
  - gen0446, own0198 and own0715: Manim raises ("Could not find … in scene").
  - gen0468: padding, an edit through a list Manim's alignment padded. Before C this was a
    break-apart of a matching transform's groups; C's keyed groups move the stop to padding.
  - gen0484: padding. It stays refused by "never on screen", whose facts hold.
  - own0601: a begin before an end on one frame (solved route); two edits with no proven order
    (windows route). `AD18` retires both.

## Stage C's proofs (palladion-cpu, against B's closed head eba8208fd, trunk engine)

- **Ratchet, both routes.** `listdiff_residue.json` and `listdiff_windows.json`, rewritten at C, move
  no case from a match. Solved route: 225 differs→match, 16 refused→match, 5 rejected→match, 12
  differ on both, 338 refused on both, 56 rejected on both, and 1 refused→rejected. Windows route:
  220 differs→match, 16 refused→match, 7 rejected→match, 15 differ on both, 1 differs→rejected
  (own0643, the model's known windows residue), and 1 refused→rejected.
- **own0680 (refused→rejected) is residue.** On the tree's arm it was refused as never on screen. At C it
  builds, and the engine refuses it (`PROPERTY_CONFLICT`): an `Indicate` and a `FadeTransform` of
  one play write one Dot's scale and translation over shared frames. The SDK has no refusal of two
  writers of one play on one property (only of a lagged group's clock writes), and `AD18`'s
  composition of them, the owner's choice A, is not built.
- **Engine draws, B' against C** (`engine_keys.py`, every frame's view, tier1 and overlay keys). Of
  the cases both build:
  - solved route: 104 equal, 218 differ where the ratchet moves them to a match, and 35 differ only
    inside plays, where the ratchet, which reads at play boundaries, matches on both;
  - windows route: 107 equal, 213 differ where the ratchet moves them, and 34 differ only inside
    plays.

  The five of those cases read frame by frame (gen0049, gen0101, gen0346, gen0558, own0155) all
  show C drawing what Manim's play adds at its begin (L1, L4) or Manim's list order inside the
  play; the rest were not read one by one.
- **`frame_clock="manim"`** (`option_ratchet.py`, the tree's arm against the default, each wire
  built): 177 differs→match, 12 refused→match, 2 rejected→match, 89 match on both, 3 differ on
  both, 490 refused on both, and none from a match. Every fact shape draws the release under it
  (`test_release_adds`), so the option stays on the model's arm.
- **Compile cost** (`cost_compile.py`, best of 3, one core, solved route, 418 cases that build): the
  default takes 5.87 s and TREE_ONLY 5.45 s, so the model is 7.2% of compile time (4.6% without
  solver asks). The median per case is 6.2%, and the 90th percentile 19.2%. 34 compiles read the
  build's solve with no order asking it; B' counted 59 before its fixes. Their asks take 166 ms in
  all (median 4.8 ms, against a median compile of 14.1 ms).
- **Frame evaluation** (`eval_pair.py`, `pld-ir evaluate` over every frame, best of 9) of the five
  supported examples, B' against C: no frame's drawn content moves, and the times differ by −1.0%
  to 0.0%.
