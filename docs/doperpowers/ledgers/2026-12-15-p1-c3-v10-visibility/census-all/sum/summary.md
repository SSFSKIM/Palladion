# The whole-set census: a mirror, not an SDK build

Population: 4,232 [5,674] (distinct scenes [files, every copy counted]); P1's part (a distinct scene any of whose copies is one of P1's 557 updater-scene files): 432 [666]; the rest: 3,800 [5,008]. P1 keys outside the population: 0.

## exact: `Scene()` (frame_clock="exact", main's default), "builds today"

| verdict | whole set | P1's part | the rest |
|---|---|---|---|
| builds | 792 [1,031] | 0 [0] | 792 [1,031] |
| refused | 3,365 [4,551] | 431 [665] | 2,934 [3,886] |
| release-error | 0 [0] | 0 [0] | 0 [0] |
| release-error? | 73 [90] | 0 [0] | 73 [90] |
| crash | 2 [2] | 1 [1] | 1 [1] |

With every shape-match class switched off: builds 1,223 [1,616].

First refusal class (the class that refuses first in build order), ranked by the scenes it blocks first:

| first class | family | basis | whole set | P1's part | the rest |
|---|---|---|---|---|---|
| MANIM_IDIOM:always-redraw | idiom | run | 1,549 [2,087] | 206 [343] | 1,343 [1,744] |
| MANIM_IDIOM:state (shape) | idiom | shape | 700 [898] | 70 [108] | 630 [790] |
| MANIM_IDIOM:transforms | idiom | run | 292 [416] | 5 [6] | 287 [410] |
| MANIM_IDIOM:hooks (shape) | idiom | shape | 163 [297] | 16 [40] | 147 [257] |
| MANIM_IDIOM:updaters | idiom | run | 87 [101] | 24 [26] | 63 [75] |
| MANIM_IDIOM:scene (shape) | idiom | shape | 79 [98] | 7 [7] | 72 [91] |
| MANIM_IDIOM:state | idiom | run | 73 [103] | 9 [12] | 64 [91] |
| MANIM_IDIOM:hooks | idiom | run | 55 [55] | 0 [0] | 55 [55] |
| BASE_EDIT_AFTER_TIMELINE | diagnostic:BASE_EDIT_AFTER_TIMELINE | run | 54 [82] | 1 [1] | 53 [81] |
| TIME_VARYING_READ:construct | diagnostic:TIME_VARYING_READ | run | 50 [67] | 29 [41] | 21 [26] |
| scene-list:ModelStopped | scene-list | shape | 44 [55] | 0 [0] | 44 [55] |
| admission:clause-2 | updater-admission-clause-2 | run | 41 [56] | 16 [21] | 25 [35] |
| MANIM_IDIOM:points | idiom | run | 37 [53] | 20 [28] | 17 [25] |
| bake:live-copy | updater-refused | run | 34 [44] | 7 [9] | 27 [35] |
| MANIM_IDIOM:(no family) | idiom | run | 21 [35] | 2 [2] | 19 [33] |
| MANIM_IDIOM:Scene: timeline (shape) | idiom | shape | 21 [21] | 2 [2] | 19 [19] |
| BAKE_ANIMATED_READ | diagnostic:BAKE_ANIMATED_READ | run | 15 [18] | 4 [5] | 11 [13] |
| MANIM_IDIOM:updaters (shape) | idiom | shape | 12 [18] | 6 [7] | 6 [11] |
| MANIM_IDIOM:updaters as animations (shape) | idiom | shape | 11 [13] | 4 [4] | 7 [9] |
| scene-list:OwnerRefused | scene-list | run | 6 [6] | 0 [0] | 6 [6] |
| BAKE_MAKES_MOBJECT | diagnostic:BAKE_MAKES_MOBJECT | run | 5 [5] | 3 [3] | 2 [2] |
| PROPERTY_CONFLICT | engine | run | 5 [8] | 0 [0] | 5 [8] |
| MANIM_IDIOM:animate-state | idiom | run | 2 [3] | 0 [0] | 2 [3] |
| MANIM_IDIOM:config (shape) | idiom | shape | 2 [4] | 0 [0] | 2 [4] |
| bake:hold | updater-refused (re-raise) | run | 2 [3] | 0 [0] | 2 [3] |
| MANIM_IDIOM:base and timing | idiom | run | 1 [1] | 0 [0] | 1 [1] |
| MANIM_IDIOM:updaters as animations | idiom | run | 1 [1] | 0 [0] | 1 [1] |
| bake:two-writers | updater-refused (built elsewhere) | run | 1 [1] | 0 [0] | 1 [1] |
| traced:_refuse_stranded | updater-refused | run | 1 [1] | 0 [0] | 1 [1] |
| traced:_refuse_transform | updater-refused | run | 1 [1] | 0 [0] | 1 [1] |

By group: `builds gained if the group alone is lifted` counts the scenes that build with every class of the group switched off (the group is their only blocker); `fires on` counts the scenes the group still refuses with every class outside it switched off.

| group | builds gained if the group alone is lifted | fires on |
|---|---|---|
| MANIM_IDIOM (every family) | 1,094 [1,533] | 3,137 [4,247] |
| the updater path (admission clause 2, bake, traced) | 99 [128] | 1,532 [2,068] |
| TIME_VARYING_READ (construct) | 0 [0] | 1,039 [1,370] |
| BASE_EDIT_AFTER_TIMELINE | 27 [42] | 326 [451] |
| scene-list | 47 [56] | 224 [285] |
| PROPERTY_CONFLICT | 5 [8] | 55 [74] |

