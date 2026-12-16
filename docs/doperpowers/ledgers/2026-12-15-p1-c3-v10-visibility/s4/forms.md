# AD15 public forms and V5's two shapes: a shape match

Whole owner set: 4232 distinct scenes [5674 entries], 4299 files parsed, 0 not. P1 core: 432 distinct [557 files]. Scenes the reader could not scan: 0. P1 core files outside the whole set's enumeration: 0.

Counts are scenes that match (a distinct scene once, when any copy matches), files in brackets; `sites` counts call sites over the whole set's files (copies included).

## Job A: forms

| form | whole set: shape match, distinct [files] | P1 core: distinct [files] | sites (whole set) | examples (video, file, class, line) |
|---|---|---|---|---|
| MoveToTarget | 34 [41] | 2 [2] | 47 | amc10-u1c03-deduction, scenes.py, S04_SnakesSolved, 368; amc10-u1c03-deduction, scenes.py, S13_Recap, 1054; amc10-u2c09-which-idea-algebra, style.py, S04_P1Clue, 224 |
| Restore | 10 [13] | 0 [0] | 14 | amc10-u2c03-averages, scenes.py, S11_PoseB19, 877; ap1-u2c01-systems-cm-fbds, repair/scenes.py, S11_NormalMicro, 1147; ap1-u2c01-systems-cm-fbds, scenes.py, S11_NormalMicro, 1141 |
| generate_target | 35 [42] | 2 [2] | 49 | amc10-u1c03-deduction, scenes.py, S04_SnakesSolved, 365; amc10-u1c03-deduction, scenes.py, S13_Recap, 1052; amc10-u2c09-which-idea-algebra, style.py, S04_P1Clue, 221 |
| save_state | 12 [16] | 0 [0] | 16 | amc10-u2c03-averages, scenes.py, S11_PoseB19, 875; ap1-u2c01-systems-cm-fbds, repair/scenes.py, S11_NormalMicro, 1099; ap1-u2c01-systems-cm-fbds, scenes.py, S11_NormalMicro, 1093 |
| .animate.become | 34 [45] | 2 [2] | 60 | amc10-u2c02-rates-ratios, scenes.py, S08_FactorySolve, 687; amc10-u5c02-divisibility-gcd, repair/scenes.py, S07_FactorialSolve, 578; amc10-u5c02-divisibility-gcd, repair/scenes.py, S16_EuclidRun, 1498 |
| `.animate(**=...)` (values: `kw` 64) | 18 [36] | 0 [0] | 64 | amc10-u6c09-three-dimensions, repair/style.py, S01_Hook, 110; amc10-u6c09-three-dimensions, repair/style.py, S02_Slice, 110; amc10-u6c09-three-dimensions, repair/style.py, S03_CrossSection, 110 |
| `.animate(path_arc=...)` (values: `-PI / 2` 26, `PI / 2` 20, `PI * 0.6` 8, `-PI * 0.7` 6, `-0.9` 5, `-0.5` 4) | 46 [53] | 5 [5] | 101 | amc10-u1c02-make-it-smaller, style.py, S06_SmallCases, 227; amc10-u1c02-make-it-smaller, style.py, S08_WhyFifteen, 227; amc10-u1c03-deduction, scenes.py, S03_Contrapositive, 79 |
| `.animate(rate_func=...)` (values: `linear` 208, `there_and_back` 145, `rate_func` 39, `smooth` 26, `lambda a: smooth(min(1, 4 * a))` 20, `rush_into` 11) | 202 [299] | 28 [29] | 492 | amc10-u2c04-factor-first, repair/scenes.py, S06_CirclesSolve, 417; amc10-u2c04-factor-first, repair/scenes.py, S10_BoxPose, 810; amc10-u2c04-factor-first, repair/scenes.py, S12_BoxSquare, 1031 |
| `.animate(run_time=...)` (values: `dur` 30, `rt` 30, `d` 26, `1.0` 14, `run_time` 8, `1.6` 6) | 83 [132] | 4 [4] | 194 | amc10-u1c02-make-it-smaller, scenes.py, S08_WhyFifteen, 874; amc10-u3c06-pigeonhole, scenes.py, S02_Principle, 163; ap1-u1c01-vectors-1d-motion, repair/style.py, S01_Hook, 119 |

