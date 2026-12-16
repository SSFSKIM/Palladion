# C3: the redraw floor — `always_redraw`, and `become` in an updater

Boundary design for the lift that builds a scene whose object is rebuilt by Python at each updater call (child of `docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md`, `AD13`). It replaces two parts of "the stage page", `docs/doperpowers/plans/2026-12-12-p1-c3-bake-y-stage.md`: section 3's *Geometry an updater makes: the floor*, and section 8's S1 and S5, frozen on 2026-12-13 and never built. "CE" is Manim CE 0.20.1, cited as `file.py:line` under its `manim/` package. "The probe" is a measurement the first read made on CE. Counts are distinct scenes [files]. A *mirror* count is a run of the pinned release with the SDK's refusals mirrored on it.

**Status.** Draft 2, 2026-12-16, against main `3a8884c72`. The first adversarial read (needs attention, twelve findings) and main's rulings on it are taken in; a second read and `C12` `N1`'s author's read come before any code. **[open]** marks what is still owed.

**What it is for.** `always_redraw` raises `MANIM_IDIOM` on every call (`python/palladion/compat/table.py:3788`), and so does `become` (`:2728`). In the whole-set census (V10's redraw census record and `ladder.md`; a mirror on the exact clock over 4,157 [5,582] scenes) the class fires on 1,928 [2,614], is the first refusal of 1,549 [2,087] and the only refusal of 187 [255].

| Rung (the record's name) | Lifted, cumulatively | Exact | Manim |
|---|---|---|---|
| 0 | nothing | 792 [1,031] | 783 [1,017] |
| 1 | `always_redraw` | 979 [1,286] | 944 [1,238] |
| 1′ | construct-time tracker reads made only by a redraw's creation call | 1,110 [1,439] | 1,062 [1,373] |
| 2ab1 | those made by another updater's first call, or resolvable at build | 1,177 [1,532] | 1,124 [1,461] |
| 4ab1 | the state family and the bake's live-copy refusal | 1,402 [1,834] | 1,332 [1,738] |

**The +318 [408] from rung 0 to 1′ is a filter-removal delta, not a bound on the floor in either direction.** The mirror keeps a redraw's updater out of its updater path, stops early in a scene with no author updater, and may send the remaining updaters to tracing (`docs/doperpowers/ledgers/2026-12-15-p1-c3-v10-visibility/p1/admit_summary.py:137–139`, `:198–216`); the floor forces every updater of the scene to bake. The creation-call class matches a file and line inside a gap between plays, not the caller (V10's `ladder.py:69–89`). The ladder has no lift for an author's own `become`, which fires on 176 [249]. And section 2 refuses closures the mirror passes: a play over the redraw alone touches 118 [162] of the core's 206 [274] such scenes. **The floor's figure is the mirror rerouted as the floor routes a scene, with section 2's refusals: [open], V10's, after its queued runs.** Rung 4ab1 is no ceiling; the gates after rung 4 unrestricted (1,415 [1,849]) are transforms 511, the scene shape match 478, `BAKE_ANIMATED_READ` 401, admission clause 2 276 and the hooks shape match 241.

## 1. What changed since 2026-12-13

1. **No callout carries the geometry, and the floor depends on no session.** The frozen text put a geometry write in the builder's answer to a stage callout. The stage's session stays planned and its jobs layer is on main, but no SDK code emits an external step. The bake's samples are made and played in the builder (`python/palladion/animation/bake.py:108`, `:122`), and geometry rides the wire container as hash-addressed `PathData` resources in one resource frame (`python/palladion/core/scene.py:743`; `python/palladion/runner/__init__.py:397`).
2. **The 64 MiB cap is a message frame's** (`cpp/daemon/ipc/include/palladion/daemon/ipc/frame.h:30`; `python/palladion/client/protocol.py:29`). The resource frame's is 4 GiB less one byte (`frame.h:31`; `protocol.py:30`). The message cap binds a redraw only on a `measure` reply for its strings (`cpp/daemon/core/src/measure.cpp:49`).
3. **CE keeps one redrawn object and edits it in place;** the frozen text had it rebuilt each call, and modelled a pool that shrinks. Items 3 and 4 state what CE does.
4. **Main's bake cannot build one yet.** Its runner compiles once and a bake scene raises `BAKE_NEEDS_RUNNER` (`runner/__init__.py:913`; `bake.py:413–417`); a step that makes a mobject is `BAKE_MAKES_MOBJECT`; every call on a play's copy is refused. Section 5 names these as prerequisites.

## 2. The boundary (binding)

Each line is admitted on the CE lines, the record or the probe it cites. Anything it does not name is refused by name.

1. **The closure runs only in the builder.** `always_redraw(f)` is `mob = f()`, then an updater with no `dt` that ignores its argument and calls `mob.become(f())` (`animation/updaters/mobject_update_utils.py:104–105`). A scene with one is a bake scene whose every updater bakes, and its calls are the one schedule's (the stage page, section 1, items 1 and 14). The package holds data only (root `I1`). An author's updater that calls `become` is the same floor outside a play; item 6 parts the two.
2. **Creation is an ordered event at the line, with the line's inputs.** CE calls `f` there, whether or not the object is ever added, is introduced later, or loses its updater before the timeline (`:104`). The probe: `p = Dot(LEFT)`, `r = always_redraw(lambda: Dot(p.get_center()))`, `p.shift(4 * RIGHT)`, both added, a static wait: `r` stays at −1. So the SDK makes the call at the line, in script order, reading what is authored there, as a call at the line already does first (`python/palladion/animation/updaters.py:529–552`). Its result is the persistent object: its family, its own updaters and what `become` never copies start there. A tracker read as a number there is a constant, so root `I1`'s guard is not met; 3,228 of the census's 5,308 construct-time reads are such calls. Nothing is deferred to frame 0. Where the line's state cannot be read within `I1` (a value an earlier play left, outside the play form's proved list; a box only the scene's run gives), creation is refused by name.
3. **What is baked is CE's object after the call, member for member.** `become` runs `align_data` and then copies each aligned member's points and seven style attributes (`mobject/mobject.py:3208–3211`; `mobject/types/vectorized_mobject.py:1871–1879`). `align_data` is recursive and changes both sides (`mobject.py:2922–2928`): it pushes a pointed side into a child copy where the other has no points (`:2958–2972`), grows the side with fewer members by faded copies inserted between the old ones (`:2949–2956`, `:2981–3001`), and below the root, where `become`'s skip does not reach (`:2928`), subdivides both members' curves to one count (`vectorized_mobject.py:1723–1795`). The probe: `VGroup(Square()).become(VGroup(CubicBezier(ORIGIN, 4 * UP, 4 * UP, RIGHT)))` leaves the object's anchor centre at 1.5 where the argument's was 0, about 203 px. **Binding: after each call the builder's working family equals CE's in every member's points, anchors included, and attributes; working and packaged boxes come from those anchors.** How the port is written is the builder's. *Why not bake the closure's output:* it is not what CE draws from, nor what a follower reads.
4. **A slot is a position of the aligned family.** At a frame it shows its occupant's points, and nothing where the position has no occupant or the occupant has no points. What `become` does not copy (`z_index`, cap, join) is the occupant's at that frame. A member other than the root that carries an updater after alignment is refused by name until the schedule produces its calls: a pushed or split copy inherits its source's, the redraw's own included (the probe: a redraw that returned a `Dot`, then a two-dot group, made four closure calls in one update, `mobject.py:933–941`).
5. **The schedule alone decides where a redraw holds:** after all of a boundary's writes, exactly where it emits no call. On Manim's clock that is CE's static rule whole: the `frozen_frame` override, scene updaters, `always_update_mobjects`, a stop condition and `dt` updaters (`animation/animation.py:620`; `scene/scene.py:423–434`). On the exact clock an updater without `dt` is called on every frame of a wait (`python/palladion/animation/schedule.py:673–692`): the default clock's named difference (the frame-clock page, `docs/doperpowers/plans/2026-12-11-p1-c3-frame-clock.md`), beside the j = 0 call (the stage page, section 1, item 13).
6. **A play that animates the redraw** (main's ruling, 2026-12-16). *Admitted:* `always_redraw`'s own writer under a play that suspends updating, where the copies' calls leave the play's inputs unchanged and the object's point-bearing family matches the copies' (`animation/transform.py:232–239`). It shows frozen at the play's start and is rewritten at the first call after it (`docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/kinds.out:3`, `:6`, `:9`; the probe, halfway through `FadeIn`, `FadeOut` and `Indicate`). An overwritten call's output is dropped from the shown sample only; working state keeps it. The end follows CE's order: `finish` resumes and calls the updater (`animation.py:225–227`), `FadeOut`'s clean-up removes the object and interpolates back to 0 (`animation/fading.py:190–192`), and the after-loop update calls only what is still on the scene (`scene.py:1376–1380`), so a follower reads the removed object's terminal value by that order. *Not on the hold:* an argument-bound writer (`lambda m: m.become(f())`), which edits the play's copies and shows live (`kinds.out:1`, `:4`, `:7`), and `suspend_mobject_updating=False`, where the scene's update runs last (`scene.py:1691–1695`). Both are baked in CE's real order where the copy-event lift serves them, and refused by name otherwise. *Refused:* a class whose step is not `Transform`'s (`Create` writes points alone, `animation/creation.py:132–134`); a member count that grows during the play; a play that writes the redraw's geometry. Nothing here builds before the copy-event lift (section 5).
7. **Reads.** Inside a call: the builder's working values. A value a clip animates is `BAKE_ANIMATED_READ` until M1b's served read lands (`c3/v5-m1b`). A runtime input in the reach is refused as a baked sink. A read only the stage's session could serve is refused by name: the census's residue of construct-time reads that are neither resolvable at build nor an updater's first call (11 [12] scenes at rung 2ab1), for which no ruling under `I1` is asked. From outside: another updater's read is a working value; a package expression's read or a play's captured read of a box whose subtree holds a slot is `REDRAW_BOX_READ` until the schema step makes it exact (item 9).
8. **What a call may make.** `BAKE_MAKES_MOBJECT` is lifted for the call's result and for scratch objects that compute it and do not outlive the call (the SDK's own `BraceBetweenPoints` builds a temporary `Line`, and `Brace` measures a turned copy: `python/palladion/geometry/brace.py:391–402`, `:267–272`). An object that outlives the call, joins or leaves the scene, or is given an updater stays refused.
9. **Output kinds.** A path member is flattened to plane points in the slot's coordinates (`cpp/ir/schema/resources.fbs:10–13`). A typeset member is one variant per distinct string and arguments, typeset once at build. **An unchosen variant has no geometry at all:** every glyph child at the empty choice and no parent outline, because a typeset node keeps a permanent outline and a box read ignores visibility (`cpp/eval/src/scene.cpp:824–845`; `cpp/eval/src/reads.cpp:981–1038`). Until the schema gives that, `REDRAW_BOX_READ` covers every subtree that holds variants. An aligned faded member is different: it is real, and its points count (`vectorized_mobject.py:1696–1700`; `cpp/ir/schema/package.fbs:95–100`). *Refused until a row pins it:* a member off the plane; a mobject that is not a vector path or text; `become` with a match or stretch argument (`mobject.py:3191–3206`).
10. **Identity.** The script's own handle on a member of a redraw, used outside a baked call, is refused: a position's occupant changes. A `copy()` of a redraw the script keeps is refused: CE's copy never redraws, and its updater rewrites the original (`mobject.py:884`). A schedule verb on the redraw is the schedule's.
11. **Everything the floor writes on a redraw's nodes is discrete** (main's ruling, 2026-12-16): geometry, placement and paint are selected by one rule from the step's instant, piecewise constant, right-continuous, breaking only at grid instants. *Named difference:* a redraw has no motion inside a frame; S5's expression form does.
12. **Size and transport.** A design that later routes redraw geometry through a callout inherits the 64 MiB cap per answer and refuses by name over it. A scene's size budget is a named refusal over its total wire bytes after alignment, set by main at the schema step.

