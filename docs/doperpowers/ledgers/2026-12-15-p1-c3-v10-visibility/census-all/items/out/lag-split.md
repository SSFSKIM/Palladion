# The lag PR's refusals among the exact-pass scenes, split (a run of the mirror, source read at each site)

Refused by V5's lag PR's rule (`refuse_lagged_glyphs`, ec739621b, as settled): **20 [24]**, 32 sites (sites deduplicated per scene by line and fields), of the 793 [1032] that build on exact.

### By family

| | scenes [files] | sites |
|---|---|---|
| fades | 20 [24] | 32 |

### By subject

| | scenes [files] | sites |
|---|---|---|
| MathTex/Tex inside a group | 11 [12] | 13 |
| a Text inside a group | 6 [9] | 16 |
| MathTex/Tex | 3 [3] | 3 |

### By how the subject was built (the source at the site)

| | scenes [files] | sites |
|---|---|---|
| no FadeIn(...) call at the site | 6 [6] | 8 |
| a literal VGroup(...) of call (.arrange()) | 3 [5] | 4 |
| tuple unpacking | 3 [3] | 3 |
| a slice or index | 3 [3] | 3 |
| a literal VGroup(...) of call | 2 [3] | 3 |
| a helper's return value | 1 [1] | 6 |
| a literal VGroup(...) of Subscript | 1 [1] | 1 |
| a comprehension or *list (.arrange()) (.move_to()) | 1 [2] | 1 |
| a comprehension or *list | 1 [2] | 2 |
| a helper's return value (.move_to()) | 1 [2] | 1 |

### Against K1's strict static rule (0–1 [0–1])

K1's rule, as relayed, finds 4 [6] (6 sites) of these; it misses 16 [18] (26 sites). What hid them:

| construct | scenes [files] | sites |
|---|---|---|
| the form is not called at the site's statement | 6 [6] | 8 |
| a helper's return value (cell) | 1 [1] | 6 |
| a slice or index of a typeset | 4 [4] | 4 |
| tuple unpacking | 3 [3] | 3 |
| a group built from *list | 2 [4] | 3 |
| a helper's return value (T) | 1 [2] | 1 |
| a helper's return value (panel) | 1 [2] | 1 |

### Every refused site

