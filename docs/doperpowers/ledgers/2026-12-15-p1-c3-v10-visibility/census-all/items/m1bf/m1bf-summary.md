# M1b's per-scene rule on the owner's scenes (a run of the mirror; head c3/v5-m1b-r7 64d96ec8a)

Measured head: 64d96ec8a. The next head narrows all six served entries (add, fade_in, fade_out, set_value, set_fill, shift) to the exact subject classes their CE rows exercise (C3's ruling); counts under it are pending a mirror of the full narrowing at that head, over the 793, split into the 589, the 605 and the rest. Each leaf's subject here (exact class, module, Manim MRO and its family's classes) is kept in m1b-scenes.jsonl, so that mirror runs offline from this record once the classes are named. Counts are measured (census mirror), distinct scenes first, files in brackets. Clock: the route is P1's exact-clock outcome()[3]; CE ran once per scene at each scene's own fps (fps793-map.json, set by mkriderfps.py). Every hit is keyed by its predicate, (M) a morph or (R) a remover off the list, with the play's class and line; a play's number counts the scene's waits.

**Population:** the 793 [1,032] exact-pass scenes, 793 [1,032] with leaf records (none missing: True). Baked route: 3 [5]; in the 605 2 [3]; in the 589 2 [3]. Static floor: 2 [3].

**1. Hits (baked scenes with an (M) or (R) play): 2 [4]; in the 605 1 [2]; in the 589 1 [2].**

- `apchem-u4c05-redox-half-reactions|repair/scenes.py|S10_YourTurn` (2 files; 589): first hit (M) TransformFromCopy at repair/scenes.py:1065 (play 5, path [0]); (M) plays 9, (R) plays 0; §4 CE-term split; main's frames not compared: main right (no read of a hit's subject)
- `rescue-escalated-calcab-u4c01-motion|repair/scenes.py|S03_Velocity` (2 files; outside the 605): first hit (M) ReplacementTransform at repair/scenes.py:263 (play 2, path [0]); (M) plays 6, (R) plays 0; §4 CE-term split; main's frames not compared: not comparable: main does not build (outside the 605: item 5's mirror refusal); reads say main right (no read of a hit's subject)

CE's other Transform subclasses that are not morphs here, in baked scenes: 0 [0]; in the 605 0 [0]; in the 589 0 [0]. A CE fact: in CE 0.20.1 ShrinkToCenter is not a remover (is_remover() is False; the dry's OOtherTransforms), so it is no (R) hit on CE's side.

**2-4. The §4 CE-term split; main's frames not compared, of the hits:** main right 1 [2]; in the 605 1 [2]; in the 589 1 [2]; not comparable 1 [2]; in the 605 0 [0]; in the 589 0 [0].

The single accepted AD14 loss so far: `apchem-u4c05-redox-half-reactions|repair/scenes.py|S10_YourTurn` [2], inside the 589, under the per-scene rule that refuses whatever the updaters read (admitting it would need a read-set predicate the rule does not allow).

