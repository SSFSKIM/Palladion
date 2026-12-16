# C3: the redraw floor — `always_redraw`, and `become` in an updater

Boundary design for the lift that builds a scene whose object is rebuilt by Python at each updater call (child of `docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md`, `AD13`). It replaces two parts of "the stage page", `docs/doperpowers/plans/2026-12-12-p1-c3-bake-y-stage.md`: section 3's *Geometry an updater makes: the floor*, and section 8's S1 and S5. That text was frozen on 2026-12-13 and never built. "CE" is Manim CE 0.20.1, cited as `file.py:line` under its `manim/` package. Counts are distinct scenes [files]. A *mirror* count is a run of the pinned release with the SDK's refusals mirrored on it: an upper bound on SDK builds, since it models no refusal raised in lowering.

**Status.** Draft, 2026-12-16, established against main `3a8884c72`. Before any code: one adversarial read, a read by `C12` `N1`'s author against the worker's code, then main. **[open]** marks a figure or a ruling still to come, listed at the end.

**What it is for.** `always_redraw` raises `MANIM_IDIOM` on every call today (`python/palladion/compat/table.py:3788`), and so does `become` (`:2728`). In the whole-set census (V10's redraw census record and its `ladder.md`; a mirror on the exact clock over the 4,157 [5,582] scenes with a record) the class fires on 1,928 [2,614] scenes, is the first refusal of 1,549 [2,087] and the only refusal of 187 [255] (161 [221] on Manim's clock). Each rung below adds to the one above:

| Rung | Lifted | Exact | Manim |
|---|---|---|---|
| 0 | nothing | 792 [1,031] | 783 [1,017] |
| 1 | `always_redraw` | 979 [1,286] | 944 [1,238] |
| 1′ | and a construct-time tracker read made only by a redraw's creation call | 1,110 [1,439] | 1,062 [1,373] |
| 2 | and such reads made by another updater's first call, or resolvable at build | 1,177 [1,532] | 1,124 [1,461] |
| 4 | and the state family and the bake's live-copy refusal | 1,402 [1,834] | 1,332 [1,738] |

