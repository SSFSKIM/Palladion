# The always_redraw lift, sized: a shape match

Population: the core scenes whose first refusal at b60c79f4b is `MANIM_IDIOM:always-redraw` (P1's census, default clock): 1549 [2087] (distinct [files]). Scenes whose source this reader could not place: 0 [].

## Per scene

| scenes | count |
|---|---|
| all T | 358 [470] |
| some B | 1039 [1416] |
| no B, some U | 151 [199] |
| no site found | 1 [2] |
| all T, a show-or-hide select admitted | 372 [485] |

Of the all-T scenes, 1 [2] hold a site whose redraw reads a name the enclosing function rebinds later (late binding): Python state in the strict reading, kept T here because the redraw itself is pure.

## Per site

| verdict | sites in distinct scenes [all files] |
|---|---|
| T | 2422 [3167] |
| B | 2345 [3072] |
| U | 788 [1048] |

Reasons (a site may have several; distinct [all]):

| verdict | reason | sites |
|---|---|---|
| B | branch on a varying value | 1795 [2380] |
| B | loop whose count varies | 782 [1089] |
| B | points | 761 [977] |
| B | branch on a varying value: shows or hides (one arm empty) | 139 [164] |
| U | calls a local value | 61 [77] |
| B | Python state: writes an outer object or container | 49 [66] |
| U | method .p | 24 [35] |
| U | self.pr not found | 30 [30] |
| U | method .lerp | 27 [27] |
| U | redraw function passed in as a parameter | 13 [26] |
| B | Python state: randomness | 19 [26] |
| U | redraw argument is a Attribute | 17 [25] |
| U | method .ev | 23 [23] |
| U | method `self._draw_bars` not found | 11 [22] |
| U | method `self._draw_values` not found | 11 [22] |
| U | call to `fn` not resolved | 17 [22] |
| U | call to `value_fn` not resolved | 22 [22] |
| U | call to `g` not resolved | 2 [20] |
| U | call to `yP_fn` not resolved | 2 [20] |
| U | self.bounds not found | 20 [20] |
| U | self.to_screen not found | 20 [20] |
| U | method .proj | 19 [19] |
| U | method .Fn | 9 [18] |
| U | method .t | 9 [18] |
| U | self.loop_point not found | 9 [18] |
| U | call to `xfn` not resolved | 18 [18] |
| U | call to `tracker_fn` not resolved | 18 [18] |
| U | call to `now` not resolved | 15 [17] |
| U | call to `getter` not resolved | 8 [16] |
| U | method .x | 7 [14] |

## The most common T shapes

| shape | T sites, distinct [all] |
|---|---|
| `Dot` | 494 [624] |
| `Line` | 337 [425] |
| `MathTex` | 243 [307] |
| `Rectangle` | 136 [185] |
| `axes.plot` | 107 [153] |
| `Arrow` | 107 [129] |
| `DashedLine` | 91 [110] |
| `VGroup(DecimalNumber, MathTex)` | 58 [86] |
| `Arc` | 54 [69] |
| `Text` | 48 [53] |
| `Circle` | 42 [52] |
| `axes.get_area` | 42 [44] |

## always_redraw objects under their own play

Sites whose object (bound to a name, directly or through a group variable holding it) a `self.play` in the same function animates: 2364 [3119] of 5555 [7287] sites, in 950 [1276] scenes. By verdict: T 1312 [1736], B 848 [1106], U 204 [277]. Sites not bound to a name (returned or passed straight on): 817 [1039]; their plays are not followed.

| animation | sites, distinct [all] |
|---|---|
| FadeIn | 1609 [2090] |
| FadeOut | 652 [886] |
| Indicate | 260 [354] |
| Create | 251 [351] |
| Circumscribe | 71 [85] |
| GrowArrow | 56 [70] |
| .animate | 49 [55] |
| Flash | 26 [36] |
| ReplacementTransform | 25 [28] |
| Write | 14 [20] |
| Transform | 11 [11] |
| GrowFromCenter | 7 [8] |
| TransformFromCopy | 7 [9] |
| GrowFromEdge | 6 [6] |
| GrowFromPoint | 4 [4] |

Over every scene the class fires on (1928 [2614]), not only those it refuses first: all T 472 [638].
