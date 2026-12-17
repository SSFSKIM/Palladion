# P1 census at b60c79f4b: mirror, not an SDK build

Population: core scenes 432 [557] (distinct [files with copies]). Units in the record: 184; core scenes with a record: 432 [557]. Rider errors: {}.

## Clock: default (Scene())

| outcome | scenes |
|---|---|
| builds | 0 [0] |
| refused | 431 [556] |
| rider crash (apchem-u5c01 S07_TempCatalyst: the rider raises, the bare release completes; corrected in place 2026-12-16, see ../../census-all/README.md) | 1 [1] |
| no-record | 0 [0] |

With every shape-match class switched off: builds 1 [1]; refused 430 [555]; rider crash 1 [1]

By group (a group switched off whole): `builds with G off` frees the scenes G alone holds; `refused by G alone` counts the scenes still refused with every class outside G switched off and G on: the scenes G blocks by itself.

| group | builds with G off | refused by G alone with all else off |
|---|---|---|
| MANIM_IDIOM (every family) | 24 [33] | 379 [490] |
| the updater path (admission clause 2, bake, traced) | 30 [35] | 402 [516] |
| TIME_VARYING_READ (construct) | 0 [0] | 160 [215] |
| BASE_EDIT_AFTER_TIMELINE | 0 [0] | 48 [64] |
| scene-list | 0 [0] | 12 [15] |
| PROPERTY_CONFLICT | 0 [0] | 7 [10] |

Updater path (scenes with a record): bake 199 [247]; clause-2 231 [307]; traced 1 [2]

