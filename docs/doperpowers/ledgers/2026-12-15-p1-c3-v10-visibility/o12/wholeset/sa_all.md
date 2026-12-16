# Shapes S and A over the whole owner set (a static shape match, not a run)

Population: 4232 distinct scenes [5674 entries]. Counts are scenes, distinct [entries]. Introducers read statically from the pinned release's source: Add, AddTextLetterByLetter, Create, DrawBorderThenFill, FadeIn, GrowArrow, GrowFromCenter, GrowFromEdge, GrowFromPoint, RemoveTextLetterByLetter, ShowPassingFlash, SpinInFromNothing, SpiralIn, TypeWithCursor, Uncreate, UntypeWithCursor, Unwrite, Write.

## S: two writers of one object or overlapping families in one play

All: 51 [71] scenes, 120 writer pairs.

By form and overlap:

| form | same object | group and member | overlapping families | parts of one group | any |
|---|---|---|---|---|---|
| .animate with a Fade | 3 [4] | 5 [8] | 0 [0] | 0 [0] | 8 [12] |
| Write with FadeIn | 0 [0] | 0 [0] | 0 [0] | 1 [1] | 1 [1] |
| two .animate | 0 [0] | 0 [0] | 1 [1] | 8 [14] | 9 [15] |
| other | 12 [15] | 9 [12] | 0 [0] | 15 [20] | 36 [47] |
| any | 15 [19] | 14 [20] | 1 [1] | 21 [31] | 51 [71] |

