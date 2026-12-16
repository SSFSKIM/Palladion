# V5: the bake's per-call speed: the path to Manim's per-call cost

Plan page for the stepped bake's speed, linked from M1's page, section 8. It prices each step that could bring `bake.record`'s cost per author updater call down to Manim's own. It binds what each step must keep of section 4.1. It says which step is cleared to build next and what must be measured before the larger steps are sized. It is a design note: it carries no code and no landing.

**Status.** Revised 2026-12-14 after its architectural read (reader `a0565069dbc776b0b`, needs attention: 2 critical, 5 important). C3 took all seven findings.

**Where the figures come from.**
- They were measured locally on macOS, untimed, through `tools/env` with the one-minute load below 30, one process at a time, at #330's head `bebba4d43`.
- An *ablation* switches a mechanism off in the running process. It prices what that mechanism costs. It is not a build of any step, and it does not show that the step keeps what it must keep.

**Retirement.** The read remarked that this note "cannot justify retiring the tracer". That no longer applies: main made head 1's retirement independent of the bake's cost (M1's page, section 8, point 3, `d2d65dc5e`). The bake's speed is its own item.

## Summary

- **The bar.** The pinned Manim release makes the same updater calls at 30–80 µs each (V10, table below).
- **Today.** The bake costs 2.0 ms a call on spin20_10s_60, 25 to 65 times the bar.
- **The generator watch's CALL events are the largest single cost.**
  - The ablation with CALL events off and the latch kept costs 0.56–0.62 ms a call.
  - A warm call meets 2,643 CALL events (counted by the read).
  - cProfile does see this cost: it lands in the calling functions' own time. So stage 1's shares spread it across the SDK's verbs rather than leaving it out.
  - W was tried and withdrawn, and (d) replaces the watch by main's ruling (below). A real W (below) is not the ablation. The read measured an SDK-site `DISABLE` prototype at 535–562 µs a call, against 387–503 µs for CALL-off in the same three-pair probe. W's real saving is about 1.45 ms a call, roughly 70%; the read's probe puts it a little under the ablation.
- **Nothing in this note is shown to reach the bar.**
  - W, B and A together reach about 0.43 ms in ablation, 5 to 14 times the bar.
  - Only E's arithmetic is under the bar: 1.8 µs a call in a float model. That model fails parity, as a finding below records.
  - Per-frame costs that E does not remove were also measured by the read: the frame-end scan at 77–95 µs per frame on 500 squares, and the carry at 22–24 µs per call for 20 sheen records (126–133 µs for 100). They can exceed the bar by themselves.
  - Whether the full stack reaches the bar is unknown until the vertical slice below is measured.

## Manim's cost on the same scenes (V10, the pinned release, untimed)

| Scene | µs per updater call (two runs) |
|---|---|
| spin_10s_60 | 47.7 / 55.0 |
| spin_60s_60 | 46.5 / 55.3 |
| spin20_10s_60 | 40.0 / 43.9 |
| compile_heavy | 46.8 / 78.8 |
| form_rotate_about | 32.2 / 39.0 |
| form_scale_breathe | 29.4 / 30.4 |
| form_spin_under_play | 50.8 / 59.5 |

## Ablations on spin20_10s_60

20 squares, each running `shift` then `rotate` every frame: 601 frames, 12,020 author calls. Each figure is `record`'s wall time divided by its calls, so per-frame costs are folded in. That split is the vertical slice's job.

| Variant | Per call | What it is |
|---|---|---|
| Today, `bebba4d43` | 2.00–2.04 ms | measured. Host row 1 at `5df275f71`: 1.67 ms |
| `_watching` armed once around the whole loop | 2.73 ms, worse | ablation: the CALL callback then also fires on the loop's own code |
| CALL events off, latch kept | 0.56–0.62 ms | ablation, an upper bound on W's saving. Samples equal the baseline's, track for track |
| the same, plus `ConcreteReads.box` memoised per call | 0.46–0.47 ms | ablation of call-local B. Samples equal. The box is computed 7 times a call today, though the class documents a per-call memo |
| the same, with the guards, read hooks and watch all off | 0.42–0.44 ms | ablation, **latch removed**: it prices the per-call arming and is no build of A |
| 480 more static squares (scene of 500), CALL off plus memo | 0.49–0.50 ms | ablation: about 30 µs a call more, from the end-of-call scans |
| the SDK's verbs on a square's base, outside any call | 217 µs a step (rotate 144, shift 74, `get_center` 51) | measured: the floor of any concrete mode that reuses today's verb code |
| a plain-float model of the step with its write record | 1.8 µs | measured; **fails parity** (finding 4) |
| W (per-site switch-off) | about 1.0 ms a call at `8632a7981` | measured; withdrawn as unsound. Switching a site off is sound only for a binding nothing can reconfigure, and library configuration APIs reconfigure modules, singletons and MROs (three reads) |
| **B alone**, call-local (`b6345b957`, branch `c3/v5-bake-speed`; the watch as at `bebba4d43`) | 1.66–1.69 ms warm, 1.68–1.75 ms cold | measured, interleaved three pairs against `bebba4d43` (2.12–2.20 ms warm, 2.13–2.18 ms cold), load 15–24. Cold is the process's first `record`, warm its second. The first pair's B warm read 2.05 ms and is left out as disturbed. One `Builder.call` of the step: 1.33–1.39 ms warm median, against 1.72–1.73 ms. Samples equal, track for track |
| **W′**, the inverse watch (scratch on `8632a7981`, not built): PY_START and PY_RETURN on three code objects, latch kept, no CALL event | 0.50–0.53 ms warm and cold | measured, interleaved three rounds on the same tree against W (0.91–0.96 ms) and CALL off (0.49–0.56 ms). Samples equal. No event fires on spin20, so it prices at the CALL-off floor |
| CALL off on call-local B alone (`b6345b957`), latch kept | 0.47–0.52 ms | ablation, two rounds against B alone (1.61–1.62 ms). It is the floor of both W′ forms: neither arms a CALL event, and neither adds an event a draw-free call meets |

With the watch off, the profile of the 0.46 ms divides `Builder.call` like this:
- the author's step through the SDK verbs: 41%, of which the pivot's box is 19%;
- evaluating the lowered changes: 26%;
- the lowering: 15%;
- the context: 16%.

Per author call, the symbolic algebra runs `fold` 188 times on numbers and makes 13 `Expr`s.

## The steps, and what each must keep

**B, call-local: cleared to build.** `ConcreteReads.box` is memoised by `(node, anchors, frame)` within one call's `ConcreteReads`.
- **`[binding]` B stays call-local.** No box, world or property cache outlives the call whose source it read. *Why:* `ConcreteReads`' caches assume a source that does not change while the call runs. Across calls in one frame a leader moves before its followers read it, and an external step makes two callouts per frame. A cache held longer would hand a follower the leader's previous state (read finding 3).
- B's per-frame form, a world and box cache shared across calls, is dropped.

**W: scope the generator watch. Tried and withdrawn (about 1.0 ms a call at `8632a7981`; three reads found library configuration APIs that rebind a switched-off callee).** Today `_watching` arms global CALL events around every call, and the callback's per-event cost is what dominates.
- **`[binding]` W must not stop watching a call site whose callee varies.** A dispatch site that an author's object reaches — `Builder.run_do`'s call of a `Do`'s callable, an SDK verb calling an author's function, `functools.partial` included — stays watched. Alternatively the `Do` payload is validated, or the negative check moves to a native callback. *Why:* with an SDK site disabled after a first `Do(lambda: None)`, a later ordinary `Do(random.seed)` runs and reseeds the build from the operating system's entropy, where today it is refused with `BAKE_UNSEEDED_GENERATOR` (read finding 1). That is a silent loss of determinism in an ordinary scene.
- **`[binding]` W keeps the latch exactly** (EXCEPTION_HANDLED, the audited symbolic catches by code identity). *Why:* section 4.1 binds it, and the ablations that removed it priced nothing W may do.
- **`[binding]` W ships only with a warm-site determinism differential.** Every generator construction and seeding the current watch refuses must still be refused once the call sites are warm (after a first call has disabled what W disables). That includes `Do` payloads, partials and author functions an SDK verb calls. *Why:* a disabled site's miss only appears on its second use, so a cold test cannot show it.
- **What the prototype must report:** per-call cost cold and warm, interleaved against today and against the CALL-off ablation, with callback counts per call.

**W′: the inverse watch, priced, not built. Main ruled form (d), below.**

**Why the inverse.** W was withdrawn as unsound. It decided per call site that a callee was fixed, and every read found a way an ordinary library reconfigures one: a `Do`'s dispatch, a receiver that differs between calls, an instance attribute over its class's method, a singleton's setter, a backend setter, and a mixin's order. W′ switches no call site off. It acts where entropy is actually drawn, however that point was reached. Two forms are priced. Choosing between them is a policy question for main.

*The entropy paths both forms rest on (CPython 3.12.13, numpy 2.5.5, probed):*
- **The `random` module.**
  - `random.seed()`, `Random()` and `Random(None)` run the Python function `Random.seed` with `a` None, and its C base then reads the operating system.
  - `SystemRandom`'s `getrandbits`, `random` and `randbytes` read `random._urandom`, a module global looked up at each call.
- **numpy.** Every entropy draw goes through `secrets.randbits`, that is `secrets`' module-level `SystemRandom`'s `getrandbits`. This covers `default_rng()`, `RandomState()`, `np.random.seed()`, a `RandomState`'s `seed()`, `SeedSequence()`, and the bit generators made with no seed. numpy keeps it as a module global, `numpy.random.bit_generator.randbits`, bound to `secrets`' instance at import. That method still reads `random._urandom` at each call. No numpy path tested reads the operating system any other way.
- **What numpy keeps after a draw.** A generator made from entropy keeps the entropy's `SeedSequence`. `RandomState(7)` and `Philox(key=7)` draw entropy first and then drop that `SeedSequence` once the seed or key sets the state (`seed_seq` is `None`).

**Form (b″): refuse entropy that reaches the step.**
- **Python level:** PY_START on `random.Random.seed` (refused when `a` is None) and on `random.SystemRandom.seed` (refused).
- **numpy:**
  - PY_RETURN on `random.SystemRandom.getrandbits` hands over the drawn int.
  - INSTRUCTION is then armed on the code of the nearest Python frame below the draw.
  - At that frame's next instruction (the constructor has returned), the draw is refused if anything still holds the int, or if the global numpy generator's state changed since the draw. The second test catches an in-place legacy reseed (`np.random.seed()`), which keeps no `SeedSequence`.
  - It cannot read every live bit generator's state, because reading the state of one still being made crashes the process.
- **The latch:** unchanged (EXCEPTION_HANDLED).
- **Tools:** the events are registered on the call's own tool id, taken and freed per call, as at `bebba4d43`.
- **Verdicts.**
  - **Builds, as today:** `Random(7)`, `random.seed(7)`, `default_rng(7)`, `RandomState(7)`, `np.random.seed(7)`, `SeedSequence(7)`, every bit generator with a seed, `Philox(key=7)`, `Generator(PCG64(7))`, `RandomState(MT19937(7))`, `default_rng(SeedSequence(7))`, `RandomState(7).seed(8)`, and the partial forms.
  - **Refused, as today:** every unseeded form, including a temporary `default_rng().random()` and `SeedSequence().generate_state(4)`.
  - **Changed from today:** spread seeds are judged by value, so `default_rng(**{"seed": 7})` builds. `secrets.randbits(...)` kept in a step is refused.
- **C3's ruling, 2026-12-14:** a step that keeps OS entropy builds a different package on every run, so it does not build right. It is refused under `BAKE_UNSEEDED_GENERATOR`.
- **Misses, all shared with today's watch:**
  - a private `RandomState`'s `seed()` with no seed;
  - entropy that does not go through `SystemRandom`;
  - a `Random` subclass whose `seed` skips `Random.seed`;
  - a C library that draws through `secrets` and drops everything inside one C call (no numpy path does).
- **Cost:** nothing on a call with no draw. Each draw adds about 25–40 µs (median per `Do`, against today).
- **Before it is built:** a probe test pinning the CPython and numpy behaviour above, the probe table as tests, and a high review.

**Form (d): deterministic entropy, which serves draws instead of refusing them.** While a baked call runs (or the whole builder run), every OS-entropy draw the build can reach is served from a stream keyed by the scene's seed and the call's identity. The mechanism, probed:
- **Three patches** (each passes through to the real source outside a call, by a thread-local key):
  - `random._urandom` → the stream. This reaches `SystemRandom`, so also `secrets` and all numpy entropy.
  - `os.urandom`, as a module attribute → the stream. This reaches `uuid.uuid4` and any `os.urandom(...)` looked up at the call.
  - `random.Random.seed`'s code, swapped in place. Every reference runs it, bound or captured (`from random import seed` included), and a seed of None takes the stream. This reaches `random.seed()`, `Random()`, `Random(None)` and `tempfile`'s names.
- **Reach**, two fresh processes compared:

  | Form | Same across runs under (d) |
  |---|---|
  | `random.seed()`, captured `seed`, `Random()`, `Random(None)`, `SystemRandom()` | yes |
  | `secrets.randbits`, `os.urandom` | yes |
  | `token_hex`, `uuid4`, `tempfile` names | yes in the probe; left to the system as built (condition 3) |
  | `default_rng()`, `RandomState()`, `np.random.seed()`, `SeedSequence()`, `PCG64()`, `Philox()`, `MT19937()` | yes |
  | `from os import urandom` captured before the patch | **no** |
  | `hash()` of a str | **no** |

- **Gaps:**
  - **`os.urandom` captured before the patch.** It is a C builtin the patch cannot reach, and no audit event marks a call to it.
  - **String hashing,** which varies with `PYTHONHASHSEED`. It is fixed at process start and changes only iteration order; the SDK already orders the places it found (`tex/matching.py`, `morph/matching.py`).
  - **Third-party C entropy** (a library seeding itself from the operating system in C).
  - **A seed taken from the clock** (`default_rng(int(time.time()))`). This is seeded, so neither form sees it.
- **Semantics.**
  - An author's `default_rng()` becomes the same on every run of the scene.
  - Within one call, the stream advances per draw.
  - The key must hold the call's identity: scene seed, frame, the updater's place (or the `Do`'s), the callout under Y, and the draw's ordinal in the call. Then a draw added in one call shifts no other call's values, and two calls of `default_rng()` in different frames differ.
  - `bake.seed_generators` already does this for the global generators from the scene's key, though no builder run calls it yet; the runner of stage 2 will.
  - Covering the whole builder run would also make a script's top-level unseeded draws reproducible, in traced scenes too.
- **Cost:** about 0.17 µs a call to set and clear the key. A draw costs no more than reading the operating system: `secrets.randbits(128)` 0.9 µs against 1.2 µs, `default_rng()` 7.8 µs against 8.2 µs, `Random()` 7.6 µs against 17.4 µs. No monitoring event is armed for it.
- **What it removes:** the generator watch entirely (its CALL event, `BAKE_UNSEEDED_GENERATOR`, and every refusal and remedy above). The latch stays, as its own EXCEPTION_HANDLED event.

**(b″) against (d).**
- **What each misses.** (d) misses only a captured `os.urandom`, which (b″) misses too. Wherever (b″) refuses, (d) serves a repeatable value instead.
- **What each costs.** Both run at the CALL-off floor on a call with no draw. Per draw, (b″) adds tens of µs; (d) adds nothing.
- **Which subsumes the other.** (d) subsumes (b″) as a mechanism. What (d) changes is meaning: an author's unseeded draw becomes a fixed value per scene rather than a refusal. Manim draws a different value on every render, so neither form is Manim's. Adopting (d) is main's call. If it is not adopted, (b″) is the row.

**Ruled (main, 2026-12-14): (d).** In main's words: "Inside a baked call, OS entropy is served from the stream keyed by scene seed, frame, call place, callout and draw ordinal. The generator watch and BAKE_UNSEEDED_GENERATOR go." Main ruled it without the owner. It extends a policy the project already has (the bootstrap seeds the global generators from the scene key), under the binding rule that a build is reproducible. It turns refusals into builds without moving any frame that builds today. An author who wants variation seeds explicitly.
- **The semantics it replaces:** an unseeded generator constructed or seeded in a baked call was refused by name (`BAKE_UNSEEDED_GENERATOR`). Under (b″), C3's ruling above would also have refused `secrets.randbits` kept in a step. Under (d), both build, with a value fixed per scene and call.
- **`[binding]` Conditions for (d)'s row** (its own row, after B, reviewed at high):
  1. *Scope and restoration.* The patches are in force only inside a baked call. They are restored in a `finally` on every exit, exceptions included. A test shows the module globals are identical after a call that raised.
  2. *The stream's key is pinned by a test,* so it cannot drift silently. The same scene, frame, place and ordinal give the same bytes, and a change of any one component gives different bytes.
  3. *Identity values are not quantities.* tempfile names and uuid4 drawn from a deterministic stream collide across two concurrent builds of the same scene, for example two agents building one scene in one temp directory. Either leave tempfile's name source out of the stream (a name moves no frame), or show the collision cannot happen. The review decides which, and the row says which it chose and why.
  4. *The gaps are named in this page and in the refusal docs:* an `os.urandom` captured with `from os import` before the patch, a C library's own OS seeding, and clock seeds. None is caught today either, so they ship as known limits. Clock seeds get one line telling authors to seed from the scene, not the clock.
  5. *The per-call figure after (d) is measured as a real implementation in a quiet window,* not projected.
- `bake.seed_generators` has no production caller until the stage-2 runner lands, and that row names its caller.
- **The key's scene part: the lock directory's path relative to the project root (the nearest `.git` or `.pld-sync-commit`), ruled by main 2026-12-14, replacing `_stem(scene)`, which keyed every timeline.Scene as 'scene:Scene', and the stem, which keyed every examples/<dir>/scene.py as 'scene'.** `seed=` still injects it, and it is the string the stage-2 runner hands `seed_generators`. *Why:* the high read found that timeline.Scene has no `name` and production scenes construct `Scene(...)`, so `_stem` gave every real scene one stream; the stem alone would still give every example one. `[binding]` Whatever distinguishes two scenes' lock directories distinguishes their streams, and nothing less. `.pld-sync-commit` is named at its one use: synced checkouts on the gate hosts have no `.git`, and if `tools/on` writes a different marker, that line moves with it.
  - *Named gaps* (main, 2026-12-14 and 2026-12-15):
    1. two scenes constructed in one script share its lock directory, so they draw one stream at the same frame and place;
    2. moving or renaming a scene's directory moves its stream, so a moved scene's draws change;
    3. outside any project the key is the lock directory's own directory name and its name, so two scripts with one directory name and file name in different places share a stream;
    4. a set `lock_dir` written with `..` through a symbolic link: the key collapses the `..` as written while the lock reader follows the link, so the scene can share a stream with another lock directory's.

**(d) as built,** landed as #423 in the thirty-first landing (main `b60c79f4b`): `python/palladion/animation/entropy.py`, its `bake.py` changes, and the tests below.
- **The key.** `(scene, frame part, place, occurrence, callout)`, plus the draw's ordinal within the call.
  - *frame part*: for a run's call, its frame less the run's first frame. Both are whole frames the solve placed on the frame grid (`timeline/solve.py`, `Compiler.solved_frame`), so the bake does no rounding of its own. A `Do` has none, because its place names it. The stream is SHAKE-256 over the parts as UTF-8, separated by 0x1F, with the ordinal as 8 little-endian bytes.
  - *scene* is `bake.scene_seed`: `"scene:"` plus the scene's lock directory (a relative one anchored under the working directory, as the scene's lock reader anchors it, or as a narration fixed it), as a POSIX path relative to the checkout that holds it. The checkout's root is the nearest directory above with a `.git` (a directory, or a worktree's file) or a host sync's `.pld-sync-commit`. With neither, the key is the lock directory's own directory name and its name. It is never absolute, so a scene draws the same in every checkout and on every host. This is also the string the stage-2 runner hands `seed_generators`, as main ruled it above. It is coarser than the lock directory's absolute path in two cases: scenes at the same relative path in two checkouts share a stream, and so, outside any checkout, do two scripts with one directory name and file name. The absolute path would close both, but it would also make a scene's draws differ by checkout and by host.
  - *place* is either a run's or a `Do`'s:
    - a run's is its handle, the run's position among that handle's own runs, its calls' updater keys and their side. The handle is named by its node's key where the author gave one (`key:<key>#<n>`, with n counting earlier nodes that share the key), else by its node's index. The run's slot in the schedule is not used: an updater added to another handle moves it, and would move this handle's draws.
    - a `Do`'s is its callable's qualified name and its position among the `Do`s with that name. For a partial, the name is the innermost function's; for a callable instance, its class's. No repr reaches the key, because a repr holds a process address.
    - a call an item makes at the instant (`AddUpdater(..., call_updater=True)`, `ResumeUpdating`) has the side `"body"` alone. The item's root child index still orders such calls, but it is not part of the key. Its place on the timeline is not used, because a play or a wait inserted before it would move it.
  - *occurrence* counts the calls at that place earlier in the frame. A non-static wait's first frame calls a handle twice on one side, and the occurrence keeps those two calls' draws apart.
  - *callout* is 0 until a frame makes more than one (Y).