### Transform-family calls, by class

| form | whole set: shape match, distinct [files] | P1 core: distinct [files] | sites (whole set) | examples (video, file, class, line) |
|---|---|---|---|---|
| ApplyFunction | 7 [9] | 0 [0] | 27 | amc10-u5c08-which-idea-number-theory, repair/scenes.py, S01_Hook, 192; amc10-u5c08-which-idea-number-theory, repair/scenes.py, S11_SteveSolve, 962 |
| ApplyMatrix | 9 [10] | 0 [0] | 17 | linalg-u5c01-eigen, scenes.py, S04_EigenDefinition, 341; linalg-u5c01-eigen, scenes.py, S10_ThreeMoves, 994 |
| ApplyPointwiseFunction | 2 [3] | 0 [0] | 3 | apchem-u2c01-bonds-potential-energy, scenes.py, S01_Hook, 161; whitehole-a1-u1c01-where-white-holes-come-from, repair/scenes.py, S09_PenroseSqueeze, 974 |
| CyclicReplace | 1 [2] | 0 [0] | 2 | apchem-u1c02-empirical-formulas-mixtures, repair/scenes.py, S04_OxygenByDifference, 523; apchem-u1c02-empirical-formulas-mixtures, scenes.py, S04_OxygenByDifference, 517 |
| FadeIn | 4073 [5485] | 426 [551] | 42804 | alg1-slope-as-rate, scenes.py, S01_Hook, 98; alg1-slope-as-rate, scenes.py, S02_Points, 190 |
| FadeOut | 3595 [4869] | 367 [487] | 19288 | alg1-slope-as-rate, scenes.py, S01_Hook, 105; alg1-slope-as-rate, scenes.py, S02_Points, 160 |
| FadeTransform | 103 [126] | 8 [11] | 201 | amc10-u1c03-deduction, scenes.py, S02_Arrows, 196; amc10-u2c02-rates-ratios, scenes.py, S01_Hook, 54 |
| FocusOn | 1 [1] | 1 [1] | 1 | pilot-r1a-u3c01-kinetic-energy-work-k1, scenes.py, S01_Hook, 127 |
| GrowArrow | 1046 [1424] | 112 [145] | 2951 | alg1-slope-as-rate, scenes.py, S02_Points, 218; alg1-slope-as-rate, scenes.py, S08_EitherWay, 848 |
| GrowFromCenter | 683 [856] | 60 [68] | 1294 | alg1-slope-as-rate, scenes.py, S01_Hook, 98; alg1-slope-as-rate, scenes.py, S13_Parallel, 1373 |
| GrowFromEdge | 240 [312] | 29 [37] | 580 | amc10-u1c01-answer-choices, scenes.py, S15_Scoring, 932; amc10-u1c02-make-it-smaller, scenes.py, S06_SmallCases, 588 |
| GrowFromPoint | 49 [60] | 7 [9] | 95 | amc10-u2c08-functions-graphs, repair/scenes.py, S11_P7Solve, 894; amc10-u2c08-functions-graphs, repair/scenes.py, S14_P14Solve, 1110 |
| Indicate | 3067 [4078] | 251 [329] | 12843 | alg1-slope-as-rate, scenes.py, S01_Hook, 90; alg1-slope-as-rate, scenes.py, S02_Points, 228 |
| MoveToTarget | 34 [41] | 2 [2] | 47 | amc10-u1c03-deduction, scenes.py, S04_SnakesSolved, 368; amc10-u1c03-deduction, scenes.py, S13_Recap, 1054 |
| ReplacementTransform | 1428 [1830] | 109 [126] | 4216 | alg1-slope-as-rate, scenes.py, S05_SameShape, 537; alg1-slope-as-rate, scenes.py, S07_Formalize, 727 |
| Restore | 10 [13] | 0 [0] | 14 | amc10-u2c03-averages, scenes.py, S11_PoseB19, 877; ap1-u2c01-systems-cm-fbds, repair/scenes.py, S11_NormalMicro, 1147 |
| Rotate | 93 [118] | 5 [7] | 181 | amc10-u2c04-factor-first, repair/scenes.py, S04_DiffSquares, 308; amc10-u2c04-factor-first, scenes.py, S04_DiffSquares, 308 |
| Swap | 4 [4] | 1 [1] | 6 | apchem-u9c05-nonstandard-cells-electrolysis-faraday, scenes.py, S09_RunItUphill, 1012; linalg-u1c03-lu, scenes.py, S13_Symmetric, 1276 |
| Transform (author subclasses: Pulse) | 679 [947] | 51 [73] | 1923 | alg1-slope-as-rate, scenes.py, S05_SameShape, 508; amc10-u1c01-answer-choices, scenes.py, S13_MersenneFive, 796 |
| TransformFromCopy | 572 [791] | 32 [40] | 1650 | amc10-u1c01-answer-choices, scenes.py, S06_PiSize, 314; amc10-u1c02-make-it-smaller, scenes.py, S02_OneCorner, 191 |
| TransformMatchingShapes | 163 [212] | 11 [17] | 319 | amc10-u2c01-choosing-unknowns, scenes.py, S03_SolveP3, 172; amc10-u2c06-sequences, scenes.py, S14_FindTheRule, 1013 |
| TransformMatchingTex | 304 [393] | 23 [29] | 673 | amc10-u1c01-answer-choices, scenes.py, S06_PiSize, 318; amc10-u1c01-answer-choices, scenes.py, S13_MersenneFive, 809 |
| any Transform subclass (FadeIn, FadeOut, Indicate, Grow*, Rotate included) | 4174 [5611] | 431 [556] | 89135 | |
| a morph (Transform, ReplacementTransform, TransformFromCopy, ClockwiseTransform, CounterclockwiseTransform, MoveToTarget, FadeTransform, FadeTransformPieces, TransformMatchingTex, TransformMatchingShapes) | 2300 [3050] | 186 [238] | 9029 | |

