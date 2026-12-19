# Two sizings for C3 (V10, 2026-12-16): glyph-to-glyph morphs over the whole owner set, and PROPERTY_CONFLICT

## Glyph-to-glyph morphs over the whole owner set (a shape match)

**Question.** AD15's S08 gate found that our intermediate outlines in glyph-to-glyph morphs differ visibly from
Manim's. How many owner scenes morph glyphs into glyphs?

**Population.** Every class defining construct in every `.py` file under each video's `source/`, over the videos the
reference set's INDEX.md lists, with `media/` skipped: 4,232 distinct scenes [5,674 entries]. Distinct scenes are the
union of copies.py's rules (i) and (ii). A distinct scene counts in a row when any of its copies reaches that row.

**What counts.** A ReplacementTransform, TransformMatchingTex, Transform, TransformMatchingShapes or TransformFromCopy
whose source and target are both text objects or parts of one. Text objects are Tex, MathTex, Text, MarkupText,
DecimalNumber, Integer and similar. An operand qualifies when it is:
- bound to a text object in the scene's functions;
- built inline;
- returned by an author helper that builds one;
- a `.copy()` of one.

A part is `x[i]`, `x[i:j]`, or a name bound to such a part. A morph is "whole" when both operands are whole objects,
and "indexed" when either operand is a part. Scenes are walked as `../redraw/redraw.py` walks them: the class chain
plus the author helpers it calls, including those in sibling modules.

| verdict: the whole-set census (`../census-all/`), exact clock, a run of the mirror at b60c79f4b | whole | indexed | either |
|---|---|---|---|
| passes the mirrored refusals (an upper bound on SDK builds) | 173 [217] | 41 [48] | 206 [257] |
| refused | 876 [1,119] | 182 [237] | 976 [1,254] |
| release error, not yet confirmed by the bare release | 16 [19] | 1 [2] | 16 [19] |
| rider crash (apchem-u5c01 S07_TempCatalyst) | 1 [1] | 0 [0] | 1 [1] |
| **all** | **1,066 [1,356]** | **224 [287]** | **1,199 [1,531]** |

By animation (scenes):

| animation | scenes |
|---|---|
| ReplacementTransform | 657 [819] |
| TransformMatchingTex | 269 [345] |
| Transform | 144 [184] |
| TransformMatchingShapes | 124 [162] |
| TransformFromCopy | 211 [270] |
| any of the five except TransformFromCopy | 1,086 [1,383] |

Verdicts come from the whole-set census (`../census-all/README.md`), which ran every distinct scene. It agrees with P1's
census on every scene both ran except S07_TempCatalyst. P1 counted that scene a release error, but the bare release
completes it, so it is a rider crash. The 16 unconfirmed scenes are settled by the census's rerun batch.

**Files.**
- `glyphs_all.py`: the scan.
- `glyphs_all/glyphs_all.md`: the tables above.
- `glyphs_all/glyphs_all.jsonl`: one row per morph site, with its scene, file, line, animation, form and verdict.
- An earlier version over P1's 432 [557] only is superseded by this one. It counted 84 [106] without
  TransformFromCopy, all of them refused.

**Run.** palladion-cpu, 2026-12-16 14:59:54Z–15:17:22Z, at a load of 0.10 at the start and 20.54 at the end, nice 10,
exit 0 (`glyphs_all/glyphs_all.{start,done}`). An earlier attempt, from 14:13:29Z to 14:26:22Z, exited 1. A name rebound
from itself (`x = x.copy()`) made the shape walk recurse without end. The fix caps `shape_of`'s depth, and the attempt
is superseded.

## PROPERTY_CONFLICT (partial)

**Question.** P2's census (`../p2/`) has the engine rejecting cases with PROPERTY_CONFLICT. Split them by shape:
- two writers of one property in one play or group;
- an updater against a play;
- anything else.

Then count the owner scenes for which PROPERTY_CONFLICT is the first refusal.

**Census.** P2's census at b60c79f4b is a run: each case was built by the SDK and rejected by `pld-ir build`. It has
3,284 rejections carrying the code. P2's family table counts 3,277, because there a case's first code decides its
family. Of the 3,284, 3,227 are oracle cases. The oracle cases by property:

| property | cases |
|---|---|
| opacity | 1,655 |
| translation | 791 |
| stroke_color | 439 |
| scale | 271 |
| visible | 27 |
| angle | 12 |
| message truncated | 32 |

The line split does not separate shapes for the oracle. The oracle's SDK spelling writes the whole timeline on one
line, so both clips of every conflict sit on that line. Its SDK spelling also carries no updater, so "an updater
against a play" is 0 there by construction. Telling the writers apart needs each clip's frame window, which the
engine message gives, matched to the case's animations. That step is not done here.

**Owner scenes.** These come from P1's mirror, a run of the pinned release (`../p1/`). PROPERTY_CONFLICT fires on 7 [10]
owner scenes and is the first refusal of **0 [0]**. Every recorded conflict is two writers of one object in one play
(`pc/p1_conflicts.json`; each entry is frame, play, writer, writer, aspects):

| writers | aspects |
|---|---|
| `.animate` with FadeIn | |
| FadeOut with `.animate` | points |
| two FadeOuts of overlapping families | fill and stroke |
| Rotate with `.animate` | |
| two `.animate` | |
| FadeIn with Indicate | |

None is an updater against a play. In Manim, a play interpolates its animations in order, so the later writer sets
the shared mobject last and wins each frame.

**Files.**
- `pc.py`: the sizing.
- `pc/pc.md`: its tables.
- `pc/p1_conflicts.json`: the owner scenes' conflicts.
- The per-rejection rows (`pc.jsonl`, 2,341,758 bytes, sha256 ff659badb8b123b6ecc31c8cee46b53b304aaab5cfeb0633defa503b91ca75bd)
  stay on the host.

**Run.** palladion-cpu, 2026-12-16 15:05:36Z–15:05:49Z, at a load of 35.57 at the start, nice 10, exit 0
(`pc/pc.{start,done}`). An earlier pass, from 14:59:54Z to 15:00:07Z, truncated the clip lines and is superseded.