| class | family | basis | stage | fires | first | alone |
|---|---|---|---|---|---|---|
| MANIM_IDIOM:always-redraw | idiom | run | construct | 1,928 [2,614] | 1,549 [2,087] | 187 [255] |
| admission:clause-3 | updater-admission-clause-3 | run | routing | 1,233 [1,699] | 0 [0] | 3 [5] |
| admission:clause-4 | updater-admission-clause-4 | run | routing | 1,207 [1,564] | 0 [0] | 1 [1] |
| admission:clause-5 | updater-admission-clause-5 | run | routing | 1,067 [1,373] | 0 [0] | 0 [0] |
| MANIM_IDIOM:state (shape) | idiom | shape | construct | 1,065 [1,420] | 700 [898] | 130 [169] |
| TIME_VARYING_READ:construct | diagnostic:TIME_VARYING_READ | run | construct | 1,039 [1,370] | 50 [67] | 0 [0] |
| admission:clause-2 | updater-admission-clause-2 | run | updaters | 965 [1,353] | 41 [56] | 7 [7] |
| BAKE_ANIMATED_READ | diagnostic:BAKE_ANIMATED_READ | run | bake | 890 [1,154] | 15 [18] | 9 [11] |
| TIME_VARYING_READ:step-shape | diagnostic:TIME_VARYING_READ | shape | routing | 814 [1,133] | 0 [0] | 1 [1] |
| bake:hold | updater-refused (re-raise) | run | bake | 798 [1,048] | 2 [3] | 0 [0] |
| bake:live-copy | updater-refused | run | bake | 794 [1,043] | 34 [44] | 0 [0] |
| bake:two-writers | updater-refused (built elsewhere) | run | bake | 732 [959] | 1 [1] | 0 [0] |
| MANIM_IDIOM:transforms | idiom | run | construct | 718 [995] | 292 [416] | 171 [256] |
| BAKE_LIVE_OBJECT_WRITE | diagnostic:BAKE_LIVE_OBJECT_WRITE | run | bake | 572 [734] | 0 [0] | 0 [0] |
| MANIM_IDIOM:scene (shape) | idiom | shape | construct | 527 [681] | 79 [98] | 32 [43] |
| TIME_VARYING_READ:step | diagnostic:TIME_VARYING_READ | run | routing | 400 [545] | 0 [0] | 0 [0] |
| admission:clause-1 | updater-admission-clause-1 | run | routing | 364 [463] | 0 [0] | 0 [0] |
| BASE_EDIT_AFTER_TIMELINE | diagnostic:BASE_EDIT_AFTER_TIMELINE | run | construct | 326 [451] | 54 [82] | 27 [42] |
| MANIM_IDIOM:updaters | idiom | run | construct | 278 [342] | 87 [101] | 9 [10] |
| MANIM_IDIOM:hooks (shape) | idiom | shape | construct | 265 [436] | 163 [297] | 76 [138] |
| scene-list:ModelStopped | scene-list | shape | compile | 174 [221] | 44 [55] | 40 [49] |
| MANIM_IDIOM:state | idiom | run | construct | 155 [229] | 73 [103] | 5 [6] |
| BAKE_MAKES_MOBJECT | diagnostic:BAKE_MAKES_MOBJECT | run | bake | 144 [189] | 5 [5] | 0 [0] |
| MANIM_IDIOM:hooks | idiom | run | construct | 74 [74] | 55 [55] | 15 [15] |
| MANIM_IDIOM:points | idiom | run | construct | 64 [86] | 37 [53] | 5 [9] |
| PROPERTY_CONFLICT | engine | run | engine | 55 [74] | 5 [8] | 5 [8] |
| scene-list:OwnerRefused | scene-list | run | compile | 52 [67] | 6 [6] | 6 [6] |
| MANIM_IDIOM:animate-state | idiom | run | construct | 36 [48] | 2 [3] | 0 [0] |
| MANIM_IDIOM:Scene: timeline (shape) | idiom | shape | construct | 25 [25] | 21 [21] | 1 [1] |
| MANIM_IDIOM:updaters (shape) | idiom | shape | construct | 23 [30] | 12 [18] | 1 [1] |
| MANIM_IDIOM:(no family) | idiom | run | construct | 21 [35] | 21 [35] | 1 [2] |
| MANIM_IDIOM:updaters as animations (shape) | idiom | shape | construct | 20 [25] | 11 [13] | 1 [1] |
| MANIM_IDIOM:config (shape) | idiom | shape | construct | 18 [33] | 2 [4] | 1 [2] |
| MANIM_IDIOM:base and timing | idiom | run | construct | 7 [7] | 1 [1] | 0 [0] |
| MANIM_IDIOM:Scene: timeline | idiom | run | construct | 5 [6] | 0 [0] | 0 [0] |
| MANIM_IDIOM:updaters as animations | idiom | run | construct | 3 [3] | 1 [1] | 0 [0] |
| MANIM_IDIOM:output (shape) | idiom | shape | construct | 2 [3] | 0 [0] | 0 [0] |
| traced:_refuse_stranded | updater-refused | run | updaters | 2 [2] | 1 [1] | 1 [1] |
| MANIM_IDIOM:points (shape) | idiom | shape | construct | 1 [1] | 0 [0] | 0 [0] |
| MANIM_IDIOM:timeline | idiom | run | construct | 1 [1] | 0 [0] | 0 [0] |
| MANIM_IDIOM:updater-helpers (shape) | idiom | shape | construct | 1 [1] | 0 [0] | 0 [0] |
| traced:_check_writers(beside) | updater-refused | run | updaters | 1 [1] | 0 [0] | 0 [0] |
| traced:_refuse_transform | updater-refused | run | updaters | 1 [1] | 1 [1] | 0 [0] |

Updater path: bake 1,060 [1,381]; clause-2 586 [841]; no author updater 2,396 [3,197]; traced 115 [163]

## manim alone: `Scene(frame_clock="manim")`, the work list for the manim lowerings

| verdict | whole set | P1's part | the rest |
|---|---|---|---|
| builds | 783 [1,017] | 0 [0] | 783 [1,017] |
| refused | 3,374 [4,565] | 431 [665] | 2,943 [3,900] |
| release-error | 0 [0] | 0 [0] | 0 [0] |
| release-error? | 73 [90] | 0 [0] | 73 [90] |
| crash | 2 [2] | 1 [1] | 1 [1] |

With every shape-match class switched off: builds 1,207 [1,593].

First refusal class (the class that refuses first in build order), ranked by the scenes it blocks first:

| first class | family | basis | whole set | P1's part | the rest |
|---|---|---|---|---|---|
| MANIM_IDIOM:always-redraw | idiom | run | 1,549 [2,087] | 206 [343] | 1,343 [1,744] |
| MANIM_IDIOM:state (shape) | idiom | shape | 700 [898] | 70 [108] | 630 [790] |
| MANIM_IDIOM:transforms | idiom | run | 292 [416] | 5 [6] | 287 [410] |
| MANIM_IDIOM:hooks (shape) | idiom | shape | 163 [297] | 16 [40] | 147 [257] |
| MANIM_IDIOM:updaters | idiom | run | 87 [101] | 24 [26] | 63 [75] |
| MANIM_IDIOM:scene (shape) | idiom | shape | 79 [98] | 7 [7] | 72 [91] |
| MANIM_IDIOM:state | idiom | run | 73 [103] | 9 [12] | 64 [91] |
| MANIM_IDIOM:hooks | idiom | run | 55 [55] | 0 [0] | 55 [55] |
| BASE_EDIT_AFTER_TIMELINE | diagnostic:BASE_EDIT_AFTER_TIMELINE | run | 54 [82] | 1 [1] | 53 [81] |
| TIME_VARYING_READ:construct | diagnostic:TIME_VARYING_READ | run | 50 [67] | 29 [41] | 21 [26] |
| scene-list:ModelStopped | scene-list | shape | 44 [55] | 0 [0] | 44 [55] |
| admission:clause-2 | updater-admission-clause-2 | run | 41 [56] | 16 [21] | 25 [35] |
| MANIM_IDIOM:points | idiom | run | 37 [53] | 20 [28] | 17 [25] |
| bake:live-copy | updater-refused | run | 34 [44] | 7 [9] | 27 [35] |
| MANIM_IDIOM:(no family) | idiom | run | 21 [35] | 2 [2] | 19 [33] |
| MANIM_IDIOM:Scene: timeline (shape) | idiom | shape | 21 [21] | 2 [2] | 19 [19] |
| BAKE_ANIMATED_READ | diagnostic:BAKE_ANIMATED_READ | run | 15 [18] | 4 [5] | 11 [13] |
| MANIM_IDIOM:updaters (shape) | idiom | shape | 12 [18] | 6 [7] | 6 [11] |
| traced:frame_clock | updater-refused | run | 12 [18] | 0 [0] | 12 [18] |
| MANIM_IDIOM:updaters as animations (shape) | idiom | shape | 11 [13] | 4 [4] | 7 [9] |
| scene-list:OwnerRefused | scene-list | run | 6 [6] | 0 [0] | 6 [6] |
| BAKE_MAKES_MOBJECT | diagnostic:BAKE_MAKES_MOBJECT | run | 5 [5] | 3 [3] | 2 [2] |
| PROPERTY_CONFLICT | engine | run | 4 [6] | 0 [0] | 4 [6] |
| MANIM_IDIOM:animate-state | idiom | run | 2 [3] | 0 [0] | 2 [3] |
| MANIM_IDIOM:config (shape) | idiom | shape | 2 [4] | 0 [0] | 2 [4] |
| bake:hold | updater-refused (re-raise) | run | 2 [3] | 0 [0] | 2 [3] |
| MANIM_IDIOM:base and timing | idiom | run | 1 [1] | 0 [0] | 1 [1] |
| MANIM_IDIOM:updaters as animations | idiom | run | 1 [1] | 0 [0] | 1 [1] |
| bake:two-writers | updater-refused (built elsewhere) | run | 1 [1] | 0 [0] | 1 [1] |

By group: `builds gained if the group alone is lifted` counts the scenes that build with every class of the group switched off (the group is their only blocker); `fires on` counts the scenes the group still refuses with every class outside it switched off.

| group | builds gained if the group alone is lifted | fires on |
|---|---|---|
| MANIM_IDIOM (every family) | 1,041 [1,455] | 3,137 [4,247] |
| the updater path (admission clause 2, bake, traced) | 108 [142] | 1,660 [2,254] |
| TIME_VARYING_READ (construct) | 0 [0] | 1,039 [1,370] |
| BASE_EDIT_AFTER_TIMELINE | 27 [42] | 326 [451] |
| scene-list | 47 [56] | 224 [285] |
| PROPERTY_CONFLICT | 4 [6] | 55 [74] |

| class | family | basis | stage | fires | first | alone |
|---|---|---|---|---|---|---|
| MANIM_IDIOM:always-redraw | idiom | run | construct | 1,928 [2,614] | 1,549 [2,087] | 161 [221] |
| admission:clause-3 | updater-admission-clause-3 | run | routing | 1,233 [1,699] | 0 [0] | 0 [0] |
| admission:clause-4 | updater-admission-clause-4 | run | routing | 1,207 [1,564] | 0 [0] | 0 [0] |
| admission:clause-5 | updater-admission-clause-5 | run | routing | 1,067 [1,373] | 0 [0] | 0 [0] |
| MANIM_IDIOM:state (shape) | idiom | shape | construct | 1,065 [1,420] | 700 [898] | 129 [168] |
| TIME_VARYING_READ:construct | diagnostic:TIME_VARYING_READ | run | construct | 1,039 [1,370] | 50 [67] | 0 [0] |
| admission:clause-2 | updater-admission-clause-2 | run | updaters | 965 [1,353] | 41 [56] | 6 [6] |
| BAKE_ANIMATED_READ | diagnostic:BAKE_ANIMATED_READ | run | bake | 890 [1,154] | 15 [18] | 9 [11] |
| TIME_VARYING_READ:step-shape | diagnostic:TIME_VARYING_READ | shape | routing | 814 [1,133] | 0 [0] | 0 [0] |
| bake:hold | updater-refused (re-raise) | run | bake | 798 [1,048] | 2 [3] | 0 [0] |
| bake:live-copy | updater-refused | run | bake | 794 [1,043] | 34 [44] | 0 [0] |
| bake:two-writers | updater-refused (built elsewhere) | run | bake | 732 [959] | 1 [1] | 0 [0] |
| MANIM_IDIOM:transforms | idiom | run | construct | 718 [995] | 292 [416] | 171 [256] |
| BAKE_LIVE_OBJECT_WRITE | diagnostic:BAKE_LIVE_OBJECT_WRITE | run | bake | 572 [734] | 0 [0] | 0 [0] |
| MANIM_IDIOM:scene (shape) | idiom | shape | construct | 527 [681] | 79 [98] | 32 [43] |
| TIME_VARYING_READ:step | diagnostic:TIME_VARYING_READ | run | routing | 400 [545] | 0 [0] | 0 [0] |
| admission:clause-1 | updater-admission-clause-1 | run | routing | 364 [463] | 0 [0] | 0 [0] |
| BASE_EDIT_AFTER_TIMELINE | diagnostic:BASE_EDIT_AFTER_TIMELINE | run | construct | 326 [451] | 54 [82] | 27 [42] |
| MANIM_IDIOM:updaters | idiom | run | construct | 278 [342] | 87 [101] | 6 [6] |
| MANIM_IDIOM:hooks (shape) | idiom | shape | construct | 265 [436] | 163 [297] | 76 [138] |
| scene-list:ModelStopped | scene-list | shape | compile | 174 [221] | 44 [55] | 40 [49] |
| MANIM_IDIOM:state | idiom | run | construct | 155 [229] | 73 [103] | 5 [6] |
| BAKE_MAKES_MOBJECT | diagnostic:BAKE_MAKES_MOBJECT | run | bake | 144 [189] | 5 [5] | 0 [0] |
| traced:frame_clock | updater-refused | run | updaters | 115 [163] | 12 [18] | 11 [16] |
| MANIM_IDIOM:hooks | idiom | run | construct | 74 [74] | 55 [55] | 15 [15] |
| MANIM_IDIOM:points | idiom | run | construct | 64 [86] | 37 [53] | 5 [9] |
| PROPERTY_CONFLICT | engine | run | engine | 55 [74] | 4 [6] | 4 [6] |
| scene-list:OwnerRefused | scene-list | run | compile | 52 [67] | 6 [6] | 6 [6] |
| MANIM_IDIOM:animate-state | idiom | run | construct | 36 [48] | 2 [3] | 0 [0] |
| MANIM_IDIOM:Scene: timeline (shape) | idiom | shape | construct | 25 [25] | 21 [21] | 1 [1] |
| MANIM_IDIOM:updaters (shape) | idiom | shape | construct | 23 [30] | 12 [18] | 1 [1] |
| MANIM_IDIOM:(no family) | idiom | run | construct | 21 [35] | 21 [35] | 1 [2] |
| MANIM_IDIOM:updaters as animations (shape) | idiom | shape | construct | 20 [25] | 11 [13] | 1 [1] |
| MANIM_IDIOM:config (shape) | idiom | shape | construct | 18 [33] | 2 [4] | 1 [2] |
| MANIM_IDIOM:base and timing | idiom | run | construct | 7 [7] | 1 [1] | 0 [0] |
| MANIM_IDIOM:Scene: timeline | idiom | run | construct | 5 [6] | 0 [0] | 0 [0] |
| MANIM_IDIOM:updaters as animations | idiom | run | construct | 3 [3] | 1 [1] | 0 [0] |
| MANIM_IDIOM:output (shape) | idiom | shape | construct | 2 [3] | 0 [0] | 0 [0] |
| MANIM_IDIOM:points (shape) | idiom | shape | construct | 1 [1] | 0 [0] | 0 [0] |
| MANIM_IDIOM:timeline | idiom | run | construct | 1 [1] | 0 [0] | 0 [0] |
| MANIM_IDIOM:updater-helpers (shape) | idiom | shape | construct | 1 [1] | 0 [0] | 0 [0] |

