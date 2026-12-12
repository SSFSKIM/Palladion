# The remover hide-only cut's final read: three false negatives (c3/v1-remover-hide at f1a018dc5)

Read at high (doperpowers:reviewer-high), bounded to one question: a shape trunk (996186dcf) draws right that the head draws wrong. Values as the read recorded them; release = Manim CE 0.20.1 (pinned); 30 fps. The head was shelved on these under the stop rule. The gate is `Compiler._leaves_at_own_end` (python/palladion/timeline/compile.py on that branch).

## P1-a: indirect and late-attached readers of `visible` (compile.py:1833-1846)
Scene: `s.camera.frame.move_to((0, x.node.read('visible'), 0))`; play `Succession(FadeOut(x, run_time=.2), Wait(.4))`; an unrelated green circle observed.
- trunk: the circle's screen y stays -1 through f17, becomes 0 at the clean-up (f18).
- head: the camera jumps at f6.
Same early move with `s.core.root.translation` reading x's visible; with a node reading an unattached Tracker whose value reads it; with a ParametricCurve whose geometry function reads it.
Cause: the read index starts at the root's children; it misses the not-yet-attached camera view, reads into detached trackers, and geometry components.

## P1-b: a later animation of the subject that emits no clip on it (compile.py:1794-1800)
Scene: x a member of a rigid `Owner(CoreGroup(), x, y)`; play `Succession(FadeOut(x, run_time=.2), g.animate(run_time=.2).shift(UP), Wait(.2))`.
- release: x fully opaque at f12-17 (the group animation interpolates its members toward their prepared target, which holds x at its begin state).
- trunk: x drawn at f12-17 (matches).
- head: x hidden from f6.
Minimal form without an owner: `Succession(FadeOut(x, run_time=.2), x.animate(run_time=.2), Wait(.2))` (a builder with no change; it emits no clip), same release/trunk/head result at f12-17.
Cause: visibility events and emitted clips do not index every subject a leaf animates; Manim's later writer resets the member toward its prepared target.

## P1-c: a group's clock sample vs the leaf's own finish (compile.py:1767-1771)
Scene: inner `Succession(FadeOut(x, run_time=.2, rate_func=there_and_back), Wait(.2), rate_func=lambda t: .25*t)` followed by `Wait(.2)`, inside an outer Succession.
- release: at f12 the inner clock has sampled the fade only to its halfway point (opacity 0); Manim then calls the leaf's finish(), there_and_back(1) = 0, so x is fully opaque at f12-17.
- trunk: matches all six frames.
- head: draws nothing at f12-17.
Cause: `_emitted`'s v(1, ...) evaluates the truncated group sample, not the leaf's own end.

## What the three remover heads taught (for the lifecycle page's "what was tried")
Three designs for one defect (a non-last remover in a Succession drawn restored from its own end to the play's clean-up) went through five reads, and each ended on the same thing. The clip extension and the restore instant moved a property write to the clean-up edge and had to order it against every other write on that edge; the hide-only cut moved only the visibility event and had to prove nothing else touches the object in the stretch. Each local rule was beaten by a piece of Manim's lifecycle it did not model: begins writing in list order, a group finishing all members before cleaning any, a later writer resetting a member toward its prepared target (P1-b), a group's clock stopping short of a leaf whose finish() still runs (P1-c), and readers reaching the object through paths no index enumerates (P1-a). A gate that proves an absence by listing kinds of touch leaves the next kind open; closing it by construction worked for presence (one writer of `visible`) but not for "who animates this subject" or "what value does finish() leave", which only running the lifecycle answers. The repros (removers_review, removers_fallback, removers_hide, removers_owner14, corpus_moves, and these three) are the model's tests.
