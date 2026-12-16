# The always_redraw lift, sized: a shape match

Population: the core scenes whose first refusal at b60c79f4b is `MANIM_IDIOM:always-redraw` (P1's census, default clock): 206 [274] (distinct [files]). Scenes whose source this reader could not place: 0 [].

## Per scene

| scenes | count |
|---|---|
| all T | 50 [67] |
| some B | 129 [169] |
| no B, some U | 26 [36] |
| no site found | 1 [2] |
| all T, a show-or-hide select admitted | 52 [69] |

Of the all-T scenes, 0 [0] hold a site whose redraw reads a name the enclosing function rebinds later (late binding): Python state in the strict reading, kept T here because the redraw itself is pure.

## Per site

| verdict | sites in distinct scenes [all files] |
|---|---|
| T | 277 [370] |
| B | 263 [329] |
| U | 109 [139] |

Reasons (a site may have several; distinct [all]):

| verdict | reason | sites |
|---|---|---|
| B | branch on a varying value | 217 [271] |
| B | loop whose count varies | 81 [112] |
| B | points | 83 [89] |
| B | branch on a varying value: shows or hides (one arm empty) | 17 [21] |
| U | self.bounds not found | 20 [20] |
| U | self.to_screen not found | 20 [20] |
| U | redraw argument is a Attribute | 12 [12] |
| U | calls a local value | 5 [7] |
| U | self._needle not found | 7 [7] |
| U | call to `value_fn` not resolved | 7 [7] |
| U | call to `g` not resolved | 2 [6] |
| U | call to `yP_fn` not resolved | 2 [6] |
| U | call to `color_fn` not resolved | 3 [6] |
| U | call to `opacity_fn` not resolved | 3 [6] |
| U | method `self._draw_bonds` not found | 3 [6] |
| U | self.centroid not found | 3 [6] |
| U | self.loop_point not found | 3 [6] |
| B | Python state: writes an outer object or container | 3 [5] |
| U | call to `getter` not resolved | 2 [4] |
| U | self.screen not found | 4 [4] |
| U | method .braces | 4 [4] |
| U | method .top | 2 [4] |
| U | method .n | 2 [4] |
| U | call to `f` not resolved | 3 [3] |
| U | method .sx | 3 [3] |
| U | method .core_center | 2 [2] |
| U | call to `conc_fn` not resolved | 1 [2] |
| U | call to `count_fn` not resolved | 1 [2] |
| U | method .nB | 2 [2] |
| U | method .view | 2 [2] |

## The most common T shapes

| shape | T sites, distinct [all] |
|---|---|
| `Dot` | 48 [67] |
| `Rectangle` | 37 [47] |
| `MathTex` | 24 [30] |
| `Line` | 24 [31] |
| `axes.plot` | 14 [21] |
| `VGroup(Dot, Line)` | 9 [9] |
| `Arrow` | 8 [12] |
| `Square` | 7 [7] |
| `Text` | 7 [8] |
| `Circle` | 7 [7] |
| `VGroup(DecimalNumber, MathTex)` | 5 [7] |
| `VGroup(Integer, MathTex)` | 5 [5] |

## always_redraw objects under their own play

Sites whose object (bound to a name, directly or through a group variable holding it) a `self.play` in the same function animates: 254 [350] of 649 [838] sites, in 118 [162] scenes. By verdict: T 144 [205], B 89 [120], U 21 [25]. Sites not bound to a name (returned or passed straight on): 126 [148]; their plays are not followed.

| animation | sites, distinct [all] |
|---|---|
| FadeIn | 194 [250] |
| FadeOut | 75 [119] |
| Indicate | 16 [34] |
| Create | 12 [22] |
| Circumscribe | 7 [13] |
| GrowArrow | 6 [6] |
| .animate | 4 [5] |
| Flash | 3 [5] |
| Write | 1 [2] |
| GrowFromEdge | 1 [1] |
| TransformFromCopy | 1 [1] |

Over every scene the class fires on (268 [351]), not only those it refuses first: all T 66 [87].