**The floor is rungs 1 and 1′: 318 [408] scenes on the exact clock** (item 2 below is why the creation call's reads come with it). Rung 2's other reads and rung 4's classes are other lifts. Rung 4 is a bound, not a ceiling: the next gates after it are transforms 511, the scene shape match 478, `BAKE_ANIMATED_READ` 401, admission clause 2 276 and the hooks shape match 241. A residue holds a construct-time read that is neither resolvable at build nor an updater's first call: 11 [12] scenes at rung 2 and 13 [15] at rung 4, measured and named here, with no ruling under root `I1` asked for it. `become` anywhere fires on 176 [249] (110 [172] by the author's own call), and on 5 [6] it is the state family's only label and the scene builds once the family is lifted; its split inside and outside an updater is **[open]**. The mirror lifts the class whole, while section 2 refuses some closures, so the floor's first cut is below rung 1′ by an amount **[open]**.

## 1. What changed since 2026-12-13

1. **No callout carries the geometry.** The frozen text put a *geometry write* in the builder's answer to a stage callout. On main the bake runs whole in the builder: `record` runs every call and returns samples, and `provide` hands them to the compile that writes the package (`python/palladion/animation/bake.py:108`, `:122`). No SDK code emits an external step (`StepSource`, `cpp/ir/schema/package.fbs:820`, is written only by tests). So the geometry is a member of the bake's samples, and it reaches the daemon inside the wire container as hash-addressed `PathData` resources (`python/palladion/core/scene.py:743` shares equal bytes), sent as one resource frame (`python/palladion/runner/__init__.py:397`).
2. **The 64 MiB cap does not bound it.** That cap is on a message frame (`cpp/daemon/ipc/include/palladion/daemon/ipc/frame.h:30`; `python/palladion/client/protocol.py:29`). The wire is a resource frame, capped at 4 GiB less one byte (`frame.h:31`; `protocol.py:30`). The message cap binds a redraw in one place: a `measure` reply for its strings (`cpp/daemon/core/src/measure.cpp:49`). It would bind one answer again only if a session callout is later built to carry geometry.
3. **The release does not make a new object per call.** The frozen text said identity and the family list are rebuilt. CE's closure makes a throwaway object; the redrawn object is one object for the scene, edited in place (item 3 below).
4. **The bake refuses what a redraw is made of.** A step that makes a mobject or changes a group's members is `BAKE_MAKES_MOBJECT` (`python/palladion/animation/callform.py:100`, `:382`), and a play that suspends a baked object is refused (`bake.py:2174`).
5. **`V1` is gone, and the scale is the whole set's,** not the core's 289 [377].

## 2. The boundary (binding)

Each line is admitted on the CE lines or the record it cites; anything it does not name is refused by name.

1. **The closure runs only in the builder.** `always_redraw(f)` is `mob = f()` and then an updater with no `dt` that calls `mob.become(f())` (`animation/updaters/mobject_update_utils.py:104–105`). A scene with one is a bake scene, and its calls are the one schedule's (the stage page, section 1, items 1 and 14; `tests/parity/goldens/updater_calls.json`). The package holds data only (root `I1`). A `become` an author's own updater makes on its own object is the same call.
2. **The call that makes the object is a bake call, not a construct-time read.** CE calls `f` once at the line (`:104`). The mirror counts a tracker read as a number there as `TIME_VARYING_READ:construct`, and the same read at a later call as routing to the bake; 3,228 of the 5,308 such reads are a redraw's creation call. The SDK leaves that call for the bake, as a call at the line that meets `TIME_VARYING_READ` already is (`python/palladion/animation/updaters.py:523–541`). The bake makes it at the frame the script has reached at that line (frame 0 on main, where the body precedes the timeline), with its reads served or refused as any call's. Root `I1`'s guard is not met: the read is a build-time sample at a known frame. *Named difference, already the pending call's:* the script's lines between that line and the timeline do not see its result, and a read of the redraw there is refused by name.
3. **What is baked is the object after `become`, by family position.** `become` copies, member by member, the points and seven style attributes (`mobject/mobject.py:3208–3211`; `mobject/types/vectorized_mobject.py:1871–1879`), after growing whichever side has fewer members (`mobject.py:2954–2955`) with copies of its own members faded to nothing (`:2999`; `vectorized_mobject.py:544–553`). So a level's member count never falls, a surplus member is an invisible copy of a sibling carrying the sibling's points, new members are inserted between old ones, and what `become` does not copy (`z_index`, cap, join) stays the object's. The builder ports those lines onto a working family. **A slot is a family position; from the frame it first exists it always has geometry.** *Why not bake the closure's output:* it differs from the object in each of those four ways.
4. **Held where no call is made.** A wait with no `dt` updater on the scene calls no updater (`scene/scene.py:423–434`); the redraw's has none (the frame-clock page, `docs/doperpowers/plans/2026-12-11-p1-c3-frame-clock.md`, *Static*). The slot keeps its last entry.
5. **A play that animates the redraw is the bake's hold.** It is refused today, and built by the hold lift (`c3/v13-hold`, unlanded). The floor fixes what it must show: the copies' calls write the suspended original and the play's rewrite wins (`animation/animation.py:205–213`, `:297–298`), so the object is frozen at the play's start and jumps at the first call after it. *Admitted:* `FadeIn`, `FadeOut`, `Indicate`, `Rotate` and `.animate`, each a `Transform` whose step writes every member's points and all seven attributes each frame (`animation/transform.py:248`; `mobject.py:3075–3076`). Three have a per-frame record (`docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/kinds.out:3`, `:6`, `:9`); the two fades have the source lines and the authoring page's count (`AD7`: 6,168 leaves on an object written by `always_redraw` alone, in which no copy changed), and are owed a row before code. Calls during the play are made, for their effects, and their output dropped. From the first call after it nothing the play wrote survives. *Refused:* a class that rewrites less than the whole object (`Create` writes points alone, `animation/creation.py:132–134`, so style would follow live), or any class not listed; a member count that grows during the play; a play that writes the redraw's geometry (a morph from or to it, a trim, a dash, a warp), as for `StepTrail`.
6. **Reads.** Inside the closure: the builder's working values (its own state, constants, another baked object, another redraw's family). A value a clip animates is `BAKE_ANIMATED_READ` until M1b's served read lands (`c3/v5-m1b`, unlanded: served from the package built without the bakes, and checked against the finished one). A runtime input in the reach is refused as a baked sink. From outside: another updater's read is a working value. A package expression's read, or a play's captured read, of a box whose subtree holds a slot is `REDRAW_BOX_READ` until the schema step, so `Indicate` over a redraw waits for it. After it the read is exact, because CE's box is every family member's anchors whatever its opacity (`vectorized_mobject.py:1696–1700`), which is what the box channels count (`package.fbs:95–100`).
7. **What a call may make.** `BAKE_MAKES_MOBJECT` is lifted only for objects that are the closure's output or `become`'s argument and die with the call. One that outlives it (added to the scene, kept by the author, given an updater) stays refused.
8. **Output kinds.** A path member is flattened to plane points in the redraw's own coordinates, which are the slot's, since a slot carries no transform (`PathData` holds x and y, `cpp/ir/schema/resources.fbs:10–13`). A typeset member keeps one typeset node per distinct string and arguments, typeset once at build, chosen per frame, with its placement and paint as ordinary samples. *Refused until a row pins it:* a member off the plane; a mobject that is not a vector path or text; `become` with a match or stretch argument (`mobject.py:3191–3206`); an output member with an updater; a level that empties, where CE gives each surplus member a single point at that level's centre, the origin for an empty group, which enters the box (`mobject.py:2988`; `vectorized_mobject.py:1861–1866`).
9. **Identity.** The script's own handle on a member of a redraw, used outside a baked call, is refused: a position's occupant changes when the family grows. A `copy()` of a redraw the script keeps is refused: CE's copy never redraws, and its updater rewrites the original (`mobject.py:884`; `:105`). A schedule verb on the redraw is the schedule's, as for any updater.
10. **Clocks.** No rule of its own. On the exact clock the calls are those made while the object is on Manim's scene lists, with the j = 0 call as the bake scene's named difference (the stage page, section 1, item 13); on Manim's clock they are the producer's. Under the play form the creation call's instant is that form's proved list **[open]**, and refused outside it.
11. **Named difference: no motion inside a frame.** With a shutter open across a frame boundary a redraw blurs between two poses and not along its path. S5's expression form moves at every step.

## 3. What crosses to the schema and to `C12` (binding)

**`C12`'s three, as `N1`'s author gave them (2026-12-16).** `N1` consumes nothing else: no new evaluator call, and the worker boundary is unchanged.

1. A node's geometry on a frame is one baked clip, selected by that frame's instant alone (integer time to pool entry), in the node's local coordinates. The selection reads no evaluated world. If a redraw's closure depends on the camera or on another node's world, that node is declared a read node instead, and `N1` then owns it on every camera frame.
2. Each pool entry is addressed by content (a key in the package), so `N1`'s sections digest and the frame key hash the selected entry's key, and frames that select equal entries are equal by key without reading bytes.
3. The entry changes only on the scene's frame grid. With a shutter, the steps inside a frame select per step instant by the same rule, and `N1` owns the node exactly on the steps where the selected key changes. Its carried steps do not run on a camera-only frame.

**How the floor meets (1).** No slot on the floor is a read node. What a closure reads, another object's position or the camera's frame included, is served in the builder or refused there, and baked as points; at render the selection reads the instant and nothing else. A closure whose value is not fixed at build has a runtime input in its reach and is refused (item 6). So contract 1's last sentence has no case on the floor: it applies to a closure S5 lifts to an expression path, which leaves the floor and takes `N1`'s rule for that path kind. **On (3):** a step selects by its own instant, `floor(clamp(t − start, 0, end − start) / F)` (the ruling of 2026-12-13 10:32Z, `docs/doperpowers/plans/2026-12-11-p1-c12-n1-frame-values.md`). Steps inside frame k's interval share frame k's entry, and a step at or past its end takes the next. That is the frozen text's "the frame's geometry holds", stated per step.

**The schema ask (main's).** A `Path2D` slot whose geometry at an instant is one of its entries or none; each entry a `PathData` resource addressed by its hash (`package.fbs:1032`); a box read counts the selected entry's points, and nothing where none is selected. *Advisory:* the Glyph's form already does this. `Choice` is a discrete property with an empty choice (`package.fbs:67`, `:855`), the evaluator resolves it per instant (`cpp/eval/src/scene_impl.h:275`, `:281`), and a traced step clip reading the bake's table can write it, as the bake's playback writes every other sample. Admitting `Choice` on a `Path2D` with alternates would need no external step. The frozen handoff's marked external `Geometry` clip would.

## 4. Price (estimates, labelled; not a run of the floor)

**Bytes.** A point is 16 bytes and a verb 1 (`resources.fbs:10–13`). The census counts cubic curves. A connected run of A curves is 1 + 3A points and 1 + A verbs, 49A + 17 bytes; A separate curves are 66A. Each entry adds about 0.1 to 0.15 kB of framing and alignment (`python/palladion/ir/container.py:17–18`), which is a quarter to a third on top for an entry of 8 curves. Curves a frame per scene are the core's (the closures runs' run 3, 377 scenes: median 50, p90 648, max 2,582). Frames are the whole set's (the most-called site's calls at 30 fps: median 773, p90 1,492, max 3,508). The rows multiply marginals of two populations, so the last is a bound no scene is known to reach.

