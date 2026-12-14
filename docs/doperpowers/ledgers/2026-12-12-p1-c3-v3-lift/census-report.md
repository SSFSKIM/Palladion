# Silent-remover census (V3, for C3, before any code), at 3ac193c98

Ruling under census: refuse "a remover whose subject is nowhere introduced or added in the timeline", using Indicate's "never on screen" text.

## Is the detector right? (probes built with pld-ir, frames snapshotted: probe/probe.py, probe/probe2.py)

| Class | Today, subject never shown | Pinned Manim (play adds the subject at its start) |
|---|---|---|
| FadeOut | silent: 1 draw, the bystander only | fades it out: 2 |
| FadeTransform | source silent: 2 (bystander and target copy) | 3 (source fading plus copy) |
| FadeTransformPieces | source pieces silent | drawn |
| Uncreate | silent | drawn uncreating |
| TransformMatchingShapes, every part matched | draws the same as with the source added | same |
| TransformMatchingShapes, some parts unmatched | unmatched parts silent: 3 draws | 4 |
| ShrinkToCenter | already refused with "never on screen" (it writes clips on the subject) | drawn |

- The first-pass detector over-counts TransformMatchingShapes: its matched parts are drawn by the item's own replacement stand.
- The refined detector (refined.py) flags only a leaf that draws, and excuses the same item's own `replaces` sources.
- The list differential reads 10 cases as "match". In each, it cannot see the case; the detector is not wrong:
  - gen0082, gen0446, gen0460, own0541 (FadeTransform) and own0198, own0729, own0746 (TransformMatchingShapes): the differential leaves morph subjects out on both sides at a play's start;
  - own0715 (FadeOut): the differential lays out only 2 of its 4 plays, so it never reaches the FadeOut.

## Counts, each labelled by method

| Population | Method | Scenes | With hits | By class (scenes) | Today's outcome |
|---|---|---|---|---|---|
| Pinned corpus (`base_outcomes.sources()`, the 779 cases and hand rows) | refined.py, Mac, default route | 779 | 61 (first pass: 64) | FadeOut 35, FadeTransform 22, TransformMatchingShapes 12, FadeTransformPieces 1 | 52 build; 7 the engine already rejects; 2 already refused (ValueError) |
| Whole suite, palladion-cpu | first-pass plugin, every compile | 19,205 compiles | 2,394 compiles | as above; the recorded-case tests repeat the corpus | n/a |
| Hand-written tests | first-pass plugin | 2 tests | test_creation_dashed.py:244-245 (Uncreate, V5's file); test_composition.py:1468 (an author `Hide`, a native) | | both build today |
| Supported examples | first-pass plugin | 10 compiles | 0 | | |
| Census natives (`listcensus/natives.py`) | refined.py | 3,092 (982 build) | 175 (172 build) | FadeOut 118, FadeTransform 52, TransformMatchingShapes 32, FadeTransformPieces 3 | 144 inherit their base case's hit; 28 come from the census's own anchored FadeOut |

How each differs from the release: today nothing of the subject is drawn during the remover's play, while the release draws it at full opacity going out. For TransformMatchingShapes, only the unmatched parts are missing.

## Stop conditions found

1. **A case that builds right today would be refused as worded.** TransformMatchingShapes with a never-shown source whose parts are all matched draws as Manim does. Corpus cases: gen0518, own0607, own0890. The refined predicate excludes them.
2. **A test in V3's lane relies on the silent behaviour.** test_composition.py::test_hiding_a_part_of_an_owner_never_on_screen_keeps_the_owner_out_of_the_wire: an author `Hide` takes off a part that was never shown, and the test pins that this compiles.
3. **A test outside V3's lane needs an edit.** test_creation_dashed.py:244-245 (V5's file) never adds its subject. The test's intent does not depend on the silent behaviour.
4. **`Remove` must be excluded.** It is Manim's `Scene.remove` of no length, and removing an absent object is a no-op there.
5. **The text would be false for some cases.** In gen0082, gen0446, gen0595, own0037 and own0160 the subject was drawn earlier through another item's replacement stand, so "never on screen" is false. The quoted remedy "introduce it first (FadeIn, ...)" adds a fade and moves every later frame; only `Add(x)` just before the remover gives Manim's picture (probe/remedy.py: draws 1,2,2,2,1 against Manim's).
6. **Precedence moves** for 2 corpus cases already refused with a ValueError after this check point.

## How a native reads it

"A FadeOut of what was never shown draws nothing" is not Manim's meaning. An author porting from Manim gets a wrong picture today, not their intent. An SDK-first author who meant "nothing" holds a no-op animation.

## Proposed predicate

It goes in `never_on_screen`, after `presence()` and `freeze_unwritten()`. Take every presence item of positive length (this excludes `Remove` and `Add` of no length). Refuse at each drawing leaf `n` of `family_nodes(of(item, "removes"))` (no children, not `_draws_nothing`) where all three hold:
- no ancestor-or-self of `n` is a present root child;
- no ancestor-or-self of `n` is in the family of any item's `introduces`, `introduces_at_end` or `replaces` handle;
- `n` is not among the same item's own `replaces` sources.

Proposed text: "`<Class>` takes `<name>` off screen, which no earlier play put on it, so it would draw nothing where Manim draws it going out: put `Add(<name>)` just before it (or `scene.add(<name>)` if it is the first play)."
