# The always_redraw lift, sized, and a cover over P1's refusal classes (C3 V10, 2026-12-16)

Two questions from C3, both asked of P1's census at b60c79f4b (`../p1/`):

1. Of the core scenes whose first refusal is `MANIM_IDIOM:always-redraw`, how many would a traced lowering of
   `always_redraw` free on that blocker alone? Each always_redraw site the scene class reaches is classified from
   its source: T (traceable), B (bake-only) or U (unknown).
2. Lifting k of P1's refusal classes at once, for k = 1..10, which k free the most of the refused core scenes? Where
   do returns flatten, and which lanes come first?

Counts are distinct scenes first (copies.py's rules (i) and (ii), the latest copy kept: P1's `copies.json`), then
files with their copies in brackets.

## What each count is

- `redraw.py` is a **shape match**. It reads the source and runs nothing but `import manim`, which it needs for the
  release's class names. It follows each site's redraw function through lambdas, nested defs, `self` methods, author
  helpers in sibling modules, `functools.partial` and factories, and classifies it:
  - **T:** a pure function of tracker values and object positions or boxes that builds standard shapes;
  - **B:** Python state, a branch on a varying value, a loop whose count varies, a points read, randomness, or an
    outer object written;
  - **U:** it cannot tell, usually because the function or a call it makes cannot be resolved statically. One such
    case is a method on an author object that is not the scene, such as `self.bounds`.
- `cover.py` is P1's **mirror, not an SDK build**: `admit_summary.py`'s record loader and `outcome()`, taken
  verbatim, over P1's `admit.jsonl` from the pinned release's run. Each class keeps its P1 basis, run or shape match,
  and the tables name it. It runs three searches: greedy, beam (width 64) and exhaustive for k <= 3. Each scores a
  set by the scenes it frees, ties broken by the terminal classes left. Its traced variant lifts `always-redraw`
  only on the scenes whose every site is T (redraw.py, over every scene the class fires on). That variant mixes a
  shape match into a mirror and is labelled so.

## Findings

### The always_redraw split (shape match)

Population: 206 [274] core scenes whose first refusal is always_redraw. Every source was placed.

| scenes | count |
|---|---|
| every site T | 50 [67] |
| some site B | 129 [169] |
| no B, some U | 26 [36] |
| no site found | 1 [2] |
| every site T, admitting a show-or-hide select | 52 [69] |

By site: T 277 [370], B 263 [329], U 109 [139].

The B reasons, where a site may have several:

| reason | sites |
|---|---|
| a branch on a varying value | 217 [271] |
| a varying loop count | 81 [112] |
| a points read | 83 [89] |
| a show-or-hide select (one arm empty) | 17 [21] |
| an outer write | 3 [5] |

Over all 268 [351] scenes the class fires on, 66 [87] have every site T.

The most common T shapes, with author helpers followed to what they return:

| shape | T sites |
|---|---|
| `Dot` | 48 [67] |
| `Rectangle` | 37 [47] |
| `MathTex` | 24 [30] |
| `Line` | 24 [31] |
| `axes.plot` | 14 [21] |
| `VGroup(Dot, Line)` | 9 [9] |
| `Arrow` | 8 [12] |

### always_redraw objects under their own play (shape match)

A site counts here when a `self.play` in the same function animates its object, either directly or through a group
variable holding it. In Manim a play suspends updaters on the object it animates, so these sites show the
frozen-redraw form.

- 254 [350] of 649 [838] sites, in 118 [162] scenes.
- By animation:

  | animation | sites |
  |---|---|
  | FadeIn | 194 [250] |
  | FadeOut | 75 [119] |
  | Indicate | 16 [34] |
  | Create | 12 [22] |
  | Circumscribe | 7 [13] |
  | GrowArrow | 6 [6] |
  | `.animate` | 4 [5] |
  | Flash | 3 [5] |
  | Write, GrowFromEdge, TransformFromCopy | 3 [4] together |

