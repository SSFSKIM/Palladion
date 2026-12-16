# Owner-shape counts for P2's visible oracle controls: a conservative static shape match, not a scene run

Population: P1's core scenes, 432 [557] (distinct [with copies]). Introducers (manim's `introducer=True` defaults): Add, AddTextLetterByLetter, Create, DrawBorderThenFill, FadeIn, GrowArrow, GrowFromCenter, GrowFromEdge, GrowFromPoint, RemoveTextLetterByLetter, ShowPassingFlash, SpinInFromNothing, SpiralIn, TypeWithCursor, Uncreate, UntypeWithCursor, Unwrite, Write.

| shape | scenes | sites | of the scenes, P1 census: builds / refused / release-error |
|---|---|---|---|
| A-morph | 0 [0] | 0 | 0 [0] / 0 [0] / 0 [0] |
| A-play | 0 [0] | 0 | 0 [0] / 0 [0] / 0 [0] |
| A-add | 0 [0] | 0 | 0 [0] / 0 [0] / 0 [0] |
| B-morph | 0 [0] | 0 | 0 [0] / 0 [0] / 0 [0] |
| B-any | 1 [1] | 1 | 0 [0] / 1 [1] / 0 [0] |
| D-strict | 0 [0] | 0 | 0 [0] / 0 [0] / 0 [0] |
| D-broad | 6 [6] | 6 | 0 [0] / 6 [6] / 0 [0] |
| E | 1 [1] | 1 | 0 [0] / 1 [1] / 0 [0] |
| S-animate | 2 [3] | 4 | 0 [0] / 2 [3] / 0 [0] |
| S-introducers | 0 [0] | 0 | 0 [0] / 0 [0] / 0 [0] |
| S-other | 4 [4] | 5 | 0 [0] / 4 [4] / 0 [0] |
| T30 | 31 [42] | 65 | 0 [0] / 31 [42] / 0 [0] |
| T60 | 7 [8] | 16 | 0 [0] / 7 [8] / 0 [0] |

Every scene is refused at b60c79f4b in P1's census (default clock), so each count is of scenes a lift or a later admission would expose.

Uses (scenes naming the call anywhere in a reached function): AnimationGroup 13 [16]; FadeTransform 8 [11]; LaggedStart 139 [182]; ReplacementTransform 109 [126]; Succession 1 [1]

Per shape, up to 12 distinct-scene examples:

- B-any: apchem-u3c03-ideal-gas-kmt-real-gases S05_HeatAndAbsoluteZero (scenes.py:482: play run_time 0.01)
- D-broad: apchem-u1c01-moles-mass-spectra S03_Spectrometer (scenes.py:318: LaggedStart of Indicate over bars); c2-2-proof-fin-quant-b-d0-3ba6a3d3-20261114-102105-78b1 S07_FairValue (S07_FairValue.py:260: LaggedStart of .animate over dots); c2-2-proof-fin-rates-b-d0-3ba6a3d3-20261114-102719-fb90 S28_TheBanksChair (S28_TheBanksChair.py:116: LaggedStart of .animate over dots); c2-2-proof-fin-rates-b-d0-3ba6a3d3-20261114-102719-fb90 S32_QEandQT (S32_QEandQT.py:87: LaggedStart of .animate over coins); pilot-holdb-u3c01-kinetic-energy-work-k1 S09_AreaUnderGraph (scenes.py:1134: LaggedStart of Indicate over s1); regress-c416-581d9246-eval23-4wqm8h S01_Hook (S01_Hook.py:113: LaggedStart of Indicate over trail)
- E: c2-2-proof-owner-quant-firms-d0-2dffbb86-20261109-050448-7cbd S23_SharedRisk (S23_SharedRisk.py:167: FadeTransform 0.8 in a play of 1.2)
- S-animate: apchem-u9c01-entropy S01_Hook (patch/2026-11-03-t195/scenes.py:161: valve: Rotate, .animate); osc-fr S07_FR1_Formula (scenes.py:470: l1: TransformFromCopy, .animate); osc-fr S07_FR1_Formula (scenes.py:473: l2: TransformFromCopy, .animate)
- S-other: pilot-holdb-u3c01-kinetic-energy-work-k1 S01_Hook (scenes.py:197: speed: FadeIn, Circumscribe); pilot-holdb-u3c01-kinetic-energy-work-k1 S08_WorkEnergyTheorem (scenes.py:981: ln: FadeIn, Indicate); pilot-holdb-u3c01-kinetic-energy-work-k1 S08_WorkEnergyTheorem (scenes.py:983: lt: FadeIn, Indicate); pilot-holdb-u3c01-kinetic-energy-work-k1 S13_WhereItGoes (scenes.py:1673: snd: FadeIn, Indicate); pilot-walkb-u9c01-kinetic-theory-ideal-gas-k1 S05_AbsoluteZero (scenes.py:888: zero: FadeIn, Flash)
- T30: amc10-u5c03-parity S08_PolySolve (repair/scenes.py:811: play of 0.62 s); ap1-u2c05-friction-springs S04_TheCeiling (patch/2026-11-03-t195/scenes.py:684: play of 1.25 s); ap1-u2c05-friction-springs S06_KineticModel (patch/2026-11-03-t195/scenes.py:1158: play of 0.25 s); ap1-u2c05-friction-springs S06_KineticModel (patch/2026-11-03-t195/scenes.py:1162: play of 0.25 s); ap1-u2c05-friction-springs S08_DirectionOfKinetic (patch/2026-11-03-t195/scenes.py:1846: wait 2.15 s); ap1-u3c02-potential-energy S12_Payoff (repair/scenes.py:1332: play of 0.25 s); ap2-u11c04-capacitors-in-circuits S01_Hook (scenes.py:65: play of 0.35 s); ap2-u11c04-capacitors-in-circuits S12_Payoff (scenes.py:1340: play of 0.35 s); ap2-u14c04-diffraction-double-slit S09_SingleSlitPairing (patch/2026-12-01-s04-delta-label/scenes.py:1249: play of 0.45 s); ap2-u14c04-diffraction-double-slit S09_SingleSlitPairing (patch/2026-12-01-s04-delta-label/scenes.py:1250: play of 0.35 s); ap2-u15c02-photons-compton-matter-waves S11_ElectronFringes (scenes.py:1064: play of 0.75 s); ap2-u15c02-photons-compton-matter-waves S11_ElectronFringes (scenes.py:1070: play of 0.45 s)
- T60: amc10-u5c03-parity S08_PolySolve (repair/scenes.py:811: play of 0.62 s); apchem-u3c03-ideal-gas-kmt-real-gases S03_MoreMolecules (scenes.py:262: play of 0.62 s); apchem-u3c03-ideal-gas-kmt-real-gases S05_HeatAndAbsoluteZero (scenes.py:482: play of 0.01 s); pilot-holda-u3c01-kinetic-energy-work-k1 S12_ConservativeOrNot (scenes.py:1739: play of 1.7142857142857144 s); pilot-holda-u3c01-kinetic-energy-work-k1 S12_ConservativeOrNot (scenes.py:1745: play of 1.7142857142857144 s); pilot-r1a-u3c01-kinetic-energy-work-k1 S10_Payoff (scenes.py:1752: play of 0.12 s); pilot-r1a-u3c01-kinetic-energy-work-k1 S10_Payoff (scenes.py:1753: play of 0.12 s); pilot-r1a-u3c01-kinetic-energy-work-k1 S10_Payoff (scenes.py:1754: play of 0.12 s); pilot-r1a-u3c01-kinetic-energy-work-k1 S10_Payoff (scenes.py:1755: play of 0.12 s); pilot-r1a-u3c01-kinetic-energy-work-k1 S10_Payoff (scenes.py:1756: play of 0.12 s); pilot-r1a-u3c01-kinetic-energy-work-k1 S10_Payoff (scenes.py:1757: play of 0.12 s); pilot-r1a-u3c01-kinetic-energy-work-k1 S10_Payoff (scenes.py:1758: play of 0.12 s)
