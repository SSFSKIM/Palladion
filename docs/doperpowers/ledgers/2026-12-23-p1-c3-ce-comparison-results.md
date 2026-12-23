# C3 against Manim CE: results, 2026-12-23

The 36 [registered tasks](2026-12-22-p1-c3-ce-comparison-tasks.md), each made and then changed in both tools. Palladion side: SDK frozen at 7e93f4011, four authors who had never seen it, public guide and docstrings only; each script was frozen before its change was disclosed. Manim side (P is Palladion, CE is Manim CE 0.20.1): the original script as it exists, the same change made by another author. The two sides never saw each other.

**In short.** Everything asked for could be made and changed. Palladion's films are right more often and look better to blind judges, its scripts are shorter and its renders several times faster. **A change does not cost less in Palladion**: the same number of lines in all, and more of them repairs.

| Family (scenes) | Facts wrong, P / CE | Looks better after the change, P / equal / CE | Repair lines, P / CE | Asked lines, P / CE |
|---|---|---|---|---|
| geometry (1, 2, 7) | 0 / 0 | 0 / 1 / 2 | 11 / 5 | 30 / 50 |
| matrices and linear maps (3, 24, 25) | 0 / 4 | 3 / 0 / 0 | 8 / 14 | 26 / 20 |
| data and tables (4, 17, 26) | 0 / 5 | 2 / 1 / 0 | 11 / 6 | 23 / 25 |
| motion and transforms (5, 6, 8, 9, 11, 12, 20) | 0 / 7 | 5 / 2 / 0 | 6 / 12 | 56 / 52 |
| equations (10, 27, 28) | 0 / 1 | 2 / 1 / 0 | 8 / 2 | 36 / 39 |
| plots and calculus (13, 14, 15, 16, 21, 32, 33) | 0 / 10 | 6 / 1 / 0 | 38 / 39 | 74 / 86 |
| camera (18, 19, 34) | 0 / 3 | 2 / 0 / 1 | 2 / 8 | 33 / 35 |
| fields and waves (22, 23, 30, 35) | 4 / 8 | 2 / 0 / 2 | 26 / 8 | 36 / 54 |
| networks and diagrams (29, 36) | 0 / 4 | 2 / 0 / 0 | 34 / 18 | 28 / 28 |
| probability and counting (31) | 0 / 4 | 1 / 0 / 0 | 5 / 3 | 5 / 4 |
| **All 36** | **4 / 46** | **25 / 6 / 5** | **149 / 115** | **347 / 393** |

- **Can it be said:** all 36, by authors who had only the public guide. Three needed a workaround: a picture from an array and a magnifier (4, 19), and a value painted over an area (30, about 1,000 bands).
- **Is it right:** three judges measured each film against the registered facts without knowing the tools; letters were shuffled per scene. A fault in both films of a side counts twice.
- **Looks:** the same judges. Of the first versions 26 were better in Palladion, 8 equal, 2 better in CE.
- **Repair:** one reader counted all 72 changes by one rule: a line about something already there that the change displaced, or whose form could not take the change. By that rule the changes come to 519 added lines in P and 510 in CE. The authors' own counts, more lenient, give 76 repair lines and 75.
- **Script length** (code lines, first versions): gallery scenes 332 in P, 501 in CE; lesson scenes 924 and 2,504, where the CE scripts include the lesson's helpers.
- **Time:** encoding the changed film at 1280x720 on the same machine: median 6.8 times faster than CE's Cairo render, 402 s against 1,743 s over the 33 scenes with both times. Load varied and the CE times include start-up. Slower than CE: scene 20.

**Why repairs are not fewer.** 130 of Palladion's 149 repair lines had a form that would have followed: 75 are code written for one case and rewritten as a loop or function, 31 are things moved or resized to make room. The authors placed things by typed coordinates and `next_to`, as in Manim, although the guide opens with areas; where layout was not used it could not help. 19 lines had no form that follows: a stack that becomes a row when short of room, a path with branches, a rewrite onto a label that follows something, a read of a grid after one of its items was morphed.

**What limits the result**
- The Manim originals are existing scripts, and their flaws had to stay; the Palladion films were composed fresh from the description. Part of the difference in looks and in failed facts is that, not the tool. The gallery scenes in particular were never meant as finished films.
- At least 9 of CE's 46 failed facts are times 0.7 to 2 s from the description, in scenes whose times came from narration.
- One reader made the count. Criterion 4 of the plan (does it compose) was not tested by itself.

**By family** Palladion is equal or ahead on facts everywhere and ahead in the look in all but two families: geometry, where the changed films of 2 and 7 look slightly better in CE, and fields and waves, which is level. On repair it is behind in geometry, tables, equations, waves and networks, ahead in matrices, motion and camera, equal in plots. So the owner's aim, "as well or better", is met for what can be shown and how it looks, not yet for the cost of a change.

What the authors met is being fixed on `c3/fix-placing` and `c3/fix-motion`.
