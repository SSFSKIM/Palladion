# The ratio rerun of the 793 exact-pass scenes (a run of the mirror)

Scenes rerun: 793 [1032] of 793 [1032]; no record: 0; not run: 0; admission verdict no longer builds on exact: 0.

**Still pass** (no decided trigger fires): **605 [801]**.

| trigger | fires on | alone among the decided |
|---|---|---|
| ratio | 31 [37] | 21 [27] |
| ratio_width | 123 [149] | 85 [100] |
| ratio_paint | 4 [6] | 2 [3] |
| fade_beside | 0 [0] | 0 [0] |
| bands | 1 [1] | 1 [1] |
| adjacent | 36 [45] | 13 [15] |
| fade_copied | 0 [0] | 0 [0] |
| fade_delayed | 0 [0] | 0 [0] |
| reveal | 0 [0] | 0 [0] |
| group | 9 [10] | 7 [8] |
| succession | 0 [0] | 0 [0] |
| stretch | 0 [0] | 0 [0] |
| tfc_offscreen | 37 [50] | 14 [20] |

`_check_as` of the morph as a lift (adjacent, fade_beside, ratio, ratio_paint, ratio_width): fires on 166 [202], the sole refusal of 141 [170].

Among `_check_as` fires: {'glyph': 191, 'construct': 192, 'not glyph': 84, 'helper': 83} (glyph: its pairs are glyphs of a Text or Tex; helper: a group in it was built outside construct).

**Refused by V5's lag PR's rule** (`refuse_lagged_glyphs`, ec739621b, as settled; `lag_refused`): **20 [24]** of the 793 [1032], against K1's static 0–1 [0–1]; of the still-pass scenes it refuses 16 [18], leaving 589 [783]. Lagged leaves whose subject holds or is part of a typeset: 659 [857]. Refused sites:

- `amc10-u1c01-answer-choices|scenes.py|S04_PiPose` style.py:62: FadeIn(lag_ratio=0.1) over group [['MathTex', 3], ['MathTex', 2], ['MathTex', 3], ['MathTex', 2], ['MathTex', 3], ['MathTex', 2], ['MathTex', 3], ['MathTex', 2]]: a typeset walked whole, 3 inked glyphs
- `amc10-u1c01-answer-choices|scenes.py|S08_TwentyPose` style.py:62: FadeIn(lag_ratio=0.1) over group [['MathTex', 3], ['MathTex', 2], ['MathTex', 3], ['MathTex', 2], ['MathTex', 3], ['MathTex', 2], ['MathTex', 3], ['MathTex', 2]]: a typeset walked whole, 3 inked glyphs
- `amc10-u1c02-make-it-smaller|scenes.py|S01_Hook` scenes.py:73: FadeIn(lag_ratio=0.15) over group [['Tex', 5], ['Tex', 5], ['Tex', 5], ['Tex', 6], ['Tex', 6]]: a typeset walked whole, 5 inked glyphs
- `amc10-u1c02-make-it-smaller|scenes.py|S09_BigSet` scenes.py:947: FadeIn(lag_ratio=0.15) over group [['Tex', 6], ['Tex', 6], ['Tex', 6], ['Tex', 6], ['Tex', 6]]: a typeset walked whole, 6 inked glyphs
- `amc10-u1c02-make-it-smaller|scenes.py|S12_Recap` scenes.py:1235: FadeIn(lag_ratio=0.4) over group [['Tex', 14], ['Tex', 17]]: a typeset walked whole, 14 inked glyphs
- `amc10-u3c05-counting-two-ways|scenes.py|S01_MagicPose` style.py:44: FadeIn(lag_ratio=0.12) over group [['MathTex', 3], ['MathTex', 2], ['MathTex', 2], ['MathTex', 2], ['MathTex', 2], ['MathTex', 2], ['MathTex', 2], ['MathTex', 2]]: a typeset walked whole, 3 inked glyphs
- `amc10-u3c05-counting-two-ways|scenes.py|S01_MagicPose` style.py:44: FadeIn(lag_ratio=0.15) over group [['Tex', 4], ['Tex', 4], ['Tex', 5], ['Tex', 5], ['Tex', 5]]: a typeset walked whole, 4 inked glyphs
- `amc10-u3c05-counting-two-ways|scenes.py|S05_DodecaPose` style.py:44: FadeIn(lag_ratio=0.15) over group [['Tex', 4], ['Tex', 4], ['Tex', 4], ['Tex', 4], ['Tex', 4]]: a typeset walked whole, 4 inked glyphs
- `amc10-u3c05-counting-two-ways|scenes.py|S09_TowerPose` style.py:44: FadeIn(lag_ratio=0.3) over group [['MathTex', 5], ['MathTex', 8]]: a typeset walked whole, 5 inked glyphs
- `amc10-u3c05-counting-two-ways|scenes.py|S09_TowerPose` style.py:44: FadeIn(lag_ratio=0.15) over group [['Tex', 5], ['Tex', 6], ['Tex', 6], ['Tex', 8], ['Tex', 9]]: a typeset walked whole, 5 inked glyphs
- `amc10-u3c05-counting-two-ways|scenes.py|S12_UpnoPose` style.py:44: FadeIn(lag_ratio=0.15) over group [['Tex', 6], ['Tex', 5], ['Tex', 4], ['Tex', 4], ['Tex', 6]]: a typeset walked whole, 6 inked glyphs
- `amc10-u5c03-parity|repair/scenes.py|S06_LucasSolve` repair/scenes.py:571: FadeIn(lag_ratio=0.2) over group [['Text', 1], ['Tex', 3], ['Text', 1], ['Tex', 4]]: a typeset walked whole, 3 inked glyphs
- `amc10-u5c04-remainders-cycles|scenes.py|S08_ProcessPose` scenes.py:766: FadeIn(lag_ratio=0.25) over Tex [['Tex', 311]]: a typeset walked whole, 311 inked glyphs
- `amc10-u5c04-remainders-cycles|scenes.py|S10_BinsPose` scenes.py:940: FadeIn(lag_ratio=0.25) over Tex [['Tex', 352]]: a typeset walked whole, 352 inked glyphs
- `amc10-u5c04-remainders-cycles|scenes.py|S12_BasePose` scenes.py:1087: FadeIn(lag_ratio=0.3) over Tex [['Tex', 137]]: a typeset walked whole, 137 inked glyphs
- `apchem-u8c03-acid-base-reactions-titrations|scenes.py|S04_ReactFirst` scenes.py:563: FadeIn(lag_ratio=0.3) over group [['Tex', 6], ['Tex', 6], ['Tex', 5]]: a typeset walked whole, 6 inked glyphs
- `c2-2-proof-fin-quant-b-d0-3ba6a3d3-20261114-102105-78b1|S27_IndiaCase.py|S27_IndiaCase` S27_IndiaCase.py:182: FadeIn(lag_ratio=0.3) over group [['Text', 9], ['Text', 19], ['Text', 14]]: a typeset walked whole, 9 inked glyphs
- `c2-2-proof-fin-quant-b-d0-3ba6a3d3-20261114-102105-78b1|S27_IndiaCase.py|S27_IndiaCase` S27_IndiaCase.py:207: FadeIn(lag_ratio=0.3) over group [['Text', 7], ['Text', 9], ['Text', 13], ['Text', 19]]: a typeset walked whole, 7 inked glyphs
- `c2-2-proof-owner-quant-firms-d0-2dffbb86-20261109-050448-7cbd|S32_YourIdea.py|S32_YourIdea` S32_YourIdea.py:78: FadeIn(lag_ratio=0.6) over group [['Text', 17], ['Text', 17]]: a typeset walked whole, 17 inked glyphs
- `c2-2-proof-owner-quant-firms-d0-2dffbb86-20261109-050448-7cbd|S32_YourIdea.py|S32_YourIdea` S32_YourIdea.py:81: FadeIn(lag_ratio=0.6) over group [['Text', 15], ['Text', 12]]: a typeset walked whole, 15 inked glyphs
- `c2-2-proof-owner-quant-firms-d0-2dffbb86-20261109-050448-7cbd|S32_YourIdea.py|S32_YourIdea` S32_YourIdea.py:84: FadeIn(lag_ratio=0.6) over group [['Text', 17], ['Text', 15]]: a typeset walked whole, 17 inked glyphs
- `c2-2-proof-owner-quant-firms-d0-2dffbb86-20261109-050448-7cbd|S32_YourIdea.py|S32_YourIdea` S32_YourIdea.py:88: FadeIn(lag_ratio=0.85) over group [['Text', 20], ['Text', 15]]: a typeset walked whole, 20 inked glyphs
- `c2-2-proof-owner-quant-firms-d0-2dffbb86-20261109-050448-7cbd|S32_YourIdea.py|S32_YourIdea` S32_YourIdea.py:115: FadeIn(lag_ratio=0.6) over group [['Text', 13], ['Text', 14]]: a typeset walked whole, 13 inked glyphs
- `c2-2-proof-owner-quant-firms-d0-2dffbb86-20261109-050448-7cbd|S32_YourIdea.py|S32_YourIdea` S32_YourIdea.py:116: FadeIn(lag_ratio=0.6) over group [['Text', 23], ['Text', 19]]: a typeset walked whole, 23 inked glyphs
- `c2-2-proof-rlay-interest-rates-d0-2dffbb86-20261111-193719-0c32|S11_RatesFollow.py|S11_RatesFollow` S11_RatesFollow.py:88: FadeIn(lag_ratio=0.2) over group [['Text', 9], ['Text', 10], ['Text', 14]]: a typeset walked whole, 9 inked glyphs
- `linalg-u1c02-elimination|repair/scenes.py|S10_Inverse` repair/scenes.py:1227: FadeIn(lag_ratio=0.3) over group [['Text', 3], ['Text', 4], ['MathTex', 1], ['Text', 4]]: a typeset walked whole, 3 inked glyphs
- `linalg-u1c02-elimination|repair/scenes.py|S10_Inverse` repair/scenes.py:1229: FadeIn(lag_ratio=0.3) over group [['Text', 3], ['Text', 4], ['MathTex', 1], ['Text', 4]]: a typeset walked whole, 3 inked glyphs
- `scratch-kube23-assembled|S08_AskByName.py|S08_AskByName` S08_AskByName.py:48: FadeIn(lag_ratio=0.5) over group [['Text', 14], ['Text', 13]]: a typeset walked whole, 14 inked glyphs
- `scratch-kube23-assembled|S08_AskByName.py|S08_AskByName` S08_AskByName.py:78: FadeIn(lag_ratio=0.4) over group [['Text', 8], ['Text', 8], ['Text', 8]]: a typeset walked whole, 8 inked glyphs
- `scratch-kube23-assembled|S25_BeyondOnePod.py|S25_BeyondOnePod` S25_BeyondOnePod.py:78: FadeIn(lag_ratio=0.2) over group [['Text', 5], ['Text', 5], ['Text', 5], ['Text', 5]]: a typeset walked whole, 5 inked glyphs
- `scratch-kube23-assembled|S25_BeyondOnePod.py|S25_BeyondOnePod` S25_BeyondOnePod.py:78: FadeIn(lag_ratio=0.2) over group [['Text', 3], ['Text', 3], ['Text', 3], ['Text', 4]]: a typeset walked whole, 3 inked glyphs
- `scratch-kube23-assembled|S25_BeyondOnePod.py|S25_BeyondOnePod` S25_BeyondOnePod.py:131: FadeIn(lag_ratio=0.4) over group [['Text', 24], ['Text', 25]]: a typeset walked whole, 24 inked glyphs

Lagged leaves by form, refusing family (none: a reveal or another form the PR does not ask), subject kind:

- Write, none, MathTex: 486 [639]
- Write, none, Tex: 209 [287]
- Write, none, Text: 141 [177]
- Write, none, group: 140 [203]
- Create, none, group: 71 [83]
- FadeIn, fading, group: 18 [22]
- FadeIn, fading, Tex: 3 [3]
- Write, none, part of Tex: 1 [1]
- Create, none, MathTex: 1 [1]
- Write, none, part of Text: 1 [1]
- Write, none, part of MathTex: 1 [1]

Hook errors (counted, never raised): none.