Updater path: bake 1,060 [1,381]; clause-2 586 [841]; no author updater 2,396 [3,197]; traced 115 [163]

## (a2) projected: builds on manim, or refused on manim and builds on exact

| verdict | whole set | P1's part | the rest |
|---|---|---|---|
| builds | 792 [1,031] | 0 [0] | 792 [1,031] |
| refused | 3,365 [4,551] | 431 [665] | 2,934 [3,886] |
| release-error | 0 [0] | 0 [0] | 0 [0] |
| release-error? | 73 [90] | 0 [0] | 73 [90] |
| crash | 2 [2] | 1 [1] | 1 [1] |

With every shape-match class switched off: builds 1,223 [1,616].

First refusal class (the class that refuses first in build order), ranked by the scenes it blocks first:

| first class | family | basis | whole set | P1's part | the rest |
|---|---|---|---|---|---|
| MANIM_IDIOM:always-redraw | idiom | run | 1,549 [2,087] | 206 [343] | 1,343 [1,744] |
| MANIM_IDIOM:state (shape) | idiom | shape | 700 [898] | 70 [108] | 630 [790] |
| MANIM_IDIOM:transforms | idiom | run | 292 [416] | 5 [6] | 287 [410] |
| MANIM_IDIOM:hooks (shape) | idiom | shape | 163 [297] | 16 [40] | 147 [257] |
| MANIM_IDIOM:updaters | idiom | run | 87 [101] | 24 [26] | 63 [75] |
| MANIM_IDIOM:scene (shape) | idiom | shape | 79 [98] | 7 [7] | 72 [91] |
| MANIM_IDIOM:state | idiom | run | 73 [103] | 9 [12] | 64 [91] |
| MANIM_IDIOM:hooks | idiom | run | 55 [55] | 0 [0] | 55 [55] |
| BASE_EDIT_AFTER_TIMELINE | diagnostic:BASE_EDIT_AFTER_TIMELINE | run | 54 [82] | 1 [1] | 53 [81] |
| TIME_VARYING_READ:construct | diagnostic:TIME_VARYING_READ | run | 50 [67] | 29 [41] | 21 [26] |
| scene-list:ModelStopped | scene-list | shape | 44 [55] | 0 [0] | 44 [55] |
| admission:clause-2 | updater-admission-clause-2 | run | 41 [56] | 16 [21] | 25 [35] |
| MANIM_IDIOM:points | idiom | run | 37 [53] | 20 [28] | 17 [25] |
| bake:live-copy | updater-refused | run | 34 [44] | 7 [9] | 27 [35] |
| MANIM_IDIOM:(no family) | idiom | run | 21 [35] | 2 [2] | 19 [33] |
| MANIM_IDIOM:Scene: timeline (shape) | idiom | shape | 21 [21] | 2 [2] | 19 [19] |
| BAKE_ANIMATED_READ | diagnostic:BAKE_ANIMATED_READ | run | 15 [18] | 4 [5] | 11 [13] |
| MANIM_IDIOM:updaters (shape) | idiom | shape | 12 [18] | 6 [7] | 6 [11] |
| MANIM_IDIOM:updaters as animations (shape) | idiom | shape | 11 [13] | 4 [4] | 7 [9] |
| scene-list:OwnerRefused | scene-list | run | 6 [6] | 0 [0] | 6 [6] |
| BAKE_MAKES_MOBJECT | diagnostic:BAKE_MAKES_MOBJECT | run | 5 [5] | 3 [3] | 2 [2] |
| PROPERTY_CONFLICT | engine | run | 5 [8] | 0 [0] | 5 [8] |
| MANIM_IDIOM:animate-state | idiom | run | 2 [3] | 0 [0] | 2 [3] |
| MANIM_IDIOM:config (shape) | idiom | shape | 2 [4] | 0 [0] | 2 [4] |
| bake:hold | updater-refused (re-raise) | run | 2 [3] | 0 [0] | 2 [3] |
| MANIM_IDIOM:base and timing | idiom | run | 1 [1] | 0 [0] | 1 [1] |
| MANIM_IDIOM:updaters as animations | idiom | run | 1 [1] | 0 [0] | 1 [1] |
| bake:two-writers | updater-refused (built elsewhere) | run | 1 [1] | 0 [0] | 1 [1] |
| traced:_refuse_stranded | updater-refused | run | 1 [1] | 0 [0] | 1 [1] |
| traced:_refuse_transform | updater-refused | run | 1 [1] | 0 [0] | 1 [1] |

