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
