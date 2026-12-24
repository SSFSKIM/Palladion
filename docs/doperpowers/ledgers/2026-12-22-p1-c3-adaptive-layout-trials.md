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

## Second round, registered before any draft

The SDK is the first round's with the wave its results called for (live ranges, equal units, curve names, bars, trails, plain reads in narrated scenes, turning lines of a stack) on the forty-third landing; at 7e93f4011, after an independent review's 52 findings were fixed; it is frozen until the last film is in. New authors, new lessons, the same rules for authors, and each saves every script a render showed to be wrong before repairing it.

1. **Fit.** Six points, a line that turns about their mean, the squares of the misses, their total against the slope, b = Σ(x − x̄)(y − ȳ) / Σ(x − x̄)².
2. **Test.** A 95% test for an illness one person in a hundred has: 10,000 people split and split again, Bayes' rule, the answer against how common the illness is.
3. **Wave.** A square wave from 1, 2, 3 and 10 sine waves, the size of each, 4/(πn) derived, and the corner that always overshoots.

Each gets a revision of the first round's kind after its draft is in: other data, more cases, a longer formula, another order, a new section, narration rewritten. They are written and withheld; SHA-256 `1528a3b4…a66da6fa` (fit), `24600ed7…c537f7b8` (test), `b24edb76…6ee55825` (wave).

The changed lines that repair layout (first round's definition) are counted from the diff in three groups:

- **S**: nothing public would have followed the change, or what is there failed.
- **G**: something public would have followed it, and the author did not find it or used it wrongly.
- **A**: the author's own programming or teaching choice, which no layout form could make for them.

*Passes* if S and G are both 0 in all three. The author counts first, then a reader who has seen neither the SDK work nor the author's count, then this session; a line they place differently is named here. Films are judged as in the first round. The bar is on S + G because A is what any script in any library costs; A is reported beside it.

## Results of the second round (2026-12-23, films on palladion-l4-spot2, SDK frozen at 7e93f4011)

**No revision passes the bar of zero; the cost has come down.** Three new authors finished three lessons and three substantial revisions from the public material, with no SDK change. Repairs were about a fifth of the changed lines in the first round's two unseen revisions (53 of 280, 58 of 286), and are about an eighth here.

| Revision | Author: lines, repairs (S / G / A) | Independent reader: lines, repairs (S / G / A) |
|---|---|---|
| Fit: six plants to ten flats, weights, two lines | 222, 17 (2 / 9 / 6) | 222, 17 (3 / 10 / 4) |
| Test: one test to two, counts to odds | 292, 39 (17 / 7 / 15) | 279, 28 (12 / 6 / 10) |
| Wave: square to sawtooth, error added | 325, 44 (34 / 9 / 1) | 298, 23 (6 / 6 / 11) |
| All | 839, 100 (53 / 25 / 22) | 799, 68 (21 / 22 / 25) |

The two readers differ most on the wave: its author counts as repairs what had to be written another way because the SDK failed (14 quick waves that never finished building, a fill too coarse for a rippled curve, a zoomed axis that can't be numbered in π); a reader of the diff alone sees new content there. I follow the author: without those failures the lines would not exist.

`film_check` on every fifth frame of the revised films: no text touching or cut at rest; one strong finding, two curve names their author dimmed on purpose.

**What the S lines were, and what is done about each**

| Cause | Where | Done about it |
|---|---|---|
| No object for a counted crowd: whole rows and columns, visible marks, split again, gathered side by side | test, 11 to 12 lines | being built on `c3/crowd` |
| A `Sequential` of `Parallel`s doubles the compiler's work at every step: 14 steps never finish, without a message | wave, 9 | `c3/fix-motion` |
| After a `Parallel` of unequal lengths an unpinned action waits until just before the next pinned one, up to 5 s late, without a message | wave, 2 | `c3/fix-motion` |
| `CurveLabels` after a `LiveRange` has moved asks for 74.7 GiB; refused after a plot was scaled into place | fit, 2 and names placed by hand | `c3/fix-placing` |
| `ax.c2p(x, tracker.value)` after a play freezes the tracker without a message | wave, draft | `c3/fix-placing` |
| Stacked plots of different ranges can't share a unit of y | wave, 6 to 10 | open |
| A `LiveRange` axis numbered in multiples of π | wave, 6 | open |
| `get_area` samples a rippled curve too coarsely | wave, 4 | open |
| A part kept out of a matching rewrite | test, 3; fit | `c3/fix-motion` |
| A label for a marked point that keeps clear of the curves | test, 3 | open |

The G lines were mostly type cut by hand where `area.place` shrinks it, typed ranges where `P.data_range` follows, and times shortened by hand where an elastic `run_time` with `.until` follows. In the [comparison with Manim CE](2026-12-23-p1-c3-ce-comparison-results.md) the same habit is the largest cause: positions typed as in Manim.
