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