(a2) by route: exact (fallback), builds 9 [14]; exact (fallback), refused 3,365 [4,551]; manim, builds 783 [1,017]

## PROPERTY_CONFLICT, the stand-in for shape S (AD18's named difference)

Under AD18 (choice A) exact composes two animations of one object per property, as a named difference, so S refuses nothing on exact. The mirror's PROPERTY_CONFLICT (two leaves of one play, overlapping in time, writing one aspect of one member) still refuses on both clocks, so the exact column can refuse an AD18 scene through it.

- PROPERTY_CONFLICT fires on exact: 55 [74].
- Refused on exact by PROPERTY_CONFLICT alone (builds with it off): 5 [8]. Exact with these counted as builds with AD18's named difference: 797 [1,039] (of which the named difference 5 [8]).

  - `amc10-u1c02-make-it-smaller|scenes.py|S04_NoDependence` (1 files): first PROPERTY_CONFLICT
  - `amc10-u2c09-which-idea-algebra|scenes.py|S02_Toolbox` (1 files): first MANIM_IDIOM:hooks (shape)
  - `amc10-u2c09-which-idea-algebra|scenes.py|S16_P5Clue` (1 files): first MANIM_IDIOM:hooks (shape)
  - `amc10-u2c09-which-idea-algebra|scenes.py|S17_P5Solve` (1 files): first PROPERTY_CONFLICT
  - `amc10-u3c02-complement|scenes.py|S09_LineSolve` (1 files): first MANIM_IDIOM:always-redraw
  - `amc10-u3c03-overcounting|scenes.py|S13_TeamsSolve` (2 files): first MANIM_IDIOM:state (shape)
  - `amc10-u3c04-choosing|scenes.py|S11_Candy` (1 files): first MANIM_IDIOM:state (shape)
  - `amc10-u4c02-step-by-step|scenes.py|S04_AddPaths` (1 files): first MANIM_IDIOM:state (shape)
  - `amc10-u5c05-digits-bases|scenes.py|S07_BaseSolve` (1 files): first MANIM_IDIOM:scene (shape)
  - `amc10-u5c06-integer-equations|scenes.py|S20_FactorialFinish` (2 files): first PROPERTY_CONFLICT
  - `amc10-u6c02-right-triangles|scenes.py|S03_Triples` (1 files): first MANIM_IDIOM:hooks (shape)
  - `amc10-u6c03-similar-triangles|scenes.py|S15_P3_Solve` (1 files): first MANIM_IDIOM:always-redraw
  - `amc10-u6c07-coordinates|scenes.py|S14_PickTheorem` (2 files): first MANIM_IDIOM:state (shape)
  - `amc10-u7c01-first-fifteen|scenes.py|S12_CycleSolve` (1 files): first MANIM_IDIOM:hooks
  - `amc10-u7c02-sixteen-to-twenty|scenes.py|S01_Hook` (1 files): first MANIM_IDIOM:always-redraw
  - `amc10-u7c02-sixteen-to-twenty|scenes.py|S11_P18Primes` (1 files): first MANIM_IDIOM:state (shape)
  - `ap1-u2c03-second-law|scenes.py|S10_Payoff` (2 files): first MANIM_IDIOM:always-redraw
  - `ap2-u11c02-power-compound-circuits|scenes.py|S02_PowerFlow` (2 files): first MANIM_IDIOM:always-redraw
  - `ap2-u11c04-capacitors-in-circuits|scenes.py|S09_Series` (1 files): first MANIM_IDIOM:scene (shape)
  - `apchem-u2c03-lewis-resonance-formal-charge|scenes.py|S03_RecipeCO2` (2 files): first BASE_EDIT_AFTER_TIMELINE
  - `apchem-u2c03-lewis-resonance-formal-charge|scenes.py|S06_ResonanceHybrid` (2 files): first PROPERTY_CONFLICT
  - `apchem-u2c03-lewis-resonance-formal-charge|scenes.py|S14_Echo` (2 files): first MANIM_IDIOM:transforms
  - `apchem-u3c02-solids-liquids-gases|scenes.py|S08_Metallic` (1 files): first MANIM_IDIOM:state (shape)
  - `apchem-u3c02-solids-liquids-gases|scenes.py|S11_Graphite` (1 files): first MANIM_IDIOM:state (shape)
  - `apchem-u3c04-solutions-molarity-representations|scenes.py|S07_Flask` (2 files): first MANIM_IDIOM:always-redraw
  - `apchem-u3c05-separations-solubility|scenes.py|S09_SaltDissolves` (2 files): first MANIM_IDIOM:state (shape)
  - `apchem-u3c06-spectroscopy-photons-beer-lambert|scenes.py|S09_Electronic` (2 files): first MANIM_IDIOM:always-redraw
  - `apchem-u4c02-physical-chemical-reaction-types|scenes.py|S13_SortThree` (2 files): first BASE_EDIT_AFTER_TIMELINE
  - `apchem-u5c04-mechanisms-rate-law|scenes.py|S13_Payoff` (1 files): first MANIM_IDIOM:state (shape)
  - `apchem-u8c02-weak-acid-base-equilibria|scenes.py|S02_ProtonTransfer` (2 files): first PROPERTY_CONFLICT
  - `apchem-u9c01-entropy|scenes.py|S01_Hook` (2 files): first MANIM_IDIOM:updaters
  - `apchem-u9c01-entropy|scenes.py|S06_EnergyQuanta` (2 files): first MANIM_IDIOM:hooks (shape)
  - `apchem-u9c01-entropy|scenes.py|S13_CheckRanking` (2 files): first MANIM_IDIOM:hooks (shape)
  - `c2-2-proof-d2-white-holes-d1-d93432a3-20261102-201720-ea42|S11_WhatWouldWeSee.py|S11_WhatWouldWeSee` (1 files): first MANIM_IDIOM:state (shape)
  - `c2-2-proof-fin-rates-b-d0-3ba6a3d3-20261114-102719-fb90|S28_TheBanksChair.py|S28_TheBanksChair` (1 files): first TIME_VARYING_READ:construct
  - `c2-2-proof-owner-bell-curves-d0-7fcd2e51-20261122-000315-de1d|S23_WhenTheBellFails.py|S23_WhenTheBellFails` (1 files): first MANIM_IDIOM:state (shape)
  - `c2-2-proof-owner-kubernetes-d0-97b61d02-20261104-141858-10fd|S05_LoadBalancer.py|S05_LoadBalancer` (1 files): first MANIM_IDIOM:state (shape)
  - `c2-2-proof-owner-quant-firms-d0-2dffbb86-20261109-050448-7cbd|S07_Inventory.py|S07_Inventory` (1 files): first MANIM_IDIOM:always-redraw
  - `calcab-u1c01-instant-change|scenes.py|S03_Shrink` (1 files): first MANIM_IDIOM:always-redraw
  - `calcab-u8c04-cross-sections|scenes.py|S02_LoafPrinciple` (1 files): first BASE_EDIT_AFTER_TIMELINE
  - `geminival-u1c01-moles-mass-spectra|scenes.py|S02_CountingByWeighing` (1 files): first BAKE_ANIMATED_READ
  - `linalg-u1c02-elimination|scenes.py|S09_Associativity` (2 files): first scene-list:ModelStopped
  - `linalg-u2c02-complete-solution|scenes.py|S10_ShiftedCopy` (1 files): first MANIM_IDIOM:always-redraw
  - `linalg-u5c01-eigen|scenes.py|S14_GoldenEigen` (1 files): first MANIM_IDIOM:state (shape)
  - `linalg-u5c02-markov|scenes.py|S08_Regular` (1 files): first MANIM_IDIOM:always-redraw
  - `linalg-u6c01-symmetric|scenes.py|S01_Hook` (2 files): first MANIM_IDIOM:always-redraw
  - `linalg-u7c03-applied|scenes.py|S11_Iterative` (1 files): first BASE_EDIT_AFTER_TIMELINE
  - `local-apcmp1-u12c03-induction-faraday.attempt1-held|S02_WhatChanges.py|S02_WhatChanges` (1 files): first MANIM_IDIOM:state (shape)
  - `local-chemcmp3-u8c04-structure-strength-ph-pka|S06_InductivePull.py|S06_InductivePull` (1 files): first MANIM_IDIOM:scene (shape)
  - `local-chemcmp4-u8c04-structure-strength-ph-pka|S07_Neighbors.py|S07_Neighbors` (1 files): first MANIM_IDIOM:transforms
  - `pilot-holdb-u3c01-kinetic-energy-work-k1|scenes.py|S08_WorkEnergyTheorem` (1 files): first MANIM_IDIOM:updaters
  - `pilot-holdb-u3c01-kinetic-energy-work-k1|scenes.py|S13_WhereItGoes` (1 files): first MANIM_IDIOM:updaters
  - `pilot-spot55-u6c03-ftc-accumulation|scenes.py|S06_Squeeze` (1 files): first MANIM_IDIOM:always-redraw
  - `pilot-walka-u3c01-kinetic-energy-work-k2|scenes.py|S02_Setup` (1 files): first MANIM_IDIOM:always-redraw
  - `whitehole-u1c01-where-white-holes-come-from|scenes.py|S01_Hook` (2 files): first MANIM_IDIOM:always-redraw

