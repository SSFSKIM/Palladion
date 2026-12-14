# Architectural read 3: the keys design for order across the external order (unsound as written)

Reviewer `a771766c15cd859a1` (doperpowers:adversarial-reviewer; astra, 45 messages, all at high), 2026-12-12, of the
bake-session page's third version (frozen copy, 273 lines; sections 2 and 1.4). Links are from the repository root.
The golden is `tests/parity/goldens/updater_calls.json` at 378004ede (44 cases). Variants of golden cases below are the
reviewer's deductions, not new release runs. No builds or tests were run.

## Verdict

**Unsound as written.** Keep the one-value package. The missing proof is that each lowered read selects the release's
version in the evaluator state where it is actually consumed. All seven areas of the brief were examined. No separate
blocker in whole-round replay discarding earlier samples, ordinary interpolation, or the no-intraframe-schema
constraint. Finite stable discovery facts can converge, but physical trackers and exports can disappear on absorption;
retain logical read sites and rederive their forms rather than treating a superseded carrier as script drift (section 6).
Not verifiable in code: termination, and the future producer (`python/palladion/animation/schedule.py` at faf25d2f0 has
no per-frame calls or boundaries yet).

## Findings

1. **[Critical] A lower-order final value can be invisible to its reader** (section 2b; section 4). Golden case 21,
   `attach: between plays, then a non-static wait`. Force the newly attached tick on D external and add an
   already-active traced, stateless follower F after D in list order, copying D.x. At frame 6 the recorded D writes are
   1/64 and 2/64; by the recorded pass order F's last call sees 2/64 (F is the reviewer's addition). There is only
   E → F, so 2b puts F above E reading D directly. But head 2's C2–C3
   (`/docs/doperpowers/plans/2026-12-12-p1-c3-v5-emitter-head2.md`) folds F's boundary calls into the **ending** piece.
   `/cpp/eval/src/step_bake.cpp` (295–318) takes that read in S1, which leaves out every clip starting at 6
   (`/cpp/eval/src/captures.cpp`, 145), including D's marked j = 0 piece. F gets 0, with no wrong-order or
   unwritten-sample error. The same problem defeats the blanket capture claim: S2 excludes positive-length starts too
   (`captures.cpp`, 308). *Change:* require each lowered read to select the intended producer in its actual S1/S2/S3
   state, not merely to have the correct order. For this seam, expose the needed value through a carrier **ending** at 6
   or move the consumer's computation to a piece that can see it; otherwise refuse. Check a reopened package as well as
   the bake.
2. **[Critical] Before the first call is not necessarily the previous frame** (sections 1.4 and 2a–g). Golden case 23,
   `attach set_x where the ending play shifts x: dt`: D.x is 0.9718711305989336 on frame 5, 1.0 after the play finishes,
   then 1.015625 and 1.03125 at frame 6. Make D external and attach a traced accumulator first in list order for the
   wait, adding D.x on each call. Its first addition must be 1, the second 1.015625 (inferred from that case and the
   follower-first order in case 35). 2a labels the first read `prev`, and 2b requires a lag key if the accumulator sits
   above E for the second read. A faithful k − 1 lag gives 0.971871…, not 1. The same error seeds a traced prefix tracker
   from the wrong value, and 1.4 and 2g would authorize a first-met read solely by order. The amendment's split rule
   (`/docs/doperpowers/plans/2026-12-12-p1-c3-python-bake-amendment.md`, 72) and section 4 already distinguish `s_start`
   for the writer, but not for its readers. *Change:* bind reads and prefix seeds to the last **value event on that
   object and key**, including finishes, body edits, starts and copy creation. Use k − 1 only if equivalent; carry the
   entry version or refuse. At frame 0 there is no previous frame: case 35 records −2 before −1. Head 2's folded base
   (its page, 250) already contains −1, and the existing reach test (`captures.cpp`, 336) does not count a starting clip
   as advancing. Preserve a distinct pre-call seed and account for marked starts in reach, not just in due selection.