- `linalg-u1c02-elimination|repair/scenes.py|S10_Inverse` repair/scenes.py:1227: FadeIn(lag_ratio=0.3), a Text inside a group [['Text', 3], ['Text', 4], ['MathTex', 1], ['Text', 4]]: a typeset walked whole, 3 inked glyphs; built as a literal VGroup(...) of call (.arrange()); K1 finds it
- `linalg-u1c02-elimination|repair/scenes.py|S10_Inverse` repair/scenes.py:1229: FadeIn(lag_ratio=0.3), a Text inside a group [['Text', 3], ['Text', 4], ['MathTex', 1], ['Text', 4]]: a typeset walked whole, 3 inked glyphs; built as a literal VGroup(...) of call (.arrange()); K1 finds it
- `amc10-u1c01-answer-choices|scenes.py|S04_PiPose` style.py:62: FadeIn(lag_ratio=0.1), MathTex/Tex inside a group [['MathTex', 3], ['MathTex', 2], ['MathTex', 3], ['MathTex', 2], ['MathTex', 3], ['MathTex', 2], ['MathTex', 3], ['MathTex', 2]]: a typeset walked whole, 3 inked glyphs; built as no FadeIn(...) call at the site; K1 misses it: the form is not called at the site's statement
- `amc10-u1c01-answer-choices|scenes.py|S08_TwentyPose` style.py:62: FadeIn(lag_ratio=0.1), MathTex/Tex inside a group [['MathTex', 3], ['MathTex', 2], ['MathTex', 3], ['MathTex', 2], ['MathTex', 3], ['MathTex', 2], ['MathTex', 3], ['MathTex', 2]]: a typeset walked whole, 3 inked glyphs; built as no FadeIn(...) call at the site; K1 misses it: the form is not called at the site's statement
- `amc10-u1c02-make-it-smaller|scenes.py|S01_Hook` scenes.py:73: FadeIn(lag_ratio=0.15), MathTex/Tex inside a group [['Tex', 5], ['Tex', 5], ['Tex', 5], ['Tex', 6], ['Tex', 6]]: a typeset walked whole, 5 inked glyphs; built as tuple unpacking; K1 misses it: tuple unpacking
- `amc10-u1c02-make-it-smaller|scenes.py|S12_Recap` scenes.py:1235: FadeIn(lag_ratio=0.4), MathTex/Tex inside a group [['Tex', 14], ['Tex', 17]]: a typeset walked whole, 14 inked glyphs; built as a literal VGroup(...) of call (.arrange()); K1 finds it
- `amc10-u1c02-make-it-smaller|scenes.py|S09_BigSet` scenes.py:947: FadeIn(lag_ratio=0.15), MathTex/Tex inside a group [['Tex', 6], ['Tex', 6], ['Tex', 6], ['Tex', 6], ['Tex', 6]]: a typeset walked whole, 6 inked glyphs; built as tuple unpacking; K1 misses it: tuple unpacking
- `amc10-u3c05-counting-two-ways|scenes.py|S05_DodecaPose` style.py:44: FadeIn(lag_ratio=0.15), MathTex/Tex inside a group [['Tex', 4], ['Tex', 4], ['Tex', 4], ['Tex', 4], ['Tex', 4]]: a typeset walked whole, 4 inked glyphs; built as no FadeIn(...) call at the site; K1 misses it: the form is not called at the site's statement
- `amc10-u3c05-counting-two-ways|scenes.py|S09_TowerPose` style.py:44: FadeIn(lag_ratio=0.3), MathTex/Tex inside a group [['MathTex', 5], ['MathTex', 8]]: a typeset walked whole, 5 inked glyphs; built as no FadeIn(...) call at the site; K1 misses it: the form is not called at the site's statement
- `amc10-u3c05-counting-two-ways|scenes.py|S09_TowerPose` style.py:44: FadeIn(lag_ratio=0.15), MathTex/Tex inside a group [['Tex', 5], ['Tex', 6], ['Tex', 6], ['Tex', 8], ['Tex', 9]]: a typeset walked whole, 5 inked glyphs; built as no FadeIn(...) call at the site; K1 misses it: the form is not called at the site's statement
- `amc10-u3c05-counting-two-ways|scenes.py|S01_MagicPose` style.py:44: FadeIn(lag_ratio=0.12), MathTex/Tex inside a group [['MathTex', 3], ['MathTex', 2], ['MathTex', 2], ['MathTex', 2], ['MathTex', 2], ['MathTex', 2], ['MathTex', 2], ['MathTex', 2]]: a typeset walked whole, 3 inked glyphs; built as no FadeIn(...) call at the site; K1 misses it: the form is not called at the site's statement
- `amc10-u3c05-counting-two-ways|scenes.py|S01_MagicPose` style.py:44: FadeIn(lag_ratio=0.15), MathTex/Tex inside a group [['Tex', 4], ['Tex', 4], ['Tex', 5], ['Tex', 5], ['Tex', 5]]: a typeset walked whole, 4 inked glyphs; built as no FadeIn(...) call at the site; K1 misses it: the form is not called at the site's statement
- `amc10-u3c05-counting-two-ways|scenes.py|S12_UpnoPose` style.py:44: FadeIn(lag_ratio=0.15), MathTex/Tex inside a group [['Tex', 6], ['Tex', 5], ['Tex', 4], ['Tex', 4], ['Tex', 6]]: a typeset walked whole, 6 inked glyphs; built as no FadeIn(...) call at the site; K1 misses it: the form is not called at the site's statement
- `amc10-u5c03-parity|repair/scenes.py|S06_LucasSolve` repair/scenes.py:571: FadeIn(lag_ratio=0.2), MathTex/Tex inside a group [['Text', 1], ['Tex', 3], ['Text', 1], ['Tex', 4]]: a typeset walked whole, 3 inked glyphs; built as a literal VGroup(...) of call; K1 finds it
- `amc10-u5c04-remainders-cycles|scenes.py|S08_ProcessPose` scenes.py:766: FadeIn(lag_ratio=0.25), MathTex/Tex [['Tex', 311]]: a typeset walked whole, 311 inked glyphs; built as a slice or index; K1 misses it: a slice or index of a typeset
- `amc10-u5c04-remainders-cycles|scenes.py|S12_BasePose` scenes.py:1087: FadeIn(lag_ratio=0.3), MathTex/Tex [['Tex', 137]]: a typeset walked whole, 137 inked glyphs; built as a slice or index; K1 misses it: a slice or index of a typeset
- `amc10-u5c04-remainders-cycles|scenes.py|S10_BinsPose` scenes.py:940: FadeIn(lag_ratio=0.25), MathTex/Tex [['Tex', 352]]: a typeset walked whole, 352 inked glyphs; built as a slice or index; K1 misses it: a slice or index of a typeset
- `apchem-u8c03-acid-base-reactions-titrations|scenes.py|S04_ReactFirst` scenes.py:563: FadeIn(lag_ratio=0.3), MathTex/Tex inside a group [['Tex', 6], ['Tex', 6], ['Tex', 5]]: a typeset walked whole, 6 inked glyphs; built as tuple unpacking; K1 misses it: tuple unpacking
- `c2-2-proof-fin-quant-b-d0-3ba6a3d3-20261114-102105-78b1|S27_IndiaCase.py|S27_IndiaCase` S27_IndiaCase.py:182: FadeIn(lag_ratio=0.3), a Text inside a group [['Text', 9], ['Text', 19], ['Text', 14]]: a typeset walked whole, 9 inked glyphs; built as a literal VGroup(...) of call; K1 finds it
- `c2-2-proof-fin-quant-b-d0-3ba6a3d3-20261114-102105-78b1|S27_IndiaCase.py|S27_IndiaCase` S27_IndiaCase.py:207: FadeIn(lag_ratio=0.3), a Text inside a group [['Text', 7], ['Text', 9], ['Text', 13], ['Text', 19]]: a typeset walked whole, 7 inked glyphs; built as a literal VGroup(...) of call; K1 finds it
- `c2-2-proof-owner-quant-firms-d0-2dffbb86-20261109-050448-7cbd|S32_YourIdea.py|S32_YourIdea` S32_YourIdea.py:78: FadeIn(lag_ratio=0.6), a Text inside a group [['Text', 17], ['Text', 17]]: a typeset walked whole, 17 inked glyphs; built as a helper's return value; K1 misses it: a helper's return value (cell)
- `c2-2-proof-owner-quant-firms-d0-2dffbb86-20261109-050448-7cbd|S32_YourIdea.py|S32_YourIdea` S32_YourIdea.py:81: FadeIn(lag_ratio=0.6), a Text inside a group [['Text', 15], ['Text', 12]]: a typeset walked whole, 15 inked glyphs; built as a helper's return value; K1 misses it: a helper's return value (cell)
- `c2-2-proof-owner-quant-firms-d0-2dffbb86-20261109-050448-7cbd|S32_YourIdea.py|S32_YourIdea` S32_YourIdea.py:84: FadeIn(lag_ratio=0.6), a Text inside a group [['Text', 17], ['Text', 15]]: a typeset walked whole, 17 inked glyphs; built as a helper's return value; K1 misses it: a helper's return value (cell)
- `c2-2-proof-owner-quant-firms-d0-2dffbb86-20261109-050448-7cbd|S32_YourIdea.py|S32_YourIdea` S32_YourIdea.py:88: FadeIn(lag_ratio=0.85), a Text inside a group [['Text', 20], ['Text', 15]]: a typeset walked whole, 20 inked glyphs; built as a helper's return value; K1 misses it: a helper's return value (cell)
- `c2-2-proof-owner-quant-firms-d0-2dffbb86-20261109-050448-7cbd|S32_YourIdea.py|S32_YourIdea` S32_YourIdea.py:115: FadeIn(lag_ratio=0.6), a Text inside a group [['Text', 13], ['Text', 14]]: a typeset walked whole, 13 inked glyphs; built as a helper's return value; K1 misses it: a helper's return value (cell)
- `c2-2-proof-owner-quant-firms-d0-2dffbb86-20261109-050448-7cbd|S32_YourIdea.py|S32_YourIdea` S32_YourIdea.py:116: FadeIn(lag_ratio=0.6), a Text inside a group [['Text', 23], ['Text', 19]]: a typeset walked whole, 23 inked glyphs; built as a helper's return value; K1 misses it: a helper's return value (cell)
- `c2-2-proof-rlay-interest-rates-d0-2dffbb86-20261111-193719-0c32|S11_RatesFollow.py|S11_RatesFollow` S11_RatesFollow.py:88: FadeIn(lag_ratio=0.2), a Text inside a group [['Text', 9], ['Text', 10], ['Text', 14]]: a typeset walked whole, 9 inked glyphs; built as a literal VGroup(...) of Subscript; K1 misses it: a slice or index of a typeset
- `scratch-kube23-assembled|S08_AskByName.py|S08_AskByName` S08_AskByName.py:48: FadeIn(lag_ratio=0.5), a Text inside a group [['Text', 14], ['Text', 13]]: a typeset walked whole, 14 inked glyphs; built as a literal VGroup(...) of call (.arrange()); K1 misses it: a helper's return value (T)
- `scratch-kube23-assembled|S08_AskByName.py|S08_AskByName` S08_AskByName.py:78: FadeIn(lag_ratio=0.4), a Text inside a group [['Text', 8], ['Text', 8], ['Text', 8]]: a typeset walked whole, 8 inked glyphs; built as a comprehension or *list (.arrange()) (.move_to()); K1 misses it: a group built from *list
- `scratch-kube23-assembled|S25_BeyondOnePod.py|S25_BeyondOnePod` S25_BeyondOnePod.py:78: FadeIn(lag_ratio=0.2), a Text inside a group [['Text', 5], ['Text', 5], ['Text', 5], ['Text', 5]]: a typeset walked whole, 5 inked glyphs; built as a comprehension or *list; K1 misses it: a group built from *list
- `scratch-kube23-assembled|S25_BeyondOnePod.py|S25_BeyondOnePod` S25_BeyondOnePod.py:78: FadeIn(lag_ratio=0.2), a Text inside a group [['Text', 3], ['Text', 3], ['Text', 3], ['Text', 4]]: a typeset walked whole, 3 inked glyphs; built as a comprehension or *list; K1 misses it: a group built from *list
- `scratch-kube23-assembled|S25_BeyondOnePod.py|S25_BeyondOnePod` S25_BeyondOnePod.py:131: FadeIn(lag_ratio=0.4), a Text inside a group [['Text', 24], ['Text', 25]]: a typeset walked whole, 24 inked glyphs; built as a helper's return value (.move_to()); K1 misses it: a helper's return value (panel)