| Scene | Curve-frames | Unshared | At 38% distinct |
|---|---|---|---|
| median × median | 38,650 | 1.9–2.6 MB | 0.7–1.0 MB |
| p90 × p90 | 966,816 | 47–64 MB | 18–24 MB |
| max × max | 9,057,656 | 444–598 MB | 169–227 MB |

The 38% is distinct outputs per shown instance-frame on the core. It is not a measured byte-sharing ratio, and entries shared per member can do better or worse. The census ran at 30 fps; of the 1,549 scenes 40% are written for 15 fps, 40% for 30 and 20% for 60 (V10's `own-fps.md`), so a scene's row scales by 0.5, 1 or 2: the bound at 60 fps is 0.9–1.2 GB unshared, 28% of the resource frame's cap. **One frame's new geometry is far from any cap:** the largest per-scene figure, 2,582 curves a frame, is 127–170 kB, and 64 MiB is 1.0 to 1.4 million curves. Selection and style samples are 8 bytes a value a frame, small beside the geometry.

**Build time.** Calls per scene, sites times the most-called site's frames (an upper bound): about 2,300 at the median, 11,900 at p90 and 94,700 at the maximum; the core's run made 1,305,655 calls in 377 scenes, a mean of 3,463. The bake's call costs 451 µs warm, measured with a one-rotate body (`docs/doperpowers/plans/2026-12-14-p1-c3-v5-bake-speed.md`, condition 5). Constructing the output, the port and the entry's hash are not measured: an estimate of 0.3 to 1 ms more, from that page's 217 µs for three verbs on a square. At 0.75 to 1.45 ms a call: 1.7–3.4 s, 9–17 s and 71–137 s at 30 fps, doubled at 60. CE makes a plain updater call in 30 to 80 µs. **Strings:** one typeset node per distinct string (per closure median 2, p90 232, max 1,314 on the core); the following number (the stage page's S3) takes the numeric ones off the floor.