3. **[Critical] The default placement can reverse a required traced edge** (sections 2c and 2h). Golden case 34,
   `follower: three handles`: leave counter A and follower B traced, force follower2 external, and prepend an unrelated
   external updater Z. The order is Z, A, B, follower2. B must be below E. A satisfies neither direct predicate, and E's
   first call Z comes first, so the default puts A above E. A → B → E is acyclic; 2h absorbs nobody. Ordinary traced
   reads are live leaves (`python/palladion/animation/updaters.py` at faf25d2f0, 49–58 and 1764–1797), so B reads
   A[k − 1]. At frame 1 A is 0, not −1, and the recorded B stays −1 rather than decreasing to −2 (that Z does not change
   these values is inferred). *Change:* solve all surviving same-frame edges topologically, propagating both sides
   transitively through carriers and producers; use the schedule only to break unconstrained ties. Also check every
   displaced **traced-to-traced** prev edge: for Z → A and B → follower2 with A reading B's old value, forced
   B < E < A makes A read B's new value unless this pair also gets a lag. Require lag < reader and lag ≤ advancing
   source. Membership in the component alone is not a placement proof. Conversely, two independent bakes bracketing an
   arbitrarily long follower chain can absorb every handle in that chain; that width is a cost, not a correctness defect.
4. **[Important] The external order needs a shared, stage-seeded working value** (sections 1.1, 1.14, 2 and 3). Force
   both counter and follower external in
   `/docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-m1-runs/follower_boundary.out` (line 7). The three distinct follower
   calls read 2, 3, 4, ending at 10. At E the immutable stage answer for the counter is 1 throughout; the follower has
   not itself written the counter, so 1.1's only exception does not apply. Reusing that answer ends at 4. This
   contradicts the amendment's earlier-bake rule (its line 55) and test 11, even though section 3's advisory views
   suggest the intended fix. *Change:* bind the exception to all preceding writes **within the callout**, not one
   handle's call, over stage-seeded working values keyed by object or copy and property. Reconstruct dependent reads
   from the updated leaves where possible, otherwise carry or refuse them; an immutable query cannot refresh them.
   Co-writer absorption is sound even if the last writer alternates, but only with this shared state and exports at
   actual cuts, not a fixed winning writer.
5. **[Important] Exact sparse spans cannot always be emitted or read as specified** (sections 2b–d; section 4). One
   non-static wait, E counter then a traced accumulating follower. The first wait in golden cases 43–44 has both entry
   and frame calls at 0, then one per ordinary frame; the follower therefore needs an inner export only at 0. No
   ordinary StepClip has due set {0}: negative starts are excluded (`/cpp/eval/src/timing.cpp`, 282), zero length is
   invalid (`/cpp/eval/src/tracks.cpp`, 328), and a marked [0,1] also writes at 1, forbidden here. At later boundaries
   an unmarked [k − 1, k] can work, but a fixed traced expression selecting a boundary-only export still reads that
   leaf on ordinary frames: all branches enter `step_live` (`captures.cpp`, 74) and the stage takes every live read
   before evaluation. The same conflict occurs when an external clip declares every form across its whole span.
   *Change:* split consumers by actual read set, or distinguish logical demand from physical carrier coverage and
   define harmless padding on all eagerly evaluated frames. Give frame-zero singletons a valid form, or explicitly
   absorb or refuse. Normal sub-frame interpolation of a continuously covered key is not itself a problem.
6. **[Important] The agreement check cannot compare what it promises** (sections 2e–f, 3 and 4). The request contains
   E's clip identities and sample indices j, not counts of scheduled Python calls or a due bitmap for the tracker and
   lag clips. A tracker emitted one frame early and held at the needed frame can return a perfectly valid stale number
   with exactly the same due set of E; the builder cannot distinguish it from a fresh value by this comparison.
   Conversely, case 33's three boundary passes and one pass have identical j at unchanged bounds but give follower
   values 9 and 2. The shared solver and re-solve
   (`/docs/doperpowers/plans/2026-12-12-p1-c3-v3-solve-orders.md`, 43) do not make the check useless: it can catch a
   mis-emitted interval of E. But the stage also cannot infer a clipless callout from E's clip bounds. *Change:* bind a
   session-only coverage source for zero-output and body frames, and compare stable identities and actual solved due
   indices for **all** carriers against schedule demand, including absent frames. Limit the claim to coverage and
   indexing; prove multiplicity and order against the golden, not a second scheduler.