| class | family | basis | stage | fires | first | alone |
|---|---|---|---|---|---|---|
| admission:clause-3 | updater-admission-clause-3 | run | routing | 425 [547] | 0 [0] | 0 [0] |
| admission:clause-2 | updater-admission-clause-2 | run | updaters | 380 [491] | 16 [21] | 2 [2] |
| admission:clause-4 | updater-admission-clause-4 | run | routing | 334 [415] | 0 [0] | 0 [0] |
| admission:clause-5 | updater-admission-clause-5 | run | routing | 293 [368] | 0 [0] | 0 [0] |
| TIME_VARYING_READ:step-shape | diagnostic:TIME_VARYING_READ | shape | routing | 290 [381] | 0 [0] | 0 [0] |
| MANIM_IDIOM:always-redraw | idiom | run | construct | 268 [351] | 206 [274] | 12 [13] |
| admission:clause-1 | updater-admission-clause-1 | run | routing | 176 [208] | 0 [0] | 0 [0] |
| BAKE_ANIMATED_READ | diagnostic:BAKE_ANIMATED_READ | run | bake | 161 [198] | 4 [4] | 2 [2] |
| TIME_VARYING_READ:construct | diagnostic:TIME_VARYING_READ | run | construct | 160 [215] | 29 [41] | 0 [0] |
| TIME_VARYING_READ:step | diagnostic:TIME_VARYING_READ | run | routing | 152 [195] | 0 [0] | 0 [0] |
| bake:hold | updater-refused (re-raise) | run | bake | 139 [172] | 0 [0] | 0 [0] |
| bake:live-copy | updater-refused | run | bake | 136 [169] | 7 [7] | 0 [0] |
| MANIM_IDIOM:state (shape) | idiom | shape | construct | 133 [177] | 70 [86] | 0 [0] |
| bake:two-writers | updater-refused (built elsewhere) | run | bake | 131 [162] | 0 [0] | 0 [0] |
| BAKE_LIVE_OBJECT_WRITE | diagnostic:BAKE_LIVE_OBJECT_WRITE | run | bake | 97 [118] | 0 [0] | 0 [0] |
| BAKE_MAKES_MOBJECT | diagnostic:BAKE_MAKES_MOBJECT | run | bake | 77 [97] | 3 [3] | 0 [0] |
| MANIM_IDIOM:scene (shape) | idiom | shape | construct | 55 [71] | 7 [7] | 0 [0] |
| MANIM_IDIOM:transforms | idiom | run | construct | 52 [74] | 5 [6] | 1 [1] |
| BASE_EDIT_AFTER_TIMELINE | diagnostic:BASE_EDIT_AFTER_TIMELINE | run | construct | 48 [64] | 1 [1] | 0 [0] |
| MANIM_IDIOM:updaters | idiom | run | construct | 42 [50] | 24 [26] | 0 [0] |
| MANIM_IDIOM:points | idiom | run | construct | 34 [42] | 20 [27] | 0 [0] |
| MANIM_IDIOM:state | idiom | run | construct | 30 [43] | 9 [12] | 0 [0] |
| MANIM_IDIOM:hooks (shape) | idiom | shape | construct | 28 [41] | 16 [26] | 0 [0] |
| scene-list:ModelStopped | scene-list | shape | compile | 11 [14] | 0 [0] | 0 [0] |
| MANIM_IDIOM:updaters (shape) | idiom | shape | construct | 9 [10] | 6 [7] | 1 [1] |
| MANIM_IDIOM:updaters as animations (shape) | idiom | shape | construct | 8 [10] | 4 [4] | 0 [0] |
| PROPERTY_CONFLICT | engine | run | engine | 7 [10] | 0 [0] | 0 [0] |
| MANIM_IDIOM:Scene: timeline | idiom | run | construct | 3 [3] | 0 [0] | 0 [0] |
| MANIM_IDIOM:Scene: timeline (shape) | idiom | shape | construct | 3 [3] | 2 [2] | 0 [0] |
| MANIM_IDIOM:(no family) | idiom | run | construct | 2 [2] | 2 [2] | 0 [0] |
| MANIM_IDIOM:animate-state | idiom | run | construct | 2 [2] | 0 [0] | 0 [0] |
| MANIM_IDIOM:config (shape) | idiom | shape | construct | 2 [2] | 0 [0] | 0 [0] |
| MANIM_IDIOM:points (shape) | idiom | shape | construct | 1 [1] | 0 [0] | 0 [0] |
| MANIM_IDIOM:updaters as animations | idiom | run | construct | 1 [1] | 0 [0] | 0 [0] |
| scene-list:OwnerRefused | scene-list | run | compile | 1 [1] | 0 [0] | 0 [0] |
| BAKE_EDITS_UPDATERS | diagnostic:BAKE_EDITS_UPDATERS | run | bake | 0 [0] | 0 [0] | 0 [0] |
| STEP_NOT_FINITE | diagnostic:STEP_NOT_FINITE | run | bake | 0 [0] | 0 [0] | 0 [0] |
| admission:clause-6 | updater-admission-clause-6 | run | routing | 0 [0] | 0 [0] | 0 [0] |
| bake:_refuse_blocked | updater-refused | run | bake | 0 [0] | 0 [0] | 0 [0] |
| bake:_refuse_call_updater | updater-refused | run | bake | 0 [0] | 0 [0] | 0 [0] |
| traced:_check_drawn | updater-refused | run | updaters | 0 [0] | 0 [0] | 0 [0] |
| traced:_check_writers(beside) | updater-refused | run | updaters | 0 [0] | 0 [0] | 0 [0] |
| traced:_refuse_blocked | updater-refused | run | updaters | 0 [0] | 0 [0] | 0 [0] |
| traced:_refuse_call_updater | updater-refused | run | updaters | 0 [0] | 0 [0] | 0 [0] |
| traced:_refuse_passed | updater-refused | run | updaters | 0 [0] | 0 [0] | 0 [0] |
| traced:_refuse_stranded | updater-refused | run | updaters | 0 [0] | 0 [0] | 0 [0] |
| traced:_refuse_transform | updater-refused | run | updaters | 0 [0] | 0 [0] | 0 [0] |
| traced:frame_clock | updater-refused | run | updaters | 0 [0] | 0 [0] | 0 [0] |
| traced:schedule._placed | updater-refused | run | updaters | 0 [0] | 0 [0] | 0 [0] |
| traced:schedule._refuse_return | updater-refused | run | updaters | 0 [0] | 0 [0] | 0 [0] |
| traced:schedule._refuse_two | updater-refused | run | updaters | 0 [0] | 0 [0] | 0 [0] |

## Clock: manim (Scene(frame_clock="manim"))

| outcome | scenes |
|---|---|
| builds | 0 [0] |
| refused | 431 [556] |
| rider crash (apchem-u5c01 S07_TempCatalyst: the rider raises, the bare release completes; corrected in place 2026-12-16, see ../../census-all/README.md) | 1 [1] |
| no-record | 0 [0] |

With every shape-match class switched off: builds 1 [1]; refused 430 [555]; rider crash 1 [1]

By group (a group switched off whole): `builds with G off` frees the scenes G alone holds; `refused by G alone` counts the scenes still refused with every class outside G switched off and G on: the scenes G blocks by itself.