- **Patches.** Four, each in force only while some thread has a call open: `random._urandom`, `os.urandom`, `os.getrandom` (where the system has it), and `Random.seed`'s code. They are counted under a lock across threads, with the key kept per thread. On every exit they are given back exactly what they replaced. A thread with no call open passes through to what was there.
- **Stability contract** (stated in `entropy.py`; every later change to the key is judged against it):
  - *Stable under:* adding or removing updaters on other objects, and inserting or removing plays and waits. This holds in full on `frame_clock="exact"`. On `frame_clock="manim"` it holds except for the boundary passes' draws (limit below). The cost: a run lengthened or shortened at its start, or by an item inserted inside its span, shifts its own draws after that point.
  - *Moves under:*
    - inserting an object earlier in the tree when handles have no node key. Remedy: set a node key;
    - inserting earlier a `Do` whose callable has the same qualified name. Lambdas share one, so name the `Do`'s function to keep its draws apart;
    - moving or renaming the scene's script or its directory.
  - *Always:* the same scene source, at the same checkout-relative place, draws the same bytes on every host.
- **Condition 1.** Tests show the patched globals are the same objects after a call that raised and after a refused `Do`. A wrapper installed after import is neither bypassed nor removed. Two threads with calls open at once each draw their own key's values. That last test runs in a subprocess with a 180 s timeout the parent enforces.
- **Condition 2.** Tests pin the exact bytes for one key and show that each of its five parts changes them. A test also pins the keys the loop itself composes when it records a scene with one run and one `Do`.
- **Condition 3, the choice: identity values stay the system's.** `uuid.uuid4()`, `secrets.token_*` and `tempfile`'s names are recognised by their code within four frames of the draw, and are drawn from the operating system, inside a call too. *Why:* a name moves no frame, and names drawn from the stream would collide when two builds of one scene run at once (two agents, one temp directory). A test shows they differ draw to draw inside a call.
- **Condition 4, the named limits** (in `entropy.py`'s doc; none was caught before either):
  - an `os.urandom` captured before the call (`from os import urandom` at import);
  - a C library that seeds itself from the operating system;
  - a seed taken from the clock (`default_rng(int(time.time()))`). It is a seed, so it is used as given. *Seed from the scene instead: a fixed number, or one derived from the frame.*
  - `_random.Random()` made directly, and a `Random` subclass whose `seed` never reaches `Random.seed`;
  - a thread the step starts, which has no call open;
  - outside a checkout, two scripts with one directory name and file name in different places share a stream;
  - scenes that share a lock directory share a stream. Every scene one script constructs has that script's, so two of them whose steps draw alike draw the same values;
  - moving or renaming a scene's script or its directory moves its stream, so a moved scene's draws change, as a seed keyed by the scene does;
  - on Manim's frame clock, the boundary passes: on a non-static wait's first frame and at a play's end, a handle updating alone has its adjacent passes' calls (both at dt 0) made as one call. An updater added on another object interleaves them, so the handle's draws on those frames can move. Keeping each pass's call apart would change the grouping that a call's binding holds;
  - a set `lock_dir` written with `..` through a symbolic link: the key collapses the `..` as written, while the lock reader follows the link, so the scene can share a stream with another lock directory's;
  - handles without a node key are keyed by their node's index, which moves when an object is inserted earlier in the tree. Remedy: set a node key;
  - adding, removing or reordering updaters on the same handle can move that handle's draws: its runs are keyed by their order among the handle's runs, so an updater attached and removed before a later run moves that run's draws, and an updater appended to a running group changes the group's key;
  - numpy's legacy `seed()` with no seed takes its key from the stream but keeps the generator's position. A draw after it also follows the module generator's earlier draws, which number the same on every run of the script.
- **Condition 5.** Measured as a real implementation: on palladion-cpu, timed (spin20_10s_60, 12,020 author calls, 5 interleaved rounds), (d) costs 451 µs per warm call against 1,499 with B alone and 1,940 on main before B, 4.30x below main, with the same samples on all three. The harness (`matrix.sh`, which times each tree's `measure_w.py` over the scene `spin20_10s_60.py` in interleaved rounds under `tools/measure`) and the run's log are in `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-m1-runs/window-2026-12-15/`. Pinned Manim's own cost on the same class of scenes is 30 to 80 µs a call (`window-2026-12-14/manim-percall/`), so (d) is still about 6 to 15 times the release's cost; the rest of the sequence below is for that gap.
- **`bake.seed_generators`.** (d) does not need it for the draws it serves. Draws from the module generators with no reseed (`random.random()`) still depend on it, as before.
- **What changed.** `BAKE_UNSEEDED_GENERATOR` is gone from `c3.toml`. `BAKE_MAKES_MOBJECT` now names a reorder of a group's members, and its fix names a remedy that builds: a hidden copy, drawn in front of the other members, that the step shows. A test pins that text against the remedy built. Every test that expected the refusal now asserts that the scene builds and draws the same each build. The watch's warm-site and library-configuration cases now run in two fresh processes (`entropy_cases.py`).

**A: arm the guards and read hooks once per frame or loop. Waits.**
- **`[binding]` A hoists only plumbing that is inactive between calls and resolves the call's context per invocation.** It never hoists the concrete reads or anything that holds a call's values. *Why:* read finding 3. A hoisted `running.concrete` would serve a later call the earlier call's memoised reads.
- **`[binding]` The grouping that reduces a frame's calls to `(fn, dt)` keeps each call's key, phase, copy and order.** *Why:* Y's seam binds the per-call read and write facts, and A and D both regroup calls.
- A is built only once context isolation is written out per hook.

**D: batch per frame. Waits for the priced vertical slice.** One armed environment per frame, with a journal per call (section 4.1 binds one context per handle call).
- **`[binding]` D detects or restores per visit, before the next author call.** That covers exception exits and edits through an alias. *Why:* a scan only at the frame's end can lose a forbidden edit, not just its attribution: a VDict entry deleted in one visit and restored in a later one leaves nothing at the end, and an exception mid-frame skips `settle` (read finding 2). Section 4.1 forbids both losses.
- **`[binding]` A dirty-object journal that replaces the per-visit scan must cover in-place mutation of the containers it watches,** not only attribute assignment. *Why:* same finding. `_Watch` compares containers' contents today for exactly this.
- The recursive-resume over-refusal (`bake.py:1998–2006`) is cleared if each visit keeps its own journal inside the frame's environment.
- The layout over-refusal (`callform.py:309–314`) is untouched.

**E: a concrete-value step mode. Waits for the priced slice and a parity ruling.** In a call, a journalled verb takes a numeric fast path. It records its write and read facts at the verb, and a verb with no fast path falls back to today's journal.
- **`[binding]` E's samples equal today's bit for bit, unless main rules otherwise.** No relaxed numeric parity is relied on before that ruling. C3 takes the question to main once the slice exists. *Why:* the 1.8 µs model already differs after one drift (0.07395061873168576 against `Builder.call`'s 0.07395061873168807). `scene.cpp` composes the properties a call wrote. It does not implement the Python write algebra (`lowering.py`), so following its order is not enough (read finding 4).
- **`[binding]` One ordered operation record feeds either path mid-call.** *Why:* a call mixing fast and fallback verbs must read back what both wrote, in order. The slice compares intermediate reads and the branches taken.
- **`[binding]` E keeps refusal precedence and the deferred miss.** The held and live-object target checks still come before the written values and `check_unserved`. A read the source cannot serve stays a deferred miss on the fallback, not an immediate failure. Absolute setters and skipped operands do not query the source. The node guard and the latch run on both paths. *Why:* refusing at the read reorders which refusal a scene meets. The stage report recorded that regression when the order was reversed (read finding 7).
- **`[binding]` Each verb family lands only after comparing accepted scenes and named refusals against the fallback** over the bake tests and the workload. *Why:* the same finding. A fast path that accepts or refuses differently is a behaviour change, not a speed-up.
- **C is subsumed by E and is not built.** A numeric journal beside the symbolic one keeps about 41% of the call in symbolic verb work. A concrete mode of today's verbs has the 217 µs floor above.

## Vertical-slice measurement plan (not run; nothing here touches a host)

**What it decides.** Whether D and E, with their binding lines kept, reach Manim's per-call cost. It prices one parity-capable slice: shift, rotate and the box read, mixed in one call, through the guards, the evidence and the fallback.

**Where.** One host, palladion-cpu, in a quiet window C3 or main books, under `tools/measure`. Manim's figures come from the same host in the same window.

**Workloads.** Each runs in both Manim and Palladion. The existing scenes are under `perf/workloads/updater_bake/scenes/`; the others are to be added.

| Workload | What it stresses | Status |
|---|---|---|
| spin20_10s_60 | dense: 20 updaters a frame, small scene | exists |
| compile_heavy | sparse: 200 still circles, 1 updater | exists |
| spin20 with 480 still squares | sparse and large: the frame-end and carry scans | to add |
| one leader, 50 followers reading its box | a shared leader | to add |
| a group of 20, whose updater moves members | groups | to add |
| form_rotate_about, form_scale_breathe, form_spin_under_play | mixed verbs | exist |
| 20 and 100 objects with sheen records | the carry | to add |
| text with an updater | text, timed separately | to add |

**What is timed.**
- Per call: the context, the step, the evidence and the write, from entry to return.
- Per frame, apart: the scans, `settle` and the carry.
- Both cold (the first frame) and warm (from the second on), with the CALL callback count per call.
- Today's code and the slice, interleaved, the same number of runs each.

**The comparison.**
- The bake's warm per-call cost, plus its per-frame cost divided by that workload's calls per frame, against Manim's per-call cost on the same workload.
- Each component reported apart, so a miss names its cause.
- Parity: the slice's samples against today's, bit for bit, and its refusals against today's on the bake tests.

## Sequence

1. **Call-local B alone** (`c3/v5-bake-speed`), after #330. W was withdrawn (see the ablation table).
2. **(d), deterministic entropy,** by main's ruling and its conditions above; landed as #423 (as built, above). The generator watch and `BAKE_UNSEEDED_GENERATOR` are gone.
3. **A,** once context isolation is written out.
4. **The vertical slice,** measured as planned above.
5. **D and E,** sized from the slice. E also needs main's ruling on numeric parity before anything relies on a relaxed form.