## Coverage (a run of the mirror), per column

Every column counts the scenes that pass the mirrored refusals: an upper bound on what the SDK builds. The mirror decides admission predicates, not the lowering refusals compile raises later (compile.py, composition.py, the morph and fade `_check_as`, creation `_check_whole`), engine rejections or typeset errors.

`low` counts every scene with no settled verdict (unconfirmed release errors and crashes) as not building, `high` as building. Exact and (a2) count the scenes PROPERTY_CONFLICT alone refuses as builds, with AD18's named difference (beside them).

| column | passes the mirrored refusals (an upper bound on SDK builds) | with AD18's named difference | unsettled | coverage low–high |
|---|---|---|---|---|
| default | 792 [1,031] | 797 [1,039] (+5 [8]) | 75 [92] | 797 [1,039] – 872 [1,131] of 4,232 [5,674] |
| manim | 783 [1,017] | 783 [1,017] (+0 [0]) | 75 [92] | 783 [1,017] – 858 [1,109] of 4,232 [5,674] |
| a2 | 792 [1,031] | 797 [1,039] (+5 [8]) | 75 [92] | 797 [1,039] – 872 [1,131] of 4,232 [5,674] |

## P1's part against P1's census

Where the census ran the copy P1 ran (same video, file and scene), verdict and first class compared: default: 420 agree; manim: 420 agree; 2 differ.

- default `apchem-u5c01-rates-rate-law|scenes.py|S07_TempCatalyst`: P1 ('release-error', None), census ('crash', None)
- manim `apchem-u5c01-rates-rate-law|scenes.py|S07_TempCatalyst`: P1 ('release-error', None), census ('crash', None)

## Glyph-to-glyph morph scenes (counts/glyphs_all.jsonl, a shape match) by the census's verdict

A distinct scene's verdict is its census copy's; [files] counts the copies that have such a morph, as glyphs_all.md does.