| group | builds with G off | refused by G alone with all else off |
|---|---|---|
| MANIM_IDIOM (every family) | 23 [31] | 379 [490] |
| the updater path (admission clause 2, bake, traced) | 30 [35] | 404 [520] |
| TIME_VARYING_READ (construct) | 0 [0] | 160 [215] |
| BASE_EDIT_AFTER_TIMELINE | 0 [0] | 48 [64] |
| scene-list | 0 [0] | 12 [15] |
| PROPERTY_CONFLICT | 0 [0] | 7 [10] |

Updater path (scenes with a record): bake 199 [247]; clause-2 231 [307]; traced 1 [2]

| class | family | basis | stage | fires | first | alone |
|---|---|---|---|---|---|---|
| admission:clause-3 | updater-admission-clause-3 | run | routing | 425 [547] | 0 [0] | 0 [0] |
| admission:clause-2 | updater-admission-clause-2 | run | updaters | 380 [491] | 16 [21] | 2 [2] |
| admission:clause-4 | updater-admission-clause-4 | run | routing | 334 [415] | 0 [0] | 0 [0] |
| admission:clause-5 | updater-admission-clause-5 | run | routing | 293 [368] | 0 [0] | 0 [0] |
| TIME_VARYING_READ:step-shape | diagnostic:TIME_VARYING_READ | shape | routing | 290 [381] | 0 [0] | 0 [0] |
| MANIM_IDIOM:always-redraw | idiom | run | construct | 268 [351] | 206 [274] | 12 [13] |
| admission:clause-1 | updater-admission-clause-1 | run | routing | 176 [208] | 0 [0] | 0 [0] |
| BAKE_ANIMATED_READ | diagnostic:BAKE_ANIMATED_READ | run | bake | 161 [198] | 4 [4] | 2 [2] |
| TIME_VARYING_READ:construct | diagnostic:TIME_VARYING_READ | run | construct | 160 [215] | 29 [41] | 0 [0] |
| TIME_VARYING_READ:step | diagnostic:TIME_VARYING_READ | run | routing | 152 [195] | 0 [0] | 0 [0] |
| bake:hold | updater-refused (re-raise) | run | bake | 139 [172] | 0 [0] | 0 [0] |
| bake:live-copy | updater-refused | run | bake | 136 [169] | 7 [7] | 0 [0] |
| MANIM_IDIOM:state (shape) | idiom | shape | construct | 133 [177] | 70 [86] | 0 [0] |
| bake:two-writers | updater-refused (built elsewhere) | run | bake | 131 [162] | 0 [0] | 0 [0] |
| BAKE_LIVE_OBJECT_WRITE | diagnostic:BAKE_LIVE_OBJECT_WRITE | run | bake | 97 [118] | 0 [0] | 0 [0] |
| BAKE_MAKES_MOBJECT | diagnostic:BAKE_MAKES_MOBJECT | run | bake | 77 [97] | 3 [3] | 0 [0] |
| MANIM_IDIOM:scene (shape) | idiom | shape | construct | 55 [71] | 7 [7] | 0 [0] |
| MANIM_IDIOM:transforms | idiom | run | construct | 52 [74] | 5 [6] | 1 [1] |
| BASE_EDIT_AFTER_TIMELINE | diagnostic:BASE_EDIT_AFTER_TIMELINE | run | construct | 48 [64] | 1 [1] | 0 [0] |
| MANIM_IDIOM:updaters | idiom | run | construct | 42 [50] | 24 [26] | 0 [0] |
| MANIM_IDIOM:points | idiom | run | construct | 34 [42] | 20 [27] | 0 [0] |
| MANIM_IDIOM:state | idiom | run | construct | 30 [43] | 9 [12] | 0 [0] |
| MANIM_IDIOM:hooks (shape) | idiom | shape | construct | 28 [41] | 16 [26] | 0 [0] |
| scene-list:ModelStopped | scene-list | shape | compile | 11 [14] | 0 [0] | 0 [0] |
| MANIM_IDIOM:updaters (shape) | idiom | shape | construct | 9 [10] | 6 [7] | 1 [1] |
| MANIM_IDIOM:updaters as animations (shape) | idiom | shape | construct | 8 [10] | 4 [4] | 0 [0] |
| PROPERTY_CONFLICT | engine | run | engine | 7 [10] | 0 [0] | 0 [0] |
| MANIM_IDIOM:Scene: timeline | idiom | run | construct | 3 [3] | 0 [0] | 0 [0] |
| MANIM_IDIOM:Scene: timeline (shape) | idiom | shape | construct | 3 [3] | 2 [2] | 0 [0] |
| MANIM_IDIOM:(no family) | idiom | run | construct | 2 [2] | 2 [2] | 0 [0] |
| MANIM_IDIOM:animate-state | idiom | run | construct | 2 [2] | 0 [0] | 0 [0] |
| MANIM_IDIOM:config (shape) | idiom | shape | construct | 2 [2] | 0 [0] | 0 [0] |
| MANIM_IDIOM:points (shape) | idiom | shape | construct | 1 [1] | 0 [0] | 0 [0] |
| MANIM_IDIOM:updaters as animations | idiom | run | construct | 1 [1] | 0 [0] | 0 [0] |
| scene-list:OwnerRefused | scene-list | run | compile | 1 [1] | 0 [0] | 0 [0] |
| traced:frame_clock | updater-refused | run | updaters | 1 [2] | 0 [0] | 0 [0] |
| BAKE_EDITS_UPDATERS | diagnostic:BAKE_EDITS_UPDATERS | run | bake | 0 [0] | 0 [0] | 0 [0] |
| STEP_NOT_FINITE | diagnostic:STEP_NOT_FINITE | run | bake | 0 [0] | 0 [0] | 0 [0] |
| admission:clause-6 | updater-admission-clause-6 | run | routing | 0 [0] | 0 [0] | 0 [0] |
| bake:_refuse_blocked | updater-refused | run | bake | 0 [0] | 0 [0] | 0 [0] |
| bake:_refuse_call_updater | updater-refused | run | bake | 0 [0] | 0 [0] | 0 [0] |
| traced:_check_drawn | updater-refused | run | updaters | 0 [0] | 0 [0] | 0 [0] |
| traced:_check_writers(beside) | updater-refused | run | updaters | 0 [0] | 0 [0] | 0 [0] |
| traced:_refuse_blocked | updater-refused | run | updaters | 0 [0] | 0 [0] | 0 [0] |
| traced:_refuse_call_updater | updater-refused | run | updaters | 0 [0] | 0 [0] | 0 [0] |
| traced:_refuse_passed | updater-refused | run | updaters | 0 [0] | 0 [0] | 0 [0] |
| traced:_refuse_stranded | updater-refused | run | updaters | 0 [0] | 0 [0] | 0 [0] |
| traced:_refuse_transform | updater-refused | run | updaters | 0 [0] | 0 [0] | 0 [0] |
| traced:schedule._placed | updater-refused | run | updaters | 0 [0] | 0 [0] | 0 [0] |
| traced:schedule._refuse_return | updater-refused | run | updaters | 0 [0] | 0 [0] | 0 [0] |
| traced:schedule._refuse_two | updater-refused | run | updaters | 0 [0] | 0 [0] | 0 [0] |