- Circumscribe and Flash draw new shapes around the object rather than animating it. Without them, 253 [347] sites
  in 118 [162] scenes remain: T 144 [205], B 88 [117], U 21 [25].
- 126 [148] sites are not bound to a name, because they are returned or passed straight on. Their plays are not
  followed, so these counts are a floor.

### The cover (mirror; the traced variant also uses the shape match)

431 [556] core scenes are refused with every class on, on either clock. The two clocks give the same frees.

| k | lifting classes whole, beam | classes whole, greedy | always_redraw traced only (all-T scenes), beam |
|---|---|---|---|
| 1 | 12 [13] | 12 [13] | 2 [2] |
| 2 | 19 [25] | 19 [25] | 6 [6] |
| 3 | 26 [32] | 26 [32] | 10 [10] |
| 4 | 33 [37] | 32 [39] | 18 [24] |
| 5 | 58 [71] | 42 [51] | 31 [37] |
| 6 | 69 [89] | 69 [89] | 36 [44] |
| 7 | 78 [100] | 78 [100] | 42 [50] |
| 8 | 92 [114] | 86 [108] | 50 [64] |
| 9 | 151 [184] | 92 [118] | 72 [90] |
| 10 | 194 [238] | 96 [123] | 95 [117] |

- **Returns do not flatten by k = 10. They accelerate**, because each scene is blocked by several classes at once.
  Exhaustive search agrees with beam and greedy for k <= 3.
- **Greedy is myopic.** The best set of ten found is the bake's terminal refusals lifted together:
  - hold, live copy, two writers, BAKE_LIVE_OBJECT_WRITE, BAKE_ANIMATED_READ and BAKE_MAKES_MOBJECT;
  - with always_redraw, admission clause 2, TIME_VARYING_READ in construct, and MANIM_IDIOM state (shape).
- **A traced-only always_redraw frees about half of what a whole lift does** at every k from 5 up: 95 [117] against
  194 [238] at k = 10. Most always_redraw scenes have some B site and need the bake path.

## Caveats

- A lift switches a class's predicate off in the mirror. It does not show that the admitted frame matches the
  release; P2's per-family verdicts do that. A freed scene may still meet a class P1 could not mirror. The largest
  such class is the lowerings not yet implemented, which `../p1/class_map.json` lists.
- The B and U boundary is coarse:
  - "varying" means any call or attribute read in a test or loop bound, so a branch on a constant attribute is
    counted as B;
  - a closure over an author simulation object (such as `sim.v[0]`) is read as a position, so it counts as T when
    no branch or loop reads it;
  - helper calls are followed six deep.
- `cover.py` loads `held4_summary.py` and `idiom_raise_rows.json` from its own directory, as `../p1/admit_summary.py`
  does. Both are in `../p1/`.

## Runs

The runs were on palladion-cpu at nice 10, with each step started only below a one-minute load of 48 (`run.sh`):

| step | start (UTC) | load at start | free | end (UTC) | load at end | exit |
|---|---|---|---|---|---|---|
| redraw | 2026-12-16T13:21:40Z | 39.54 | 104G | 13:22:09Z | 43.16 | 0 |
| cover | 2026-12-16T13:22:09Z | 43.16 | 104G | 13:25:55Z | 43.41 | 0 |

Earlier passes of each script that day were superseded by these:
- redraw:
  - 13:15:55Z exited 1, from a bug in the call check;
  - 13:17:50Z and 13:19:54Z exited 0, before the show-or-hide and helper-shape refinements;
- cover: 13:16:23Z exited 0, to k = 6, before the traced variant.

The Circumscribe/Flash split was computed on the host from `sites.jsonl`. The inputs were P1's `admit.jsonl`
(sha256 004bf2dc08d1ed4d…, not committed), `run6-core.jsonl`, `copies.json` and `classes.json` (all under `../p1/`
or P1's host directory), and the pinned release's reference set on the host (not copied).

Files:
- `redraw.md`, `redraw.json` and `sites.jsonl`: the split, with one row per site, its reasons, shape and plays;
- `cover.md` and `cover.json`: the cover tables and sets.
