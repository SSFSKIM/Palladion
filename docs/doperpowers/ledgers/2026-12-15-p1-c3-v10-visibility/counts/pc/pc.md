# PROPERTY_CONFLICT by shape (P2's census at b60c79f4b: a run)

Rejections: 3284.

| population | shape | cases |
|---|---|---|
| authoring | message not parsed (tail truncated) | 2 |
| oracle | same play | 3194 |
| oracle | message not parsed (tail truncated) | 32 |
| oracle | same line | 1 |
| owners_manim | different lines | 28 |
| owners_manim | message not parsed (tail truncated) | 7 |
| scenelist | different lines | 13 |
| scenelist | message not parsed (tail truncated) | 7 |

| population | property | cases |
|---|---|---|
| authoring | None | 2 |
| oracle | opacity | 1655 |
| oracle | translation | 791 |
| oracle | stroke_color | 439 |
| oracle | scale | 271 |
| oracle | None | 32 |
| oracle | visible | 27 |
| oracle | angle | 12 |
| owners_manim | opacity | 23 |
| owners_manim | None | 7 |
| owners_manim | scale | 2 |
| owners_manim | stroke_color | 2 |
| owners_manim | translation | 1 |
| scenelist | opacity | 12 |
| scenelist | None | 7 |
| scenelist | stroke_color | 1 |

Oracle, by shape and the animations on the clip lines (top 15):

| shape | animations | cases |
|---|---|---|
| same play | FadeIn, FadeOut | 42 |
| same play | AnimationGroup, ChangeSpeed, Create, FadeIn, FadeOut, Indicate, LaggedStart, LaggedStartMap | 28 |
| same play | AnimationGroup, ChangeSpeed, Create, FadeIn, FadeOut, FadeTransform, Indicate, LaggedStart | 27 |
| same play | FadeIn | 19 |
| same play | Indicate | 16 |
| same play | Add, AnimationGroup, ChangeSpeed, Create, FadeIn, FadeOut, Indicate, LaggedStart | 15 |
| same play | AnimationGroup, ChangeSpeed, Create, FadeIn, FadeOut, Indicate, LaggedStart, Line | 14 |
| same play | ChangeSpeed, FadeIn, FadeOut | 13 |
| same play | AnimationGroup, ChangeSpeed, FadeIn, FadeOut, Indicate, LaggedStart, Line, MoveAlongPath | 13 |
| same play | FadeIn, FadeOut, Write | 10 |
| same play | ChangeSpeed, FadeIn, Indicate | 9 |
| same play | AnimationGroup, ChangeSpeed, Create, FadeIn, FadeOut, Indicate, LaggedStart, ReplacementTransform | 9 |
| same play | FadeIn, FadeOut, Indicate | 9 |
| same play | AnimationGroup, ChangeSpeed, Create, FadeIn, FadeOut, LaggedStart, Line, MoveAlongPath | 9 |
| same play | AnimationGroup, ChangeSpeed, FadeIn, FadeOut, Indicate, LaggedStart, LaggedStartMap, ReplacementTransform | 8 |

## Owner scenes (P1's mirror at b60c79f4b: a run of the pinned release)

PROPERTY_CONFLICT fires on 7 [10]; it is the first refusal of 0 [0]. The conflicts recorded (frame, aspect, writers) are in `p1_conflicts.json`.