Columns: `fires` counts a scene once per class whose predicate holds on its path (construct-time classes, the scene-list, the updater path the routing picks, the engine); `first` the class that refuses first in build order (construct, then compile: scene-list, updaters, then the engine; within the bake by frame); `alone` the scenes that build with that class switched off and every other on. Routing rows (admission clauses but 2, TIME_VARYING_READ in a step) refuse nothing by themselves at b60c79f4b: they send the scene to the bake, so their `alone` is the scenes that build once the updater traces instead.

## Class definitions

- `BAKE_ANIMATED_READ`: a refusal of the Python stepped bake, in a bake scene
- `BAKE_EDITS_UPDATERS`: a refusal of the Python stepped bake, in a bake scene
- `BAKE_LIVE_OBJECT_WRITE`: a refusal of the Python stepped bake, in a bake scene
- `BAKE_MAKES_MOBJECT`: a refusal of the Python stepped bake, in a bake scene
- `BASE_EDIT_AFTER_TIMELINE`: the script's body changes, between two plays, an object an earlier play named (the release's literal spelling: the SDK's message names `.animate(run_time=0)` as the remedy)
- `MANIM_IDIOM:(no family)`: MANIM_IDIOM: the compat table's raise rows of this family, by the author's own call
- `MANIM_IDIOM:Scene: timeline`: MANIM_IDIOM: the compat table's raise rows of this family, by the author's own call
- `MANIM_IDIOM:Scene: timeline (shape)`: MANIM_IDIOM: the compat table's raise rows of this family, named in the class source
- `MANIM_IDIOM:always-redraw`: MANIM_IDIOM: the compat table's raise rows of this family, by the author's own call
- `MANIM_IDIOM:animate-state`: MANIM_IDIOM: the compat table's raise rows of this family, by the author's own call
- `MANIM_IDIOM:config (shape)`: MANIM_IDIOM: the compat table's raise rows of this family, named in the class source
- `MANIM_IDIOM:hooks (shape)`: MANIM_IDIOM: the compat table's raise rows of this family, named in the class source
- `MANIM_IDIOM:points`: MANIM_IDIOM: the compat table's raise rows of this family, by the author's own call
- `MANIM_IDIOM:points (shape)`: MANIM_IDIOM: the compat table's raise rows of this family, named in the class source
- `MANIM_IDIOM:scene (shape)`: MANIM_IDIOM: the compat table's raise rows of this family, named in the class source
- `MANIM_IDIOM:state`: MANIM_IDIOM: the compat table's raise rows of this family, by the author's own call
- `MANIM_IDIOM:state (shape)`: MANIM_IDIOM: the compat table's raise rows of this family, named in the class source
- `MANIM_IDIOM:transforms`: MANIM_IDIOM: the compat table's raise rows of this family, by the author's own call
- `MANIM_IDIOM:updaters`: MANIM_IDIOM: the compat table's raise rows of this family, by the author's own call
- `MANIM_IDIOM:updaters (shape)`: MANIM_IDIOM: the compat table's raise rows of this family, named in the class source
- `MANIM_IDIOM:updaters as animations`: MANIM_IDIOM: the compat table's raise rows of this family, by the author's own call
- `MANIM_IDIOM:updaters as animations (shape)`: MANIM_IDIOM: the compat table's raise rows of this family, named in the class source
- `PROPERTY_CONFLICT`: two leaves of one play, overlapping in time, write one aspect (points, fill, stroke, width, members) of one member
- `STEP_NOT_FINITE`: a refusal of the Python stepped bake, in a bake scene
- `TIME_VARYING_READ:construct`: a ValueTracker's value used as a number by the author's code in construct, the tracker animated by a play
- `TIME_VARYING_READ:step`: a step uses a tracker's value as a number (the trace's TIME_VARYING_READ): the scene bakes
- `TIME_VARYING_READ:step-shape`: a step reads an animated object and its code holds a concrete use (comparison, format, float/int/round/bool, math)
- `admission:clause-1`: head 1's clause 1 fails for an author updater (held4's mirror, judge()): at b60c79f4b the scene bakes
- `admission:clause-2`: the first updater refused fails clause 2 (a nodeless carrier) and not clause 1: refused, no bake
- `admission:clause-3`: head 1's clause 3 fails for an author updater (held4's mirror, judge()): at b60c79f4b the scene bakes
- `admission:clause-4`: head 1's clause 4 fails for an author updater (held4's mirror, judge()): at b60c79f4b the scene bakes
- `admission:clause-5`: head 1's clause 5 fails for an author updater (held4's mirror, judge()): at b60c79f4b the scene bakes
- `admission:clause-6`: head 1's clause 6 fails for an author updater (held4's mirror, judge()): at b60c79f4b the scene bakes
- `bake:_refuse_blocked`: a refusal of the Python stepped bake, in a bake scene
- `bake:_refuse_call_updater`: a refusal of the Python stepped bake, in a bake scene
- `bake:hold`: a refusal of the Python stepped bake, in a bake scene
- `bake:live-copy`: a refusal of the Python stepped bake, in a bake scene
- `bake:two-writers`: a refusal of the Python stepped bake, in a bake scene
- `scene-list:ModelStopped`: Manim's replace wrote into an owner, and the model meets what it does not port (an exact Group added between plays, a TransformMatchingShapes or TransformMatchingTex play): owners.refuse's _stopped
- `scene-list:OwnerRefused`: a play names an owner Manim's replace wrote into (owners.refuse: _later, _in_play)
- `traced:_check_drawn`: head 1's refusal outside the clauses (held4's mirror), on the traced path
- `traced:_check_writers(beside)`: head 1's refusal outside the clauses (held4's mirror), on the traced path
- `traced:_refuse_blocked`: head 1's refusal outside the clauses (held4's mirror), on the traced path
- `traced:_refuse_call_updater`: head 1's refusal outside the clauses (held4's mirror), on the traced path
- `traced:_refuse_passed`: head 1's refusal outside the clauses (held4's mirror), on the traced path
- `traced:_refuse_stranded`: head 1's refusal outside the clauses (held4's mirror), on the traced path
- `traced:_refuse_transform`: head 1's refusal outside the clauses (held4's mirror), on the traced path
- `traced:frame_clock`: frame_clock='manim' with every updater tracing (_refuse_frame_clock)
- `traced:schedule._placed`: head 1's refusal outside the clauses (held4's mirror), on the traced path
- `traced:schedule._refuse_return`: head 1's refusal outside the clauses (held4's mirror), on the traced path
- `traced:schedule._refuse_two`: head 1's refusal outside the clauses (held4's mirror), on the traced path