### Arguments on Transform-family calls

`default` is against the class's effective default (its own signature, then Transform's, then Animation's; ReplacementTransform forces replace_mobject_with_target_in_scene=True); `?` is an expression whose value a static read cannot fix.

| form | whole set: shape match, distinct [files] | P1 core: distinct [files] | sites (whole set) | examples (video, file, class, line) |
|---|---|---|---|---|
| path_arc, non-default, by keyword | 48 [54] | 1 [1] | 87 | amc10-u1c03-deduction, scenes.py, S03_Contrapositive, 277; amc10-u2c02-rates-ratios, scenes.py, S03_ContainersPose, 246; amc10-u2c03-averages, scenes.py, S04_SolveA2, 281 |
| path_arc, default, by keyword | 4 [4] | 0 [0] | 6 | linalg-u1c03-lu, scenes.py, S13_Symmetric, 1276; linalg-u7c01-fourier, scenes.py, S02_BrokenLength, 153; local-lucmp2-u1c03-lu, S09_Transpose.py, S09_Transpose, 111 |
| suspend_mobject_updating, non-default, by keyword | 6 [10] | 2 [6] | 12 | ap1-u2c05-friction-springs, patch/2026-11-03-t195/scenes.py, S06_KineticModel, 1162; ap1-u2c05-friction-springs, patch/2026-11-03-t195/scenes.py, S08_DirectionOfKinetic, 1797; ap1-u2c05-friction-springs, repair/scenes.py, S06_KineticModel, 1162 |

### Values (sites over the whole set's files; non-default or undetermined only)