## 3. What crosses to the schema and to `C12` (binding)

**`C12`'s three, as `N1`'s author gave them (2026-12-16).** `N1` consumes nothing else: no new evaluator call, and the worker boundary is unchanged.

1. A node's geometry on a frame is one baked clip, selected by that frame's instant alone (integer time to pool entry), in the node's local coordinates. The selection reads no evaluated world. If a redraw's closure depends on the camera or on another node's world, that node is declared a read node instead, and `N1` then owns it on every camera frame.
2. Each pool entry is addressed by content (a key in the package), so `N1`'s sections digest and the frame key hash the selected entry's key, and frames that select equal entries are equal by key without reading bytes.
3. The entry changes only on the scene's frame grid. With a shutter, the steps inside a frame select per step instant by the same rule, and `N1` owns the node exactly on the steps where the selected key changes. Its carried steps do not run on a camera-only frame.

**How the floor meets them.** No slot is a read node: what a closure reads is served in the builder or refused there, and baked as points, so contract 1's last sentence has no case on the floor and applies only to a closure S5 lifts to an expression path. A step selects by its own instant, `floor(clamp(t − start, 0, end − start) / F)` (the ruling of 2026-12-13, `docs/doperpowers/plans/2026-12-11-p1-c12-n1-frame-values.md`). `C12` writes the frame description's carry (main, 2026-12-16, replacing that ruling's assignment), and `C3` reviews its diff against the evaluator side. **`C12`'s acceptance, not `C3`'s:** placement and paint held at every shutter instant, and a repeated-key case (entries A, A, B), where today's stepped test sees an index advance and not a key change (`cpp/scene/src/varies.cpp:305–318`). Main has sent both to `N1`'s author.

**The schema ask (main's).** Main prefers `Choice` on a `Path2D` with `PathData` alternates, the Glyph's form (`package.fbs:67`; `cpp/eval/src/scene_impl.h:275`, `:281`), and decides the encoding at the schema step: the precision, and whether alternates share a pool by hash. What it must give: a slot's geometry at an instant is one alternate or none; alternates are addressed by hash (`package.fbs:1032`); a box read counts the chosen alternate's points and nothing for none, text variants included (item 9); and a clip's samples can be marked held for the frame, since only `Visible` and `Choice` are discrete today and every other sample blends toward the next (`cpp/eval/src/properties.cpp:19`; `cpp/eval/src/bake.cpp:278–293`).

## 4. Price: sensitivity estimates, not bounds

**Bytes on the wire.** Measured by the first read with the real emitter: a distinct one-curve entry is about 228 bytes against 66 of points and verbs, and an eight-curve entry 548 against 409. An entry costs about 140 to 160 bytes beyond its curves, so the entry count matters as much as the curve count. The scenarios multiply the core's curves a frame per scene (50, 648, 2,582: the closures runs' run 3) by the whole set's calls of the most-called site at 30 fps (773, 1,492, 3,508):

| Scenario | Curve-frames | Eight-curve entries | One-curve entries |
|---|---|---|---|
| 50 × 773 | 38,650 | 2.6 MB | 8.8 MB |
| 648 × 1,492 | 966,816 | 66 MB | 220 MB |
| 2,582 × 3,508 | 9,057,656 | 0.62 GB | 2.1 GB |

**What these are not.** The 2,582 is the largest sum of a scene's closures' medians, not a peak frame, and the rider measured the argument before alignment, so nothing here counts slots after it. The frames are calls, not shown frames. A product of two populations' marginals is neither a quantile nor a bound. The core's 38% distinct outputs is not a byte ratio. Playback tables pad to a power of two plus one (`bake.py:2287`). A scene written for 60 fps doubles its row (20% of the 1,549 are; V10's `own-fps.md`), which puts the last scenario's upper end at 4.1 GB, at the resource frame's cap. **So no headroom is claimed.** The first slice measures wire bytes after alignment, with slot and entry counts, and main sets item 12's budget from them. No fingerprint run is queued, and points stay at `PathData`'s precision. One answer of 64 MiB would hold about 0.3 million one-curve entries.

**Build time.** The bake's call costs 451 µs warm, measured with a one-rotate body (`docs/doperpowers/plans/2026-12-14-p1-c3-v5-bake-speed.md`, condition 5). Not measured: constructing the output, the port, hashing, creation events, the other updaters the floor forces to bake, and typesetting (distinct strings per closure on the core: median 2, p90 232, max 1,314). As a scenario only, 2,300, 11,900 and 94,700 redraw calls at 0.75 to 1.45 ms are 1.7–3.4 s, 9–17 s and 71–137 s at 30 fps. CE makes a plain updater call in 30 to 80 µs.

## 5. Prerequisites, heads and authors

**Prerequisites; none needs a daemon callout.**
- **The production two-run handoff.** `c3/v5-m1b` carries it, unlanded. `V5`'s successor lane.
- **The copy-event lift, for item 6:** calls on a play's copies, and the overwrite order at each frame and at the end. It is not `c3/v13-hold`, which at `648e490b2` still refuses every call on an animation's copy and exempts only a group's lone `Wait` on Manim's clock. Author **[open]**, main's to name.
- **M1b's served read,** for a closure that reads an animated value.

**Heads, as main confirmed them (2026-12-16).**

| Head | What | Author |
|---|---|---|
| The schema step | section 3's ask and its version | main |
| The frame description | the carry in `cpp/scene` and its acceptance | `C12` (`N1`'s author) |
| The evaluator's selection | `cpp/eval`: selection at an instant, held samples, box reads, validation | `V5`'s successor lane |
| The builder | the port, creation events, geometry in the samples, item 8's lift, section 2's refusals | `V5`'s successor lane |
| The SDK surface and compat | the two rows stop raising; the handle and its slots on the scene lists, owners and presence; the compile's emission | `V3`, with `V11` for the texts |
| Acceptance | a CE row for each admitted line; the rerouted mirror; a translated scene built through the ordinary runner | `V10` |

## 6. S5, the later speed lift

A recognised shape written as expressions takes its closures off the floor: no Python per frame, no package growth, keys that cache, motion inside a frame. It is a lift on the floor and not an alternative, because it builds a different set. On the core (a shape match, `docs/doperpowers/ledgers/2026-12-15-p1-c3-v10-visibility/redraw/README.md`) 277 [370] of 649 [838] sites are traceable, and every site is in 50 [67] of 206 [274] scenes. The whole-set split is **[open]**.

## 7. Read

The first read checked every CE cite against 0.20.1 and found no other drift. All twelve findings are taken: items 2 to 6, 8, 9 and 11 and sections 3 to 5 are rewritten on them, and the cases it could not see proved are cut to refusal. The second read should check:
- **Item 3.** Whether "equal to CE's family after each call" is a contract a builder can meet and a test can show, and what else `align_data` or `become` changes that the item does not name.
- **Item 4.** Whether any occupied, pointed position can still draw wrongly, and whether the inherited-updater refusal catches every way a member gains a callback.
- **Item 2.** Whether a creation event with authored inputs can differ from CE's in a script whose body precedes the timeline.
- **Item 6.** Whether the admitted case is fully fenced: unchanged inputs, matching families, and the end's order for a follower.
- **Items 9 and 11 and section 3.** Whether anything the floor writes can still blend inside a frame or count toward a box while unchosen.
- **Section 4.** Whether any sentence still reads as a bound.

## Open

- The floor's own rerouted mirror, with section 2's refusals; `become` inside against outside an updater; the whole-set split for S5 (`V10`).
- CE rows owed before code: `FadeIn` and `FadeOut` over a redraw, with a follower of the removed object; a creation event against later edits of its inputs (`V10`).
- Wire bytes after alignment, slot and entry counts, and the per-call cost of a redraw call: the first slice.
- The play form's proved list for a creation line that follows a play (`V3`).
- The copy-event lift's author, and the schema step's encoding and size budget (main).