**A fingerprint run** over the longest scenes would replace the bound with a measurement. It is worth queueing only if main would act on the answer (single-precision points, a size budget) before the schema step, or once a translated scene's package passes about 100 MB. The first slice measures bytes and the per-call cost on its own scenes, and replaces both estimates.

## 5. Heads and authors (each main's to confirm or reassign)

| Head | What | Author |
|---|---|---|
| The schema step | section 3's ask and its version | main |
| The frame description | consuming contracts 1 to 3; `D5`'s stepped class; the sample index tested at every shutter instant | `C12`. The ruling of 2026-12-13 had `C3` write the carry under `N1`'s author's review: main to say which stands |
| The evaluator's selection | `cpp/eval`: selection at an instant, box reads over a selection, validation (formerly `V1`'s geometry clip) | `V5`'s successor lane, when the build starts |
| The builder | the port of `become`, geometry in the samples, the creation call, item 7's lift, section 2's refusals | `V5`'s successor lane |
| The SDK surface and compat | the two rows stop raising; the handle a redraw returns and its slots on the scene lists, owners and presence; the compile's emission | `V3`: the table names `V3` on both rows, and the handle is a kernel handle; `V11` for the diagnostics' text |
| Acceptance | a CE row for each admitted line of section 2, the mirror with section 2's refusals | `V10` |