Writer pairs (writer 1 before writer 2 in the play's arguments; wrappers above either writer):

| writer 1 | writer 2 | overlap | wrappers | scenes | examples |
|---|---|---|---|---|---|
| `.animate.set_color` | `.animate.set_color` | parts of one group | none | 4 [7] | `amc10-u1c01-answer-choices/source/scenes.py:341` S06_PiSize; `amc10-u5c02-divisibility-gcd/source/scenes.py:543` S06_Factorial |
| `.animate.set_color` | `Indicate` | same object | none | 4 [4] | `amc10-u1c02-make-it-smaller/source/scenes.py:392` S04_NoDependence; `amc10-u3c02-complement/source/scenes.py:637` S09_LineSolve |
| `Indicate` | `Indicate` | parts of one group | none | 4 [4] | `amc10-u4c04-which-idea-counting/source/scenes.py:621` S07_LinesBound; `ap2-u14c03-superposition-standing-waves/source/scenes.py:802` S08_StringHarmonics |
| `FadeIn` | `Indicate` | same object | none | 3 [3] | `calcab-u1c01-instant-change/source/scenes.py:470` S03_Shrink; `pilot-holdb-u3c01-kinetic-energy-work-k1/source/scenes.py:981` S08_WorkEnergyTheorem |
| `.animate.move_to` | `.animate.move_to` | parts of one group | none | 2 [4] | `amc10-u3c03-overcounting/source/scenes.py:1339` S19_VanDerange; `apchem-u4c01-evidence-equations-particulate/source/scenes.py:1027` S06_Charge |
| `.animate.set_color` | `Indicate` | group and member | none | 2 [2] | `amc10-u7c02-sixteen-to-twenty/source/scenes.py:839` S11_P18Primes; `c2-2-proof-owner-bell-curves-d0-7fcd2e51-20261122-000315-de1d/source/S23_WhenTheBellFails.py:143` S23_WhenTheBellFails |
| `.animate.set_opacity` | `.animate.set_opacity` | parts of one group | none | 2 [2] | `amc10-u1c01-answer-choices/source/scenes.py:372` S06_PiSize; `pilot-r1a-u2c01-defining-derivative-k1/source/scenes.py:756` S05_Algebra |
| `FadeIn` | `FadeIn` | parts of one group | none | 2 [3] | `apchem-u1c01-moles-mass-spectra/source/scenes.py:668` S07_WeightedMean; `regress-g2-w8-eval936-2lb9z8/source/S04_WhyFew.py:64` S04_WhyFew |
| `FadeOut` | `FadeOut` | parts of one group | none | 2 [3] | `apchem-u4c01-evidence-equations-particulate/source/scenes.py:1374` S09_SameEvent; `calcab-u6c05-antiderivatives/source/scenes.py:391` S04_AllOfThem |
| `FadeOut` | `ReplacementTransform` | parts of one group | none | 2 [2] | `apchem-u2c01-bonds-potential-energy/source/scenes.py:964` S08_DownAGroup; `calcab-u6c05-antiderivatives/source/scenes.py:391` S04_AllOfThem |
| `TransformFromCopy` | `TransformFromCopy` | parts of one group | none | 2 [3] | `apchem-u1c03-electron-configuration-pes/source/scenes.py:669` S06_Subshells; `linalg-u1c02-elimination/source/scenes.py:797` S07_EliminationMatrix |
| `.animate.become` | `.animate.become` | parts of one group | none | 1 [2] | `amc10-u5c02-divisibility-gcd/source/scenes.py:628` S07_FactorialSolve |
| `.animate.move_to` | `FadeOut` | same object | AnimationGroup, Succession | 1 [1] | `c2-2-proof-fin-quant-b-d0-3ba6a3d3-20261114-144603-ffc9/source/S12_QueueRace.py:108` S12_QueueRace |
| `.animate.scale` | `FadeOut` | group and member | none | 1 [2] | `apchem-u3c06-spectroscopy-photons-beer-lambert/source/scenes.py:1033` S09_Electronic |
| `.animate.set_fill` | `.animate.set_fill` | parts of one group | none | 1 [2] | `whitehole-u1c01-where-white-holes-come-from/source/scenes.py:846` S07_RealCollapse |
| `.animate.set_fill` | `.animate.set_stroke` | parts of one group | none | 1 [2] | `whitehole-u1c01-where-white-holes-come-from/source/scenes.py:846` S07_RealCollapse |
| `.animate.set_fill` | `Indicate` | group and member | none | 1 [1] | `amc10-u7c01-first-fifteen/source/scenes.py:1063` S12_CycleSolve |
| `.animate.set_stroke` | `.animate.set_stroke` | parts of one group | none | 1 [2] | `whitehole-u1c01-where-white-holes-come-from/source/scenes.py:846` S07_RealCollapse |
| `.animate.shift` | `.animate.shift` | overlapping families | none | 1 [1] | `apchem-u5c04-mechanisms-rate-law/source/scenes.py:244` S03_TwoSteps |
| `.animate.shift` | `FadeIn` | group and member | none | 1 [2] | `ap1-u2c03-second-law/source/scenes.py:1243` S10_Payoff |
| `ApplyMatrix` | `ApplyMatrix` | same object | none | 1 [1] | `regress-cand-abdfd910-eval46-3nmtvj/source/scene.py:577` S04_EveryRegion |
| `Create` | `Create` | parts of one group | none | 1 [2] | `amc10-u5c01-prime-factorization/source/scenes.py:144` S02_ExponentColumns |
| `Create` | `Indicate` | same object | none | 1 [2] | `linalg-u6c01-symmetric/source/scenes.py:125` S01_Hook |
| `FadeIn` | `.animate.move_to` | same object | none | 1 [1] | `amc10-u2c09-which-idea-algebra/source/scenes.py:1017` S16_P5Clue |
| `FadeIn` | `.animate.set_fill` | group and member | none | 1 [1] | `amc10-u2c09-which-idea-algebra/source/scenes.py:134` S02_Toolbox |
| `FadeIn` | `.animate.shift` | group and member | none | 1 [1] | `geminival-u1c01-moles-mass-spectra/source/scenes.py:183` S02_CountingByWeighing |
| `FadeIn` | `.animate.shift` | same object | none | 1 [2] | `apchem-u8c02-weak-acid-base-equilibria/source/scenes.py:201` S02_ProtonTransfer |
| `FadeIn` | `FadeIn` | group and member | none | 1 [1] | `linalg-u7c01-fourier/source/scenes.py:482` S06_RootsOfUnity |
| `FadeIn` | `Rotate` | group and member | none | 1 [1] | `c2-2-proof-d2-white-holes-d1-d93432a3-20261102-201720-ea42/source/S11_WhatWouldWeSee.py:133` S11_WhatWouldWeSee |
| `FadeIn` | `TransformFromCopy` | parts of one group | none | 1 [2] | `apchem-u5c03-collisions-energy-profile/source/scenes.py:1122` S10_Molecularity |
| `FadeIn` | `Write` | parts of one group | none | 1 [1] | `apchem-u6c04-formation-enthalpies-hess/source/scenes.py:700` S06_Methane |
| `FadeOut` | `.animate.shift` | group and member | none | 1 [2] | `linalg-u1c02-elimination/source/scenes.py:1087` S09_Associativity |
| `FadeOut` | `Indicate` | parts of one group | none | 1 [1] | `linalg-u7c03-applied/source/scenes.py:978` S10_Sparsity |
| `GrowFromCenter` | `Write` | group and member | none | 1 [1] | `linalg-u7c01-fourier/source/scenes.py:127` S02_BrokenLength |
| `Rotate` | `.animate.set_fill` | same object | none | 1 [2] | `whitehole-u1c01-where-white-holes-come-from/source/scenes.py:63` S01_Hook |
| `Rotate` | `.animate.set_opacity` | group and member | none | 1 [2] | `apchem-u3c04-solutions-molarity-representations/source/scenes.py:772` S07_Flask |
| `Rotate` | `.animate.set_stroke` | same object | none | 1 [2] | `apchem-u9c01-entropy/source/scenes.py:161` S01_Hook |
| `Write` | `.animate.next_to` | group and member | none | 1 [2] | `amc10-u3c03-overcounting/source/scenes.py:877` S13_TeamsSolve |
| `Write` | `.animate.set_color` | group and member | none | 1 [2] | `amc10-u5c06-integer-equations/source/scenes.py:1446` S20_FactorialFinish |
| `Write` | `.animate.set_color` | same object | none | 1 [1] | `amc10-u4c02-step-by-step/source/scenes.py:337` S04_AddPaths |
| `Write` | `Write` | parts of one group | none | 1 [1] | `apchem-u6c04-formation-enthalpies-hess/source/scenes.py:700` S06_Methane |

## A: reuse after replacement (O12's match)

| kind | scenes | sites | examples |
|---|---|---|---|
| A-morph | 2 [3] | 3 | `calcab-u6c01-accumulation/source/scenes.py:787` S06_Units; `whitehole-a2-u1c01-where-white-holes-come-from/source/scenes.py:1564` S13_Rewind |
| A-play | 1 [1] | 1 | `ap2-u14c03-superposition-standing-waves/source/scenes.py:1083` S10_OpenPipe |
| A-add | 0 [0] | 0 |  |
| any | 3 [4] | 4 | |