- path_arc (87 sites, 20 values): `-PI / 2` 17, `-PI / 3` 16, `PI / 2` 9, `PI / 3` 9, `-PI / 4` 6, `-1.2` 4, `-0.5` 4, `-0.6` 3, `-PI * 0.5` 3, `PI * 0.8` 2, `PI / 4` 2, `0.5` 2, `-PI * 0.6` 2, `0.9` 2, `-PI / 2.5` 1, `-1.0` 1, `1.2` 1, `PI` 1, `-60 * DEGREES` 1, `0.6` 1; by class: TransformFromCopy 39, ReplacementTransform 24, TransformMatchingTex 12, Transform 9, CyclicReplace 2, TransformMatchingShapes 1
- path_func: none
- path_arc_axis: none
- path_arc_centers: none
- replace_mobject_with_target_in_scene: none
- introducer: none
- reverse_rate_function: none
- suspend_mobject_updating (12 sites, 1 values): `False` 12; by class: FadeIn 12

### path_func groups, with matched examples


### target_mobject absent or None, and unread arguments

| form | whole set: shape match, distinct [files] | P1 core: distinct [files] | sites (whole set) | examples (video, file, class, line) |
|---|---|---|---|---|
| target absent | 0 [0] | 0 [0] | 0 |  |
| target None | 0 [0] | 0 [0] | 0 |  |
| splat (Indicate 104, FadeOut 27, GrowArrow 10, FadeIn 9, Rotate 3, TransformMatchingTex 2) | 85 [147] | 1 [1] | 155 | amc10-u1c03-deduction, scenes.py, S02_Arrows, 50; amc10-u1c03-deduction, scenes.py, S03_Contrapositive, 50; amc10-u1c03-deduction, scenes.py, S04_SnakesSolved, 50 |
| author positional | 0 [0] | 0 [0] | 0 |  |

## Job B: V5's shapes

Follow sites by spelling (every follow, matched or not):

| form | whole set: shape match, distinct [files] | P1 core: distinct [files] | sites (whole set) | examples (video, file, class, line) |
|---|---|---|---|---|
| add_updater | 1627 [2206] | 360 [467] | 4862 | amc10-u1c02-make-it-smaller, scenes.py, S07_PatternsLie, 737; amc10-u2c02-rates-ratios, scenes.py, S01_Hook, 31 |
| .always | 0 [0] | 0 [0] | 0 |  |
| always_redraw | 1728 [2343] | 216 [287] | 7328 | alg1-slope-as-rate, scenes.py, S01_Hook, 48; alg1-slope-as-rate, style.py, S02_Points, 187 |
| f_always | 0 [0] | 0 [0] | 0 |  |
| always() | 0 [0] | 0 [0] | 0 |  |