The floor reaches a redraw under a play only after the hold lift, and a closure that reads an animated value only after M1b.

## 6. S5, the later speed lift

A recognised shape written as expressions takes its closures off the floor: no Python per frame, no package growth, keys that cache, exact values inside a frame. It is not an alternative to the floor, because it builds a different set. On the core (a shape match, `docs/doperpowers/ledgers/2026-12-15-p1-c3-v10-visibility/redraw/README.md`): 277 [370] of 649 [838] sites are traceable; every site is in 50 [67] of the 206 [274] scenes whose first refusal is the class, some site needs the bake in 129 [169], and 26 [36] hold a site it cannot place. The commonest traceable shapes are `Dot` 48, `Rectangle` 37, `MathTex` 24, `Line` 24 and `axes.plot` 14. The whole-set split is **[open]**. Under contract 1 an expression path is `N1`'s read node where its rule says so.

## 7. Read

What the adversarial read should attack:
- **Item 3.** Is the port of `become` the right thing to bake, and are its four consequences complete? What else does `align_data` do (`null_point_align`, `mobject.py:2958–2972`) that a slot keyed by position gets wrong?
- **Item 5.** Does "frozen, then jump" hold for the two fades from the source lines and the count, before their row exists? A play's step reaches only the members its copies have: what shows on the others? What survives the first call after a play, and through a static wait that follows it?
- **Item 2.** Which instant the creation call is made at under each script form, and what a script that lays other objects out against a new redraw loses.
- **Section 3.** Whether any closure admitted by section 2 gives an output not fixed at build. Whether a selection on a discrete property meets contract 3 at every shutter instant.
- **Section 4.** The product of marginals; the entry overhead; node counts for text; whether anything else rides a message frame.
- **Section 1, item 1.** If the stage's session is still to be built, which of this page changes.
- The rungs against section 2's refusals: how far below rung 1′ the first cut lands.

## Open

- The mirror with section 2's refusals applied (the floor's first cut); `become` inside against outside an updater; the whole-set split for S5; a per-frame row for `FadeIn` and `FadeOut` over a redraw (`V10`).
- Anchors and the distinct share on the whole set, and their joint distribution with frames: taken only if section 4's condition is met.
- The per-call cost of a redraw call and the typeset cost per distinct string: measured on the first slice.
- The play form's proved list for the creation call's instant (`V3`).
- Whether the stage's session is still planned, and who writes the frame description's carry (main).