exact: `Scene()` (frame_clock="exact", main's default), "builds today":

| verdict | whole | indexed | either |
|---|---|---|---|
| builds | 173 [217] | 41 [48] | 206 [257] |
| refused | 876 [1,119] | 182 [237] | 976 [1,254] |
| release-error | 0 [0] | 0 [0] | 0 [0] |
| release-error? | 16 [19] | 1 [2] | 16 [19] |
| crash | 1 [1] | 0 [0] | 1 [1] |
| all | 1,066 [1,356] | 224 [287] | 1,199 [1,531] |

manim alone: `Scene(frame_clock="manim")`, the work list for the manim lowerings:

| verdict | whole | indexed | either |
|---|---|---|---|
| builds | 171 [215] | 41 [48] | 204 [255] |
| refused | 878 [1,121] | 182 [237] | 978 [1,256] |
| release-error | 0 [0] | 0 [0] | 0 [0] |
| release-error? | 16 [19] | 1 [2] | 16 [19] |
| crash | 1 [1] | 0 [0] | 1 [1] |
| all | 1,066 [1,356] | 224 [287] | 1,199 [1,531] |

(a2) projected: builds on manim, or refused on manim and builds on exact:

| verdict | whole | indexed | either |
|---|---|---|---|
| builds | 173 [217] | 41 [48] | 206 [257] |
| refused | 876 [1,119] | 182 [237] | 976 [1,254] |
| release-error | 0 [0] | 0 [0] | 0 [0] |
| release-error? | 16 [19] | 1 [2] | 16 [19] |
| crash | 1 [1] | 0 [0] | 1 [1] |
| all | 1,066 [1,356] | 224 [287] | 1,199 [1,531] |

## Crashes and unconfirmed release errors

- `amc10-u1c03-deduction|scenes.py|Chapter`: release-error?, bare release not run AttributeError: 'NoneType' object has no attribute 'group'
- `amc10-u2c03-averages|scenes.py|S10_SolveB13`: release-error?, bare release not run ClearanceError: assert_scene_clear: 1 placement defect(s) in this frame.
- `amc10-u2c05-quadratics|style.py|Beat`: release-error?, bare release not run KeyError: 'Beat'
- `amc10-u3c01-multiply-or-add|style.py|Beat`: release-error?, bare release not run KeyError: 'Beat'
- `amc10-u5c04-remainders-cycles|scenes.py|S14_BaseCount`: release-error?, bare release not run ClearanceError: assert_scene_clear: 1 placement defect(s) in this frame.
- `amc10-u5c07-whole-numbers|scenes.py|PoseBeat`: release-error?, bare release not run KeyError: ''
- `amc10-u6c01-angles-polygons|style.py|Beat`: release-error?, bare release not run KeyError: 'Beat'
- `amc10-u7c02-sixteen-to-twenty|scenes.py|PoseBeat`: release-error?, bare release not run KeyError: 'PoseBeat'
- `ap1-u1c01-vectors-1d-motion|scenes.py|S05_PointObject`: release-error?, bare release not run ClearanceError: assert_scene_clear: 1 placement defect(s) in this frame.
- `ap1-u1c01-vectors-1d-motion|scenes.py|S13_ZeroSpeedAccel`: release-error?, bare release not run ClearanceError: assert_scene_clear: 1 placement defect(s) in this frame.
- `ap2-u10c01-charge-coulomb|scenes.py|S09_Superposition`: release-error?, bare release not run SystemExit: os._exit(1) from the scene's own check
- `ap2-u12c03-induction-faraday|scenes.py|S07_Lenz`: release-error?, bare release not run SystemExit: os._exit(1) from the scene's own check
- `ap2-u13c01-reflection-mirrors|style.py|Beat`: release-error?, bare release not run NotImplementedError: 
- `ap2-u14c03-superposition-standing-waves|scenes.py|S11_ClosedPipe`: release-error?, bare release not run SystemExit: os._exit(1) from the scene's own check
- `apchem-u5c01-rates-rate-law|scenes.py|S07_TempCatalyst`: crash, the rider's run errors where the bare release does not ValueError: zip() argument 2 is shorter than argument 1
- `c43ctl-u9c01-kinetic-theory-ideal-gas|scenes.py|S01_Hook`: release-error?, bare release not run ClearanceError: assert_scene_clear: 1 placement defect(s) in this frame.
- `calcab-u2c05-product-quotient|style.py|Beat`: release-error?, bare release not run KeyError: ''
- `calcab-u4c01-motion|style.py|Beat`: release-error?, bare release not run KeyError: ''
- `calcab-u6c02-riemann-sums|style.py|Beat`: release-error?, bare release not run KeyError: ''
- `calcab-u8c03-area-between-curves|style.py|Beat`: release-error?, bare release not run KeyError: ''
- `linalg-u2c04-four-subspaces|scenes.py|S08_RightAngle`: release-error?, bare release not run ClearanceError: assert_scene_clear: 1 placement defect(s) in this frame.
- `linalg-u6c02-engineering|scenes.py|S06_Energy`: release-error?, bare release not run SystemExit: os._exit(1) from the scene's own check
- `linalg-u6c03-svd|scenes.py|S05_OneBasisLimit`: release-error?, bare release not run SystemExit: os._exit(1) from the scene's own check
- `linalg-u7c03-applied|scenes.py|S06_HigherDims`: release-error?, bare release not run SystemExit: os._exit(1) from the scene's own check
- `linalg-u7c03-applied|scenes.py|S12_Survey`: release-error?, bare release not run ClearanceError: assert_scene_clear: 1 placement defect(s) in this frame.
- `osc-fr|scenes.py|S08_FR1_Rank`: release-error?, bare release not run KeyError: 2
- `pilot-holda-u3c01-kinetic-energy-work-k2|scenes.py|S02_ForceAndAcceleration`: release-error?, bare release not run ClearanceError: assert_scene_clear: 1 placement defect(s) in this frame.
- `pilot-spec2-fable-u3c01-kinetic-energy-work|style.py|Beat`: release-error?, bare release not run KeyError: 'Beat'
- `pilot1-noplugin-alg1-slope-as-rate|scenes/slope_video.py|Base`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/durations.json'
- `pilot1-noplugin-alg1-slope-as-rate|scenes/slope_video.py|Scene01`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/durations.json'
- `pilot1-noplugin-alg1-slope-as-rate|scenes/slope_video.py|Scene02`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/durations.json'
- `pilot1-noplugin-alg1-slope-as-rate|scenes/slope_video.py|Scene03`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/durations.json'
- `pilot1-noplugin-alg1-slope-as-rate|scenes/slope_video.py|Scene04`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/durations.json'
- `pilot1-noplugin-alg1-slope-as-rate|scenes/slope_video.py|Scene05`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/durations.json'
- `pilot1-noplugin-alg1-slope-as-rate|scenes/slope_video.py|Scene06`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/durations.json'
- `pilot1-noplugin-alg1-slope-as-rate|scenes/slope_video.py|Scene07`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/durations.json'
- `pilot1-noplugin-alg1-slope-as-rate|scenes/slope_video.py|Scene08`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/durations.json'
- `pilot1-noplugin-alg1-slope-as-rate|scenes/slope_video.py|Scene09`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/durations.json'
- `pilot1-noplugin-alg1-slope-as-rate|scenes/slope_video.py|Scene10`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/durations.json'
- `pilot1-noplugin-alg1-slope-as-rate|scenes/slope_video.py|Scene11`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/durations.json'
- `pilot1-noplugin-alg1-slope-as-rate|scenes/slope_video.py|Scene12`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/durations.json'
- `precalc-unit-circle-voice36rnn|scenes.py|S01_Hook`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/beats.jsonl'
- `precalc-unit-circle-voice36rnn|scenes.py|S02_UnitTriangle`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/beats.jsonl'
- `precalc-unit-circle-voice36rnn|scenes.py|S03_TheCircle`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/beats.jsonl'
- `precalc-unit-circle-voice36rnn|scenes.py|S04_TheWall`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/beats.jsonl'
- `precalc-unit-circle-voice36rnn|scenes.py|S05_ArcRuler`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/beats.jsonl'
- `precalc-unit-circle-voice36rnn|scenes.py|S06_WrapTheLine`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/beats.jsonl'
- `precalc-unit-circle-voice36rnn|scenes.py|S07_PastTheTop`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/beats.jsonl'
- `precalc-unit-circle-voice36rnn|scenes.py|S08_Pythagoras`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/beats.jsonl'
- `precalc-unit-circle-voice36rnn|scenes.py|S09_MirrorAndLaps`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/beats.jsonl'
- `precalc-unit-circle-voice36rnn|scenes.py|S10_Unroll`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/beats.jsonl'
- `precalc-unit-circle-voice36rnn|scenes.py|S11_Cosine`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/beats.jsonl'
- `precalc-unit-circle-voice36rnn|scenes.py|S12_Payoff`: release-error?, bare release not run module FileNotFoundError: [Errno 2] No such file or directory: '<box>/work/audio/beats.jsonl'
- `quantum-u1c01-why-quantum-computers-are-fast|scenes.py|S06_WhichProblems`: release-error?, bare release not run ClearanceError: assert_scene_clear: 2 placement defect(s) in this frame.
- `quantum-u1c01-why-quantum-computers-are-fast|scenes.py|S08_PeriodToPrimes`: release-error?, bare release not run SystemExit: os._exit(1) from the scene's own check
- `quantum-u1c01-why-quantum-computers-are-fast|scenes.py|S09_Comb`: release-error?, bare release not run ClearanceError: guard_fades: 1 placement defect(s) in the settled frame the viewer just watched, measured immediately before BraceBetweenPoints, "spacing=theperiod" (Text), "onelook:x=18" (Text), "4" (MathTex), "1" (
- `quantum-u1c01-why-quantum-computers-are-fast|scenes.py|S12_Scale`: release-error?, bare release not run SystemExit: os._exit(1) from the scene's own check
- `quantum-u1c01-why-quantum-computers-are-fast|scenes.py|S13_Harvest`: release-error?, bare release not run SystemExit: os._exit(1) from the scene's own check
- `regress-g2-w3-eval905-6jjdnx|scene.py|S04_Quarter`: release-error?, bare release not run SystemExit: os._exit(1) from the scene's own check
- `regress-g2-w5-eval928-m8jg9u|prof/p3d.py|P`: release-error?, bare release not run module ValueError: invalid literal for int() with base 10: '<box>/work'
- `regress-g2-w7-eval934-8yldrw|S09_Payoff.py|S09_Payoff`: crash, no record: late None, exit -15 
- `regress-g2-w8-eval936-2lb9z8|forks/work/S07_Payoff/dbg/dbg.py|S07_Payoff`: release-error?, bare release not run AttributeError: VGroup object has no attribute 'current'
- `scratch-kube23-assembled|S02_NoOrders.py|S02_NoOrders`: release-error?, bare release not run ClearanceError: guard_fades: 1 placement defect(s) in the settled frame the viewer just watched, measured immediately before "exist4" (Text) departs in this play. That arrangement is gone afterwards, so the closing a
- `scratch-kube23-host-finish|S02_NoOrders.c4b9ba3e.py|S02_NoOrders`: release-error?, bare release not run FileNotFoundError: [Errno 2] No such file or directory: 'cues.json'
- `whitehole-a1-u1c01-where-white-holes-come-from|scenes.py|S04_FrozenClock`: release-error?, bare release not run ClearanceError: guard_fades: 2 placement defect(s) in the settled frame the viewer just watched, measured immediately before VMobject, RoundedRectangle, VGroup, "bytheirownwatch:" (Text), "nothingspecial" (Text), "t 
- `whitehole-a2-u1c01-where-white-holes-come-from|scenes.py|S05_MapTear`: release-error?, bare release not run SystemExit: os._exit(1) from the scene's own check
- `whitehole-a2-u1c01-where-white-holes-come-from|scenes.py|S07_SidewaysCones`: release-error?, bare release not run SystemExit: os._exit(1) from the scene's own check
- `whitehole-a2-u1c01-where-white-holes-come-from|scenes.py|S08_TheFlip`: release-error?, bare release not run SystemExit: os._exit(1) from the scene's own check
- `whitehole-a2-u1c01-where-white-holes-come-from|scenes.py|S09_Kruskal`: release-error?, bare release not run ClearanceError: assert_scene_clear: 1 placement defect(s) in this frame.
- `whitehole-a2-u1c01-where-white-holes-come-from|scenes.py|S13_Rewind`: release-error?, bare release not run ClearanceError: guard_fades: 1 placement defect(s) in the settled frame the viewer just watched, measured immediately before "beginsatasingularity:itmustexistfromt..." (Text), "therewind:allowedbytheequations" (Text)
- `whitehole-a2-u1c01-where-white-holes-come-from|scenes.py|S14_Bounce`: release-error?, bare release not run SystemExit: os._exit(1) from the scene's own check
- `whitehole-a3-u1c01-where-white-holes-come-from|common.py|Beat`: release-error?, bare release not run KeyError: 'Beat'
- `whitehole-u1c01-where-white-holes-come-from|scenes.py|S06_ReadingPenrose`: release-error?, bare release not run ClearanceError: assert_scene_clear: 3 placement defect(s) in this frame.
- `whitehole-u1c01-where-white-holes-come-from|scenes.py|S07_RealCollapse`: release-error?, bare release not run ClearanceError: guard_fades: 2 placement defect(s) in the settled frame the viewer just watched, measured immediately before "I" (Text), "II" (Text), "blackhole" (Text), "III" (Text), "anotheroutside" (Text), "IV" (T
- `whitehole-u1c01-where-white-holes-come-from|scenes.py|S08_BlackToWhite`: release-error?, bare release not run SystemExit: os._exit(1) from the scene's own check

Release errors by the bare release's exception: 

Rider errors caught inside runs (P1's `errors`): {}