The split reads the CE terms of §4's table from the reads of each hit's subject (its members as registered at the hit's begin): a paint or tracker read of the subject, main refuses that read too (not comparable); a structure (len, iteration, indexing, family, submobjects) or points read whose value differs from the member as authored, main wrong; every read as authored, or none, main right. Presence reads are not recorded.

**5. The allow-list's narrowing (listed before this head, not now: lag, reverse, suspension, rate other than linear or smooth; CE has no elastic run time): 0 [0]; in the 605 0 [0]; in the 589 0 [0].**

**A FadeOut whose only departure from the listed form is scale != 1** (mirror):
- raw exposure, the 793 (every route, whatever else the scene has): 13 [15]; in the 605 9 [11]; in the 589 9 [11]; on the baked route: 0 [0]; in the 605 0 [0]; in the 589 0 [0];
- losses: baked scenes that build today where it is the only reason the head refuses, and the split calls main right: 0 [0]; in the 605 0 [0]; in the 589 0 [0] (sole reason, any split: 0 [0]; in the 605 0 [0]; in the 589 0 [0]).

**The next head's `.animate.shift` narrowing** (exact Dot subject only), baked scenes with a `.animate.shift`: 0 [0]; in the 605 0 [0]; in the 589 0 [0]; a shift-only chain on a subject other than an exact Dot (newly refused there): 0 [0]; in the 605 0 [0]; in the 589 0 [0]; subject class not determined: 0 [0]; in the 605 0 [0]; in the 589 0 [0].

Baked scenes with a play other than a Wait and no hit: 0 [0]; in the 605 0 [0]; in the 589 0 [0]: every baked scene with a play is already a hit, so no narrowing of the served list (which only removes exemptions) can add an M1b hit on this population; it can still change A's served reads.

**Served entries' subjects** (every leaf matching one of the six entries by _entry()'s class test; exact subject class; the family's classes per leaf are in m1b-scenes.jsonl), over the 793 and on the baked route:

| entry | subject class | scenes [files] over the 793 | on the baked route |
|---|---|---|---|
| fade_in | VGroup | 421 [568] | 1 [2] |
| fade_in | MathTex | 386 [516] | 2 [4] |
| fade_in | Text | 301 [381] | 0 [0] |
| fade_in | Tex | 243 [348] | 0 [0] |
| fade_in | Dot | 141 [175] | 1 [2] |
| fade_in | Rectangle | 49 [63] | 0 [0] |
| fade_in | Polygon | 48 [63] | 0 [0] |
| fade_in | Circle | 34 [38] | 0 [0] |
| fade_in | MathTexPart | 33 [43] | 1 [2] |
| fade_in | Square | 18 [21] | 0 [0] |
| fade_in | Axes | 18 [27] | 0 [0] |
| fade_in | Line | 10 [16] | 0 [0] |
| fade_in | Triangle | 10 [12] | 0 [0] |
| fade_in | Matrix | 10 [20] | 0 [0] |
| fade_in | RoundedRectangle | 8 [15] | 0 [0] |
| fade_in | VMobject | 7 [9] | 0 [0] |
| fade_in | SurroundingRectangle | 6 [6] | 0 [0] |
| fade_in | Surface | 5 [24] | 0 [0] |
| fade_in | Dot3D | 4 [15] | 0 [0] |
| fade_in | ParametricFunction | 4 [4] | 0 [0] |
| fade_in | VMobjectFromSVGPath | 3 [5] | 0 [0] |
| fade_in | DashedVMobject | 3 [4] | 0 [0] |
| fade_in | Group | 3 [5] | 0 [0] |
| fade_in | Arrow | 3 [5] | 0 [0] |
| fade_in | MatBlock | 3 [3] | 0 [0] |
| fade_in | Cylinder | 3 [3] | 0 [0] |
| fade_in | FramedImage | 3 [4] | 0 [0] |
| fade_in | Grid | 2 [4] | 0 [0] |
| fade_in | Intersection | 2 [2] | 0 [0] |
| fade_in | DashedLine | 2 [2] | 0 [0] |
| fade_in | RegularPolygon | 2 [3] | 0 [0] |
| fade_in | Brace | 2 [2] | 0 [0] |
| fade_in | Lewis | 2 [3] | 0 [0] |
| fade_in | Difference | 1 [1] | 0 [0] |
| fade_in | ScanGrid | 1 [1] | 0 [0] |
| fade_in | EnergyBar | 1 [2] | 0 [0] |
| fade_in | FullScreenRectangle | 1 [1] | 0 [0] |
| fade_in | Circuit | 1 [1] | 0 [0] |
| fade_in | FunctionGraph | 1 [10] | 0 [0] |
| fade_in | ImageMobject | 1 [10] | 0 [0] |
| fade_in | PTable | 1 [2] | 0 [0] |
| fade_in | Strip | 1 [2] | 0 [0] |
| fade_in | BraceBetweenPoints | 1 [2] | 0 [0] |
| fade_in | Lane | 1 [1] | 0 [0] |
| fade_in | Sector | 1 [1] | 0 [0] |
| fade_in | Line3D | 1 [1] | 0 [0] |
| fade_in | Integer | 1 [2] | 0 [0] |
| fade_in | NumberPlane | 1 [1] | 0 [0] |
| fade_in | IntegerMatrix | 1 [1] | 0 [0] |
| fade_in | Arc | 1 [1] | 0 [0] |
| fade_in | Annulus | 1 [1] | 0 [0] |
| fade_in | NumberLine | 1 [2] | 0 [0] |
| fade_in | ArrowTriangleFilledTip | 1 [1] | 0 [0] |
| fade_in | ArrowVectorField | 1 [1] | 0 [0] |
| fade_in | MarkupText | 1 [1] | 0 [0] |
| fade_out | VGroup | 396 [520] | 1 [2] |
| fade_out | MathTex | 241 [312] | 2 [4] |
| fade_out | Text | 137 [159] | 0 [0] |
| fade_out | Tex | 112 [175] | 0 [0] |
| fade_out | SurroundingRectangle | 71 [97] | 0 [0] |
| fade_out | Line | 63 [79] | 0 [0] |
| fade_out | Arrow | 55 [68] | 0 [0] |
| fade_out | Group | 46 [62] | 0 [0] |
| fade_out | Dot | 44 [55] | 0 [0] |
| fade_out | DashedLine | 42 [50] | 0 [0] |
| fade_out | Mobject | 35 [41] | 0 [0] |
| fade_out | Circle | 29 [37] | 0 [0] |
| fade_out | MathTexPart | 27 [31] | 0 [0] |
| fade_out | Polygon | 25 [29] | 0 [0] |
| fade_out | Rectangle | 23 [27] | 0 [0] |
| fade_out | Brace | 19 [21] | 1 [2] |
| fade_out | ParametricFunction | 18 [20] | 0 [0] |
| fade_out | DashedVMobject | 17 [19] | 0 [0] |
| fade_out | VMobject | 12 [15] | 0 [0] |
| fade_out | CurvedArrow | 11 [11] | 0 [0] |
| fade_out | Arc | 10 [12] | 0 [0] |
| fade_out | Axes | 10 [12] | 0 [0] |
| fade_out | RoundedRectangle | 7 [10] | 0 [0] |
| fade_out | DoubleArrow | 6 [6] | 0 [0] |
| fade_out | Underline | 5 [7] | 0 [0] |
| fade_out | BraceBetweenPoints | 5 [6] | 0 [0] |
| fade_out | NumberLine | 5 [7] | 0 [0] |
| fade_out | Square | 5 [7] | 0 [0] |
| fade_out | Surface | 5 [14] | 0 [0] |
| fade_out | Ledger | 5 [5] | 0 [0] |
| fade_out | Step | 4 [4] | 0 [0] |
| fade_out | Lewis | 4 [5] | 0 [0] |
| fade_out | Ellipse | 4 [8] | 0 [0] |
| fade_out | Cross | 3 [3] | 0 [0] |
| fade_out | Matrix | 3 [13] | 0 [0] |
| fade_out | ArrowVectorField | 3 [3] | 0 [0] |
| fade_out | Line3D | 2 [11] | 0 [0] |
| fade_out | Cylinder | 2 [2] | 0 [0] |
| fade_out | ValueTracker | 2 [2] | 0 [0] |
| fade_out | CubeFig | 1 [1] | 0 [0] |
| fade_out | Difference | 1 [1] | 0 [0] |
| fade_out | ArcBetweenPoints | 1 [2] | 0 [0] |
| fade_out | Triangle | 1 [1] | 0 [0] |
| fade_out | Sector | 1 [1] | 0 [0] |
| fade_out | Dot3D | 1 [1] | 0 [0] |
| fade_out | NumberPlane | 1 [2] | 0 [0] |
| fade_out | IntegerMatrix | 1 [2] | 0 [0] |
| fade_out | VMobjectFromSVGPath | 1 [1] | 0 [0] |
| set_fill | Rectangle | 11 [14] | 0 [0] |
| set_fill | Polygon | 11 [16] | 0 [0] |
| set_fill | RoundedRectangle | 6 [12] | 0 [0] |
| set_fill | Circle | 5 [6] | 0 [0] |
| set_fill | VGroup | 4 [7] | 0 [0] |
| set_fill | Dot | 4 [5] | 0 [0] |
| set_fill | MathTex | 3 [4] | 0 [0] |
| set_fill | Square | 2 [2] | 0 [0] |
| set_fill | Tex | 2 [4] | 0 [0] |
| set_fill | Sector | 2 [3] | 0 [0] |
| set_fill | Intersection | 1 [1] | 0 [0] |
| set_fill | MathTexPart | 1 [2] | 0 [0] |
| set_fill | Surface | 1 [10] | 0 [0] |
| set_fill | Ellipse | 1 [2] | 0 [0] |
| set_value | ValueTracker | 13 [27] | 0 [0] |
| shift | VGroup | 34 [43] | 0 [0] |
| shift | MathTex | 10 [13] | 0 [0] |
| shift | Arrow | 6 [7] | 0 [0] |
| shift | Rectangle | 4 [5] | 0 [0] |
| shift | Cylinder | 3 [3] | 0 [0] |
| shift | Line | 2 [3] | 0 [0] |
| shift | Tex | 2 [4] | 0 [0] |
| shift | VMobject | 2 [3] | 0 [0] |
| shift | Polygon | 2 [2] | 0 [0] |
| shift | Surface | 1 [2] | 0 [0] |
| shift | RegularPolygon | 1 [2] | 0 [0] |
| shift | DashedLine | 1 [2] | 0 [0] |
| shift | Arc | 1 [2] | 0 [0] |
| shift | Lewis | 1 [2] | 0 [0] |
| shift | Ruler | 1 [2] | 0 [0] |
| shift | Text | 1 [1] | 0 [0] |
| shift | ParametricFunction | 1 [1] | 0 [0] |
| shift | Prism | 1 [1] | 0 [0] |
| shift | DashedVMobject | 1 [1] | 0 [0] |

Leaves whose remover flag could not be read: 0 [0]. Hook errors (counted, never raised): none. Scenes without a leaf record: 0.
