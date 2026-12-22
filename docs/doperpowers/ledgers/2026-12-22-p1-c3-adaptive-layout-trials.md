# C3 adaptive layout: the lesson trials

Question: when the content of a lesson changes, does its picture refit without anyone moving things? Design: `../specs/2026-12-22-c3-adaptive-layout-design.md`. The SDK for all trials is `c3/adaptive-layout` at 8bfd2b8aa, frozen until the last film is in.

## Registered before any draft

Authors are agents that have not worked on the SDK. They read the public guide (`docs/authoring.md`), the examples and public docstrings, and nothing else. Each writes narrated scenes on estimated word times and keeps notes on what the guide failed to answer. No author is told that layout is what is being tested.

1. **Growth, rewritten.** The narrated growth lesson of the fourth trial (C3 plan), same words and order, rewritten by one author so that a later author can change its mathematics. Then a second author makes the decay revision of that trial: 1/n of what is left lost n times, n = 52 added, the slope argument moved before the limit, a closing section on the half-life.
   *Passes* if at most 5 of the revision's changed lines repair layout. The first revision needed 82 such lines, or 56 if its number line's zoom counts as a new idea.
2. **Projectile.** New lesson, 75–100 s: how far a ball thrown at 20 m/s goes at 15°, 30°, 45°, 60° and 75°, the derivation of R = v² sin 2θ / g, why pairs tie and 45° wins.
3. **Sampling.** New lesson, 75–100 s: how the share in a poll of 10, 40 and 160 is distributed, the derivation of √(p(1−p)/n), what accuracy costs.

   For 2 and 3 the author gets a revision only after the draft is in: different mathematics, more cases, a longer formula, another order and a new section, narration rewritten. The revisions were written before the drafts and are withheld; their SHA-256 are `c00fec3f…6dac8c` (projectile) and `b3781a18…64b552` (sampling).
   *Passes* if no changed line of the revision repairs layout.

A line repairs layout if it moves, resizes, re-breaks or hides something that the change of content alone put in the wrong place. A line that states where new content goes does not. Each revision is counted from its diff, by the author first and then by this session.

Every film is read frame by frame by `python/palladion/layout/tests/film_check.py`, and by eye on stills. Text touching text, text cut by the frame and labels left half faded count as failures of the film, whoever caused them. Recorded beside the counts: whether the authors of 2 and 3 used areas, fitted axes and label columns without being told to.

## Results (2026-12-22, films on palladion-l4-spot2, SDK frozen at 8bfd2b8aa)

**No revision passes.** All four authors finished both films from the public material with no SDK change, and `film_check` finds nothing in any of the six films (0 strong, 0 weak; every third to fifth frame). The repairs are what failed.

| Revision | Lines added or changed | Repairs | The bar |
|---|---:|---:|---:|
| Growth to decay, first time (fourth trial) | 316 | 82 | |
| Growth to decay, on the rewritten lesson | 213 | 16 | 5 |
| Projectile: from level ground to a cliff | 280 | 53 | 0 |
| Sampling: from an even split to 4% | 286 | 58 | 0 |

Counts are the authors', from their diffs; this session read the decay repairs line by line and the other two ledgers item by item. The author of the rewritten growth lesson tried a negative rate on their own before handing it over, so the decay count may flatter the structure a little.

**Did they use the new forms untold?** Yes, all of them: areas, fitted axes and label columns are in every script, and the parts built on them followed. What broke lay outside them:

| Cause | Repair lines | What was done about it |
|---|---:|---|
| A number line whose range must change on screen | 14 decay | `P.LiveRange`: the same section now takes two short lines |
| Axes with equal units had to be scaled by hand, and the page followed by hand | about 19 projectile | `P.Axes(within=, equal_units=True)` |
| Naming curves clear of each other | 18 projectile | `P.CurveLabels` |
| Axes cross at zero, through the first bar; bars and their edges are the author's | about 20 sampling | under way |
| Written out by the author where the library had a form (a typed range, `next_to` where `place` would break and shrink) | about 14 sampling | the guide |
| The script's own: three colours for three cases, a table chosen over labels, a diagram whose distances shrank | the rest, about 45 | nothing: teaching or programming choices |

**What stopped authors most often, whatever the subject:** plain reads refused after any `play` that holds a narration; a morph and a later fade of its result refused in one `play`; the second name in `TransformMatchingTex(a, b)` fading nothing; one line of a stack that cannot be scaled; `palladion.json` and the timing windows missing from the guide. Each is being fixed on its own branch.