| form | whole set: shape match, distinct [files] | P1 core: distinct [files] | sites (whole set) | examples (video, file, class, line) |
|---|---|---|---|---|
| PhaseFlow, any | 0 [0] | 0 [0] | 0 |  |
| B1 PhaseFlow on a follower or a group holding one | 0 [0] | 0 [0] | 0 |  |
| B2 morph with a following operand | 60 [79] | 3 [7] | 106 | amc10-u3c02-complement, scenes.py, S09_LineSolve, 655; amc10-u6c02-right-triangles, scenes.py, S03_Triples, 367; amc10-u6c03-similar-triangles, scenes.py, S02_ScaledCopies, 199 |
| B2, source follows | 48 [56] | 2 [4] | 76 | amc10-u3c02-complement, scenes.py, S09_LineSolve, 655; amc10-u6c02-right-triangles, scenes.py, S03_Triples, 367; amc10-u7c01-first-fifteen, scenes.py, S14_FloorSolve, 1222 |
| B2, target follows | 12 [23] | 1 [3] | 27 | amc10-u6c03-similar-triangles, scenes.py, S02_ScaledCopies, 199; amc10-u6c09-three-dimensions, repair/scenes.py, S12_MarbleSolve, 1255; amc10-u6c09-three-dimensions, scenes.py, S12_MarbleSolve, 1255 |
| B2, source and target follows | 1 [1] | 0 [0] | 3 | calcab-u5c06-optimization, scenes.py, S02_Objective, 158 |
| B2, add_updater, direct | 15 [19] | 2 [4] | 26 | amc10-u7c01-first-fifteen, scenes.py, S14_FloorSolve, 1222; ap1-u2c05-friction-springs, patch/2026-11-03-t195/scenes.py, S08_DirectionOfKinetic, 1852; ap1-u2c05-friction-springs, repair/scenes.py, S08_DirectionOfKinetic, 1852 |
| B2, add_updater, group | 5 [7] | 0 [0] | 7 | ap2-u10c01-charge-coulomb, scenes.py, S02_Rubbing, 141; apchem-u1c02-empirical-formulas-mixtures, repair/scenes.py, S10_HowPure, 1124; apchem-u1c02-empirical-formulas-mixtures, scenes.py, S10_HowPure, 1118 |
| B2, always_redraw, direct | 39 [52] | 1 [3] | 72 | amc10-u3c02-complement, scenes.py, S09_LineSolve, 655; amc10-u6c02-right-triangles, scenes.py, S03_Triples, 367; amc10-u6c03-similar-triangles, scenes.py, S02_ScaledCopies, 199 |
| B2, always_redraw, group | 1 [1] | 0 [0] | 1 | linalg-u3c01-orthogonality, scenes.py, S01_Hook, 113 |
| B2+ and a read moves during the play | 8 [11] | 0 [0] | 18 | ap1-u2c05-friction-springs, patch/2026-11-03-t195/scenes.py, S11_HookesLaw, 2399; ap1-u2c05-friction-springs, repair/scenes.py, S11_HookesLaw, 2399; ap1-u2c05-friction-springs, scenes.py, S11_HookesLaw, 2364 |
| B2+, animated in the play | 2 [2] | 0 [0] | 2 | c2-2-proof-fin-quant-b-d0-3ba6a3d3-20261114-102105-78b1, S17_EdgeTimesTrades.py, S17_EdgeTimesTrades, 220; regress-c422-02049f73-eval23-wxdjnw, S03_Nudge.py, S03_Nudge, 121 |
| B2+, a group holding it is animated in the play | 0 [0] | 0 [0] | 0 |  |
| B2+, it has a follow of its own | 7 [10] | 0 [0] | 17 | ap1-u2c05-friction-springs, patch/2026-11-03-t195/scenes.py, S11_HookesLaw, 2399; ap1-u2c05-friction-springs, repair/scenes.py, S11_HookesLaw, 2399; ap1-u2c05-friction-springs, scenes.py, S11_HookesLaw, 2364 |
| B2+, it is the morph's own source | 0 [0] | 0 [0] | 0 |  |
| B2+, add_updater | 2 [3] | 0 [0] | 4 | ap2-u10c01-charge-coulomb, scenes.py, S05_InverseSquare, 481; c43ctl-u9c01-kinetic-theory-ideal-gas, scenes.py, S03_RepeatHits, 336; local-c43-m5-control, scenes.py, S03_RepeatHits, 336 |
| B2+, always_redraw | 6 [8] | 0 [0] | 14 | ap1-u2c05-friction-springs, patch/2026-11-03-t195/scenes.py, S11_HookesLaw, 2399; ap1-u2c05-friction-springs, repair/scenes.py, S11_HookesLaw, 2399; ap1-u2c05-friction-springs, scenes.py, S11_HookesLaw, 2364 |
| B2+, source follows | 8 [11] | 0 [0] | 18 | ap1-u2c05-friction-springs, patch/2026-11-03-t195/scenes.py, S11_HookesLaw, 2399; ap1-u2c05-friction-springs, repair/scenes.py, S11_HookesLaw, 2399; ap1-u2c05-friction-springs, scenes.py, S11_HookesLaw, 2364 |
| B2+, target follows | 0 [0] | 0 [0] | 0 |  |
| B2+, source and target follows | 0 [0] | 0 [0] | 0 |  |

B2+ by morph class (sites): TransformFromCopy 9, ReplacementTransform 6, Transform 3
