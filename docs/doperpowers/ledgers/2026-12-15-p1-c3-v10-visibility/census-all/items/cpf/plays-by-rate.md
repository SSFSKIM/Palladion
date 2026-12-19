# Plays per scene at 30 fps and at own fps (copies facts recorder, CE-side; no SDK head)

Scenes in both runs: 793 | 793. Plays: 21,239 at 30 fps, 21,230 at own fps. Scenes whose play count differs: 16; their plays over a carrier: 0 at 30 fps, 0 at own fps.

| scene | own fps | plays at 30 fps | plays at own fps | clock reads in the video's sources |
|---|---|---|---|---|
| `amc10-u1c03-deduction\|scenes.py\|S01_Hook` | 15 | 18 | 17 | scenes.py:921, style.py:147, style.py:148 |
| `amc10-u3c04-choosing\|scenes.py\|S04_CarrPose` | 15 | 8 | 9 | style.py:57, style.py:58 |
| `amc10-u5c01-prime-factorization\|repair/scenes.py\|S06_FactorialLayers` | 15 | 49 | 50 | style.py:186, style.py:187, repair/style.py:186, repair/style.py:187 |
| `amc10-u6c09-three-dimensions\|repair/scenes.py\|S07_TowerSolve` | 15 | 42 | 41 | scenes.py:656, style.py:68, style.py:69, style.py:72 (+6) |
| `ap1-u2c01-systems-cm-fbds\|repair/scenes.py\|S08_FBDRules` | 60 | 47 | 46 | style.py:91, style.py:92, repair/style.py:91, repair/style.py:92 |
| `ap2-u15c01-blackbody-photoelectric\|repair/scenes.py\|S04_Wien` | 15 | 28 | 27 | scenes.py:312, scenes.py:313, scenes.py:314, scenes.py:315 (+22) |
| `c2-2-proof-rlay-interest-rates-d0-2dffbb86-20261111-193719-0c32\|S01_Hook.py\|S01_Hook` | 60 | 32 | 33 | S04_NewIOU.py:53, S04_NewIOU.py:59, S05_PriceSlides.py:52, S07_LongVsShort.py:80 (+113) |
| `calcab-u1c02-reading-limits\|repair/scenes.py\|S01_Hook` | 15 | 43 | 40 | repair/beat.py:70, repair/beat.py:71, repair/beat.py:79, repair/beat.py:80 (+4) |
| `calcab-u3c04-toolkit\|scenes.py\|S01_Hook` | 15 | 44 | 43 | style.py:88, style.py:89 |
| `calcab-u6c07-integration-strategy\|repair/scenes.py\|S03_FirstPayoff` | 15 | 30 | 28 | beat.py:51, beat.py:52, beat.py:55, beat.py:56 (+4) |
| `calcab-u6c07-integration-strategy\|repair/scenes.py\|S13_TrioAnswers` | 15 | 24 | 23 | beat.py:51, beat.py:52, beat.py:55, beat.py:56 (+4) |
| `calcab-u8c04-cross-sections\|scenes.py\|S07_Compare` | 10 | 24 | 25 | scenes.py:30, scenes.py:31 |
| `linalg-u5c01-eigen\|scenes.py\|S01_Hook` | 15 | 41 | 40 | style.py:77, style.py:85 |
| `local-chemcmp4-u8c04-structure-strength-ph-pka\|S09_Bases.py\|S09_Bases` | 60 | 42 | 41 | S02_LeftBehind.py:146, S02_LeftBehind.py:147, S08_OneRule.py:123, S08_OneRule.py:124 (+130) |
| `pilot-spec2-opus-u2c01-systems-cm-fbds\|scenes.py\|S11_ForcesAreInteractions` | 15 | 48 | 47 | scenes.py:2836, style.py:474, style.py:475, style.py:483 (+1) |
| `scratch-kube23-assembled\|S22_HelmChart.py\|S22_HelmChart` | 60 | 77 | 78 | S01_StillStanding.py:96, S01_StillStanding.py:97, S01_StillStanding.py:104, S01_StillStanding.py:105 (+253) |

Differing scenes with no clock read in their video's sources: 0.
