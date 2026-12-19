# The play's lifecycle as one model

> **Historical plan, superseded 2026-12-20.** Use the [native C3 contract](2026-12-05-p1-c3-authoring-math-charts.md#native-contract) for dispatch and acceptance. Keep measurements and regression fixtures; this plan no longer requires translation or CE execution.

Design page for `AD18` of `docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md`. Written by C3. Lanes: `V3` (the run and the lowering, `python/palladion/timeline/`), `V5` (what each class declares, and the schedule, `python/palladion/animation/`, `morph/`), `V1` (engine questions; the frame clock's part 1, whose refusals this page retires), `V10` (records and goldens). The Phase 1 coordinator opened it on 2026-12-12 with seven points this page answers by number (section 7).

**Status.** Design, 2026-12-12, revised the same day after its one architectural read (verdict: needs attention, nine findings; section 12 says where each is answered). Nothing is built. **Taken in design by the Phase 1 coordinator on 2026-12-12, as the page stood at 79c1a2793, with two conditions on measurement (section 9).** Section 10 was ruled by the owner on 2026-12-12: choice A. No build starts before the solve route is on trunk. No build starts before `V3`'s solve head is on trunk (`docs/doperpowers/plans/2026-12-12-p1-c3-v3-solve-orders.md`), because the model takes every time from it.

## 1. What this is for

A translated scene has to draw what the pinned Manim CE 0.20.1 drew, and a scene that cannot be drawn that way has to be refused at the author's line. Both depend on one thing the compile does not hold today: the order in which a play's animations, clean-ups and updaters read and write a value inside one frame.

Three parts of the compile each hold a piece of that order, and none holds all of it:

- **The scene-list model** (`timeline/scenelist.py`, `listpresence.py`; `AD14`, `AD17`) ports the parts of the release that decide `Scene.mobjects`. It runs plays in order and holds lists, not values.
- **The emission** (`timeline/compile.py`) writes clips over intervals and orders values by rules read off the timeline's tree: who writes a key last, what a remover restores and when, what is frozen while an animation plays.
- **The build** (`cpp/eval/src/tracks.cpp`) picks the predecessor of a clip that starts from the current value, by solved time.

`V5`'s updater emitter adds a fourth piece, the order of updater calls in a frame, encoded by hand (`updaters._composed`, `_credit`, `_parted`, the `beside` seam), and the Python stepped bake needs the same order as its schedule.

The rules have failed where the pieces meet, each time on a part of the release's lifecycle the rule did not model:

- **A remover inside a `Succession`** is drawn whole again from its own end until the play's clean-up. Three designs for it went through five reads and were shelved (`docs/doperpowers/ledgers/2026-12-12-p1-c3-v1-remover-runs/`, `final-read-repros.md`). 14 plays in 2 of the owner's scenes draw wrong on trunk and 2 are refused (a run of each play rebuilt by hand with plain shapes); 16 plays in 4 scenes have the shape (a shape match over `V10`'s record).
- **Two animations of one play that write one object.** An admission rule for the frame clock was judged unsound by two architectural reads, sixteen counter-cases in all, every one reproduced through a real `Scene`. The frame clock's part 1 therefore refuses the shape under `frame_clock="manim"`: 107 plays in 48 of the owner's videos at its last counted head (a shape match over `V10`'s record; restated when that head's fix round closes). Its own read then found six more silent differences, each in an exception that admitted a case its evidence did not cover.
- **Two events on one solved frame.** The solve head's prototype decides 121 of 249 order stops in the suite and 587 of 734 native ones; 196 of the rest stop because a begin and an end share a frame and the model has no rule for which comes first (`docs/doperpowers/ledgers/2026-12-12-p1-c3-v3-solve-proto-runs/one-frame-stops.tsv`).

## 2. The decision: execute the lifecycle, do not describe it

**The compile runs the release's play lifecycle once, in the release's order, over the scene's lists and over traced values, on solved frames. Lists, the value each key holds, restores, suspension and the schedule of updater calls are outputs of that one run.** The emission becomes the lowering of the run's output to clips.

The alternative is a declarative order model: a partial order over writes with rules that say when one comes before another, checked and never enumerated, as `scenelist._Order` and `compile._before` are today. It lost for four reasons.

1. **The release's order is defined by an imperative loop with state.** Updating is suspended by a flag that a copy inherits; an `AnimationGroup` decides whom to interpolate from masks left by the previous frame; a `Succession` hands off in a `while` loop that can finish and begin several members inside one frame; a copy holds what the object was when the copy was made. A description has to derive each consequence of that state separately. Each of the sixteen counter-cases and the remover's final three repros is one such consequence that a rule missed.
2. **A run binds a reader to the right writer by construction.** Each write makes a new version of its key. A read takes the version current where it runs. No index of readers exists to be incomplete, which is what the third remover design fell on.
3. **Nothing is left open for a partial order to prove.** With the solve head every event has a solved frame, and inside one frame the release's loop gives a total order. The declarative model's strength is proving a property over every order the solver might return; on solved frames there is one.
4. **The port already exists for lists.** `scenelist` is an execution of the release's methods over handles. It lacks values and the order inside a frame, and gaining them in place keeps its recorded cases as the pin.

What executing costs, and is accepted:

- It answers for the placement the solve returned, so a retiming can change an answer. The solve page's B8 already accepts that for paint ranks.
- Each class has to state what the release does at each phase, as a port pinned by recorded runs (B7).
- It cannot start until times are solved.

A description keeps one job: checking that the run's inputs did not depend on its outputs (the solve page's B3, B4 and B5, and B4 below).

*Also considered and not taken:* running the release's own animation classes over arrays of traced values. Their interpolation branches on concrete numbers and calls `numpy` on point arrays, so it cannot run on expressions in general, and the SDK's vocabulary has classes the release does not.

## 3. The model

*This section describes the design. What binds is section 4.*

### 3.1 The run

The run walks the scene's frames in order and applies the events the release would apply, in the release's order. Its control flow is a port of these methods of the pinned release, executed as written on concrete numbers: `Scene.begin_animations`, `Scene.play_internal`'s loop and its finish and clean-up pass, `Scene.update_to_time`, `Scene.update_mobjects`; `Mobject.update`, `suspend_updating` and `resume_updating` with their recursion; `Animation.begin`, `finish`, `clean_up_from_scene` and `update_mobjects`; and `AnimationGroup`'s and `Succession`'s `begin`, `interpolate`, `finish`, `clean_up_from_scene`, `update_mobjects` and `next_animation`. `scenelist` ports the list effects of most of them already.

**One play, in the release's order.** Source lines are the pinned release's; the runs are `split_rule_same.out` (B1 to B3) and `split_rule.out` (A1, A1b) in `docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/`, `boundary_toy.out` in `docs/doperpowers/ledgers/2026-12-11-p1-c3-v10-census-runs/`, and `resume_counts.out` in `docs/doperpowers/ledgers/2026-12-12-p1-c3-ad18-default-clock/`.

0. **Construction.** A play's arguments are evaluated in the order written, before anything begins. A constructor's reads and writes happen here: a `.animate` builder copies its target; `ShowIncreasingSubsets` sets every member's opacity to 0 (`animation/creation.py:516-519`).
1. **The add pass, then set-up and begin.** Before any set-up, each top-level item that does not introduce its object adds that object to the scene's list if the list's family lacks it, in item order (`add_mobjects_from_animations`; `timeline/scenelist.py:343`, called at `:1482`). It decides the list's membership and order before any begin, and step 2's updater pass walks that list. Then, per top-level item in list order (`scene.py:1327-1332`), set-up and begin. A begin makes the member's copies from the values current at that point, suspends its object's updaters for the whole family, and writes the class's progress-0 state. A copy therefore sees what earlier-listed begins wrote. An `AnimationGroup` suspends its group and begins every member at once, lagged ones included (`composition.py:86-96`); a `Succession` begins its first member only, and its set-up adds its members' objects only when the `Succession` itself introduces; otherwise a later member is set up at its own hand-off (`scenelist.py:839-843`).
2. **Each frame** (`scene.py:1687-1697`; the first frame's step is zero). Each top-level item in list order runs its copies' updaters and then interpolates. A group updates only the members begun and not finished (`composition.py:117-121`) and interpolates by the release's own arithmetic: the begun and finished masks, the one extra clamped call on the frame a member leaves, the mask running backwards under a rate that turns back, and `Succession`'s hand-off loop, where a member finishes and the next is set up and begun inside this step. Then the scene's updaters run: each object of the scene's list in list order, its own updaters unless it is suspended, then its members (`mobject.py:936-941`). An object the list reaches twice is called twice (`resume_counts.out`, case 3: after an `AnimationGroup` over a parent and its child, the child's updater runs twice a frame in the next play).
3. **After the last frame** (`scene.py:1375-1380`). Each top-level item in list order finishes and is then cleaned up, one item after the other. A finish is the member's own `interpolate(1)`, then the resume of its object. The resume is ported call for call, not summarised: every member resumes first, each calling its subtree's updaters with a zero step, and then the object calls its whole subtree again, so an updater at depth k below the animated object runs k + 1 times at one finish (`resume_counts.out`, cases 1 and 2: two and three levels). An `AnimationGroup` finishes every member and then resumes its own group, which calls them again (case 3: eight calls of a child and three of its parent at one finish). A `Succession`'s finish is a loop: it finishes its active member, then sets up, begins and finishes each member its clock never reached, one hand-off after another (`scenelist.py:850-856`); that happens when a run time cuts it short or its members are not whole frames, and those set-ups and begins, with their copies, suspends and list edits, all fall on the play's last instant. A zero step calls every updater, with or without a `dt` parameter (case 6). With `suspend_mobject_updating=False` there is no resume and the object's updaters run on the object every frame as well as on its copies (case 5). A clean-up is the class's own call: a remover's removal from the list, then for `FadeOut` an `interpolate(0)` on its copies as they then are (`animation/fading.py:190-192`).
4. **The after-loop call:** the scene's updaters once more with a zero step (`scene.py:1379-1380`).
5. **The body.** What the script does between two plays (a set, an add, a remove, a `Do`) sits after step 4 and before the next play's construction. Before a wait that is not static, the scene's updaters are called once more with a zero step (`boundary_toy.out`).

Each call of an updater is an event of the run, the zero-step calls included: a stateless updater's repeated calls fold to its last value, and one that keeps state steps once per call.

**Causal order, not "ends before begins".** An item's own begin precedes its own finish and clean-up, whatever the frame. A zero-length item is one unit, begun, finished and cleaned up at its place in the list. A play's finish and clean-up precede the next play's construction and begin because steps 3 to 5 precede steps 0 and 1 of the next play, not because of a rule about ends.

**Control is concrete; values are symbolic.** Which members interpolate on a frame, at what progress, and which updaters are called how often, is computed in numbers, frame by frame: it needs each group's rate function at frame times, which reads constants only. Frames with the same control state form a **stretch**; a class whose write set depends on progress (`ShowSubmobjectsOneByOne` writes a different member as its index moves) splits stretches where the set changes. Values are traced once per stretch with the play's progress as the variable, so the run costs frames times open members in arithmetic and one traced pass per stretch.

**Time.** Every event's frame comes from `Compiler.solved_frame` on the default clock (the solve page's B7 addendum) and from the frame grid's arithmetic under `frame_clock="manim"`. The run does no time arithmetic of its own beyond the release's per-frame arithmetic inside one play.

### 3.2 State and keys

**Under the option the run's keys are the release's, not the SDK's.** A model object's state is what a copy of it carries in the release and what an interpolation writes: each family member's points, its fill and stroke colour and opacity, its stroke width, and the family itself, with the suspended flag and the updater list. An SDK property is another basis for the same picture. A fade is node `Opacity` here and each member's fill and stroke opacity there (`start_reads.out` against `sdk_fade_in_reads.out`, in the frame-clock runs ledger), so a fold over SDK properties would let a `FadeIn` and a later-listed `Indicate` both show where the release shows neither change of the first. The run decides who shows in the release's basis, and a row states how its SDK clips draw those attributes.

**On the default clock** the keys are the SDK's properties (the owner's ruling of 2026-12-12 on section 10: each animation changes what it names). A writer's set is what its `changes()` names, a member writes inside its own window, and a group's finish writes each member's end in list order, which is `AD5`'s rule stated as the run's events. The arbitration is a parameter of the one run, not a second piece of code.

### 3.3 What a class declares

A row of the model's table (`listpresence.table()`, `AD17`) joins an SDK class to a model class. Today a row carries list behaviour. Under this design it also carries the class's value behaviour at each phase, in the release's attributes, taken from the release's source and pinned by recorded runs:

- **What its constructor reads and writes** (step 0).
- **What it copies, and when.** The starting copy is made at begin. A target is made at begin (`Rotate`, `Indicate`, `ApplyFunction`, `FadeToColor`) or at construction (`.animate`, `MoveToTarget`); a builder stored and played later keeps `AD5`'s named difference.
- **What begin writes:** its progress-0 state (`FadeIn`'s faded start, `Create`'s empty path, `MoveAlongPath`'s first point).
- **What each interpolation writes, as one of a closed set of kinds.** *Whole:* every attribute of the subject's family, from its copies and progress, whatever the object held (the `Transform` family, `Rotating`). *Own:* only what its change names, from its copies (the partial-path family). *Relative:* a function of what the attribute holds at that point of the frame (`MoveAlongPath`'s recentring; an updater). *Structural:* it changes what the family is (`Transform`'s alignment, a morph's node), which is no value write. A write set may depend on progress.
- **What finish leaves,** where that is not progress 1 (`Change.finish` today).
- **What clean-up calls.** Not a stored value: the class's own call on its copies as they are at the clean-up. A `FadeOut` whose object follows something is restored to its starting copy's value as that copy was last updated, which is neither the begin value nor the value just before the clean-up (`docs/doperpowers/ledgers/2026-12-12-p1-c3-v1-remover-runs/remover_follower.out`: y is .028 at begin, .991 before the clean-up and .930 after it).
- **How its SDK clips draw the release's attributes** (3.2).

`V5`'s sorting of its own classes against these phases (`animation/` and `morph/`, at head 1) finds 38 author classes statable from progress, the current value and begin-time captures, with `SpringTo`, `Add` and `ChangeSpeed` beside them; a second group that also needs a begin or clean-up write; and one family that is structural, the morphs. The SDK values themselves stay where they are, in each class's `changes()`.

### 3.4 Versions

Every write makes a new version of its key; a read takes the version current at its point in the run. A copy is an object of the run with versions of its own and no node in the package: an updater that the release runs on a live copy writes the copy's versions, and the interpolation and the clean-up that follow read them.

This turns today's rules into consequences. Which copies are live and which frozen (`AD7`'s ruling of 2026-12-11) follows from when the copy was made against when its object was suspended. Which of two writers shows on a frame follows from list order and write kind. What a later member captures follows from where its begin runs. What a remover's restore writes, and where it is seen, follows from the clean-up being one event that reads the copy.

### 3.5 Lowering

The package takes no order inside a frame. The run's versions are folded to one value per frame for each key, and the result is written in forms the IR has today.

- **Only the absolute layer is folded.** An additive clip is not a writer of the run and not a conflict; it keeps composing over whatever the fold emits, as today (`timeline/tests/test_compile_hooks.py:886` keeps building).
- **One clip per stretch,** an expression of progress and of captures. A write that the same frame overwrites is not emitted; where a later write read it, its expression is substituted into the reader's. An SDK clip is emitted only where it draws the folded value of every release attribute it covers; where the fold's winners split one SDK property between writers, the lowering composes an expression that draws the folded values, or refuses by name.
- **A capture is a read of the engine's value at a solved frame.** At a clip's own start it is the clip's current value, or a captured read (`AD7`: taken before the clips that start at that instant, with the zero-length writes of that instant applied). A capture needed later than the frame it was taken on is carried by a tracker of the compile's own, with one clip that starts on the capture's frame and holds a captured read; `V1` built this for the remover's restore (`c3/v1-remover-restore`, `Compiler._capture`). A clean-up's restore is such a capture, taken at the copy's last updated frame. A capture taken between two writes of one frame exists in no engine state, so it is composed at compile from the earlier writer's expression, or refused.
- **One write per key per instant, the last in causal order.** A restore or a finish that lands on a frame's edge, a body item's set, and a bake's first sample are zero-length writes; where the run has two on one key at one instant, only the last is emitted, and a read bound to the earlier one is composed at compile.
- **A step clip** for a recurrence: an updater that keeps state, and any write that reads the previous frame's value of something stepped. Its read sides are fixed by the engine and are part of the lowering: its first value is the state at its start, and a reader at a cut takes its last step from the left. No zero-length step clip is emitted.
- **A hold** for a followed property under suspension, released at the resume, as today.
- **A refusal by name** where a bound version has no form: a read of the previous frame's value of something that is not stepped; a co-written key one of whose writers is a warp, a bake of points or a morph node; a structural write in a position where order matters; a class in such a position whose phases no record pins. The refusal names both writers, or the reader and the writer, and the frame.

### 3.6 The two clocks, and native timelines

- **Under `frame_clock="manim"`** the run is the release's loop frame for frame: progress is the release's arithmetic on the grid, the zero-step calls are events, a wait's frames follow the scene's list, and the keys are the release's.
- **Under the default clock** the engine's meaning stays true time (the owner's ruling of 2026-12-08). A leaf's progress is its place in its solved interval; an updater takes one step a frame and the zero-step calls are not events; the named differences `AD5` and `AD13` list stay named; two writers of one object each keep their own change (section 10, ruled A).
- **A timeline with no counterpart in the release** (a `Parallel` whose members end apart, anchors, cues). For a translated script the order is the release's exactly, since `self.play(a, b)` is a `Parallel` and successive plays are a `Sequential`. Between two independent items that meet on one frame, where the release defines nothing, the order is the IR's own convention: a span is half-open, so what ends on a frame is over before what begins there, and within one kind of event items go in the order the timeline lists them. That convention is what decides the 196 one-frame stops. Two items that are not members of one play and write one key over shared frames stay refused, as today.

### 3.7 Where the list half stops

`AD17`'s rule stands: where the model does not port a class's list behaviour, the scene's presence and paint ranks fall back to today's for the whole scene. The value half needs the list too: which objects the updater pass reaches and in what order, and whether an object is on the list when an item is set up. Under the option the run gives each root child's frame count as it goes, which replaces the declaration pass's count with no second execution of the lists. After a list stop the membership is unknown from that play on: under the option the run continues only where no consequence depends on it and refuses by name where one does; on the default clock the updater pass keeps the static scene order trunk uses everywhere today, as a named difference. So after this design the order of values is the run's wherever `AD17` decides the lists, and stated or refused where it does not.

## 4. What must be true (binding)

**B1. One run.** Lists, the versions of each key, restores, suspension spans and the schedule of updater calls are outputs of one execution of the timeline's events in one order. When the last stage lands, no other code in the compile decides the order of two writes, of two list edits, or of a write and a read, and the code section 6 lists is deleted, not bypassed. The clock chooses the run's keys and write sets (3.2); it does not choose another piece of code. *Why:* the coordinator's first point; every failed design in section 1 was a second place deciding an order.

**B2. The order is executed, never ruled.** Control flow is the port of the release's methods named in 3.1, run on concrete frames, the updater recursion and its repeated zero-step calls included. No order is chosen by a rule about classes, and a group's membership arithmetic is the release's. *Why:* section 2; and the page's own first draft summarised the resume as one call where the release makes k + 1.

**B3. One source of time.** An event's frame is `Compiler.solved_frame`'s answer or the frame grid's under the option. Where that seam cannot answer (the solve page's windows route), the scene stops as that page has it. *Why:* the fold is right only if the compile and the build agree on which writes share a frame.

**B4. Values never feed time or structure.** A run time, a count, a branch or a family read from a version is refused, as the solve page's B5 refuses it for alignment. *Why:* the run reads solved frames; a frame that depended on a value would make it circular.

**B5. The build selects the value the run meant, and no schema construct is added.** For every clip the run emits that starts from the current value, and for every captured read, the value the build selects (the end of the clip its predecessor rule picks, or the base where no clip holds) equals the run's version at that point. The fold holds `V3`'s four conditions, which are what make that true for `Resolver::predecessor`:
1. every write's frame is its clip's solved interval bound, never a frame of the model's own arithmetic;
2. at one frame every zero-length write precedes a clip that starts there, because the build always resolves it so; a capture the run orders before an instant of its own frame is composed at compile or refused;
3. each frame holds at most one zero-length write per key, and no released zero-length clip is emitted;
4. release means what the build means: a released clip is absent from its end and its successors resolve past it to the latest holder, and the run's version after a released clip is that holder's; or the run emits no released clip.

It is checked two ways: at the end of every compile on the solved route, the compile applies the build's rule to its own emitted clips and asserts that each selects the clip or base the run bound; and the recorded cases compare values at every frame. *Why:* roots `I1` and `I3`; the first draft stated a count of clips, which two of the four conditions escape.

**B6. For what the run orders, match the release or refuse by name.** Under `frame_clock="manim"`, wherever the picture depends on an order the run decides (two writers of one object, a restore, a relative write, a capture of another member's write, the schedule of updater calls), a scene builds only where every version the run binds has a form in 3.5 that equals the release's value; otherwise it is refused at the author's line with the facts. Under the default clock the same holds against the meaning `AD5`, `AD13` and section 10 state. What a class draws when it is the only writer of its object is its row's own, held by that row's parity cases; a difference there is that class's finding and not this model's. *Why:* the standing rule that nothing draws differently in silence, scoped to what this design changes.

**B7. A class's phases are admitted by recorded cases.** A row's value behaviour is used in a position where order matters only where recorded runs of the pinned release pin that class at the phases the position uses, construction and clean-up included, under the schedule the position has. A class whose phases no record pins keeps building where it is the only writer of its object. *Why:* `AD17`'s rule for lists; the guard rule, that a scene which builds right today is never refused; and part 1's read, where each leak was a general exception wider than the runs behind it.

**B8. The schedule is the run's.** The order of updater calls in a frame, the calls at a boundary with their side of the body, their counts, and the calls on copies are events of this run. The schedule module both the emitter's tracer and the bake's loop read (`V5`'s plan for the bake's first milestone, its section 3) is computed from the run once this design's stage for it lands. A baked updater enters the run as a writer at its place in that order whose write set is declared by the bake's manifest and whose values are its samples; its first sample is the last write of its window's first instant (3.5). *Why:* the coordinator's seventh point: Python steps run in the release's update order, so the model's order and the bake's schedule have to be one order.

**B9. No byte moves unseen.** The value half first runs in shadow over the suite, the supported examples and the recorded corpus, selected nowhere. A census lists every compile whose folded output differs from trunk's emission, with the class of its difference. A stage selects the run only for classes of difference whose recorded cases show the run right, and the census is a test that fails when a listed compile stops differing or an unlisted one starts. No sentence of this page says in advance which compiles keep their wire. *Why:* `AD17`'s ratchet; the first draft named the unmoved compiles by a predicate, and a predicate over kinds of touch is an open list.

## 5. The predecessor stays the build's

The build keeps its rule for the value a clip starts from, and the run folds each frame's writes so the rule has one answer. Nothing in `cpp/eval` changes. The coordinator set two conditions.

**(a) The fold uses the times the build will use.** B3 and B5 state it. Given them, the candidates for a run-emitted clip that starts on frame f are the clips that hold with an end at or before f. The run emits consecutive half-open pieces per key, so exactly one piece ends at f, and at most one zero-length write sits on f. The build prefers the zero-length write. That is the run's order wherever the instant's event precedes the begin (a clean-up's restore or a finish of an earlier item, a body item's set: 3.1's causal order), and B5's second condition covers the rest. A tie needs two zero-length writes on one frame or two clips with one span, and the fold emits neither. `V3`'s reading of `tracks.cpp` against this design is the source.

**(b) The internal error is shown never to fire.** `PROPERTY_CONFLICT` or `AMBIGUOUS_PREDECESSOR` on a clip the run emitted is a defect of the fold, not a message for an author. Acceptance item 5 compiles the owner's rebuilt plays and every recorded case and asserts neither fires. A clip an author wrote on a core node enters the run as a writer with its own span, so an overlap with a play's write is refused at compile, naming both.

**A capture across time has a form today,** so nothing here needs a ruling from the schema owner: a captured read gives the engine's value at any clip's start, and a tracker of the compile's own carries it forward (3.5). One simplification is the schema owner's to weigh later, only if the trackers measure as a cost: `V3` notes that a clip whose progress runs over one interval while its extent and release run to another would state a remover's restore with no tracker.

## 6. What it replaces

`V1` marked the functions of `timeline/compile.py` that exist only to order values inside a play (the frame clock's part 1 and the remover record branch). They are deleted when the stage that covers them lands:

- who writes last, and what is dropped: `_f1_later_writers`, `_refuse_dropped`, `_emit_folded`, `composed`, `_refuse_read_in_fold`, `_check_clocked`, `_check_member_targets`;
- proofs of which write comes first: `_before`, `_holds`, and the value order inside `held`, `beside` and `known`;
- what is drawn between an item's end and its play's end: `_guard`, `_refuse_short`, `_short_remedy`, `_spans`, `_refuse_uncovered`;
- suspension and freezing, which become the run's suspend and resume events: `released`, `freeze_unwritten`, `_freeze_plan`, `_gaps`, `_clustered`, `suspension_spans`, `suspended`, `frozen`, `suspenders` and their helpers;
- under the option, the timing helpers the run's own loop gives (`_f1_resolve`, `_f1_of`, `_f1_bounds`, `alpha_of`, `window`, `frame_at`), and part 1's refusals of co-written objects with its table of admitted pairs;
- the default clock's own arbitration of two writers, which becomes the run's (3.2): `AnimationGroup._composed` (`timeline/composition.py:260`) and presence's choice of the winner (`timeline/presence.py:916`, through `_holds`).

`writers`, `held`, `beside`, `known` and `suspension_spans` keep their names and answer from the run, so `V5`'s callers do not move. In `scenelist`, the order stops, `_check_order`, `_windows` and the frame arithmetic for a set-up reduce to the solverless route. In `V5`'s emitter, `_composed`, `_credit`, `_parted`, the live, frozen and dropped sorting and the `beside` seam become reads of the run.

Three checks stay, because they are limits of what a node can state and not orders: a stretch against a turn (`_check_stretches`, `_check_tilts`, `_check_member_turns`).

What stays untouched: the timeline's tree and the solve seam; the declaration pass apart from the count 3.7 names; the emitters (`change`, `tween`, `spring`, `warp`), which become the lowering's back end; presence's own logic inside a play (`AD17`, point 1).

## 7. The coordinator's seven points

1. **One model, not two.** B1 and section 6. The scene-list model is generalised in place: its event loop gains the play's steps and its rows gain value phases, and the same recorded cases pin both halves. Section 3.7 states the one boundary that remains, which is `AD17`'s own.
2. **Executing against describing.** Section 2.
3. **Closed IR.** B5 and section 5. Single assignment at build, no sequencing in the package, no new IR or schema construct. Render nodes see a pure function of the package and t.
4. **Updaters.** A traced updater's calls are events of the run, on the object or on a live copy, zero-step calls included; a stateless one lowers to a live expression and one that keeps state to a step clip whose order is its place in the run. Untraceable updaters go to the Python stepped bake (approved by the owner on 2026-12-12) from its first milestone, and are refused by name until that is on trunk.
5. **Contracts.** None moves. The wire: the same tables and schema version, with more clips and compile-owned trackers only in the compiles B9's census lists. The solve's inputs: the timing table gains zero-cost derived rows for stretch bounds, of the kind the solve page's B3 already checks. Keys: unchanged, since a frame's key is a function of the package's values. `C12`'s view of the package: unchanged, no new node kind, clip kind or property.
6. **Acceptance.** Section 8.
7. **Bakes.** B8, and 3.5's one write per key per instant.

## 8. Acceptance

**Tests, by name.** Each is a recorded run of the pinned release through a real `Scene`, compared with the built package in evaluation at every frame of the play.

1. *The remover's cases:* the eighteen of `removers_review` and `removers_fallback`; `removers_hide`; `remover_follower` (the restore is the copy's last updated value); the final read's repros by the names the coordinator gave them, a(i) a camera frame that reads the object's visibility, a(ii) the root's translation reading it, a(iii) a node reading an unattached tracker whose value reads it, a(iv) a curve whose geometry reads it, b a later animation of the subject that emits no clip on it, c a group's clock that stops short of a member whose own finish still runs.
2. *The co-written cases:* the first read's F1 to F8 and the second read's eight (the part 1 run files `writers_adversarial`, `writers_partition`, `writers_edge`, `builders_order`, `begin_writes`, `gap_edges`, `handoff_paths`, `group_turns`, and that head's `succession_turns`, which land with it); the twelve findings of part 1's own read, each as a case; the nine-play sample with its four constructed cases; the family clause; the plays where a `FadeIn` is listed before an `Indicate`; `V10`'s writers golden (`tests/parity/goldens/writers.json`, 171 cases).
3. *The one-frame cases:* each of the 196 compiles the solve head's census names, with `V10`'s one-frame records (`docs/doperpowers/ledgers/2026-12-12-p1-c3-v10-one-frame-records/`: 49 scenes, seven of them corpus cases with originals in the release and the rest minimal scenes by shape; they record, among the rest, that an `AnimationGroup` member ending exactly on a frame is interpolated at progress 1 once more on the next).
4. *`AD7`'s live and frozen copies* (`V10`'s goldens of the twenty-second landing) pass unchanged, now as consequences of the run.
5. *The fold's invariant:* over every compile of items 1 to 3, the owner's rebuilt plays below and the recorded corpus, the build reports `PROPERTY_CONFLICT` and `AMBIGUOUS_PREDECESSOR` on a run-emitted clip zero times, and B5's compile-end check passes.
6. *B9's census,* as a test that fails when a listed compile stops differing or an unlisted one starts.
7. *The updater calls:* the cases of `V10`'s updater-calls golden (`tests/parity/goldens/updater_calls.json`, on `c3/v10-updater-calls` until it lands: 43 cases, the six of `resume_counts` among them, every updater counting its calls) equal the release's calls at every frame under the option. Its runs gave six counts that hand-written rules had wrong (a resume's k + 1 calls, a remover's single boundary round, the hand-off inside a frame, a group's frame 0 and its never-called starting copies, a play of a hand-suspended holder, `call_updater=True` without `dt`); each is what 3.1's order gives when executed.
8. *The default clock:* `AD5`'s lagged-group cases and the two owner plays of section 10 keep the pictures of the meaning the owner chooses; under choice A the census lists each of the 38 plays with its difference from the release stated, and under the option each of the 38 is run and matches or is refused by name.

**Counts that move, over the owner's corpus.** Each play is rebuilt from `V10`'s record by a generator into a release scene and an SDK scene of plain shapes, and both are run; the population is a shape match and each verdict is a run of that play.

| | Before | After |
|---|---|---|
| A remover in a `Succession` that is not its last member: 16 plays, 4 scenes | 14 drawn wrong, 2 refused (default clock) | each matching or refused by name; drawn wrong 0 |
| Two animations of one play writing one family, under `frame_clock="manim"`: 107 plays, 48 videos (being restated) | all refused by name (part 1) | each matching or refused by name; refused falls by those the run decides |
| The same shape on the default clock: 78 plays in 35 videos, 38 of them differing from the release by shape | drawn per property | as section 10's choice says; under choice A unchanged and each listed |
| One-frame stops: 196 compiles | 196 stop | each decided, or stopped later for a named cause |

The acceptance is met when no row has a play drawn wrong, every refusal names its cause, and no play that matches on trunk is refused.

## 9. Stages

Each is a head with its own read and its own census. *Advisory order.*

1. **One play's events in order** (`V3`): the steps of 3.1 for the list half on solved frames. The 196 move. `V10` records the one-frame cases first.
2. **The value half in shadow** (`V3`, with `V5` for the rows): versions computed for every compile and selected nowhere. Its census is B9's: it compares the run's fold with trunk's emission and with the recorded cases.
3. **The run selected for restores and suspension:** the remover's rows move; the suspension and guard code goes.
4. **The run selected for co-written objects under the option:** part 1's refusals are retired pair by pair as rows are pinned; the timing helpers go.
5. **The schedule from the run** (`V5`): the schedule module's producer changes, its readers do not.

**Two conditions of the coordinator's, binding on the stages** (2026-12-12). Both are reports, not pass or fail bars: speed is measured and pushed.

- **Compile time is measured.** The root's edit loop is about one second from script to sheet, and the run adds frames times open members of arithmetic and a traced pass per stretch to every compile. Stage 2's shadow reports compile time, trunk against shadow, on the suite, the five supported examples and the ten slowest owner scenes by compile time. Any compile whose time grows by more than 20% or 100 ms goes to the coordinator, with where the time goes, before stage 3 selects the run.
- **Render cost is measured.** The lowering adds compile-owned trackers, captured reads and composed expressions. Stage 3's and stage 4's censuses report, for the compiles that change, frame-evaluation time before and after on the scenes with the most added clips. A regression goes to the coordinator with its cause. B9 covers bytes; this covers time.

## 10. For the owner: two animations of one object, on the default clock

**Ruled by the owner, 2026-12-12: choice A.** On the default clock two animations of one object keep each one's own change, and Manim's rule holds under `frame_clock="manim"`. The section below is kept as it was put.

**The question.** When one play holds two animations of the same object, what should Palladion draw for a scene built on its default clock?

Manim's answer is a side effect of how it works. Each animation redraws its whole object from a copy on every frame, so the animation written later wins everything and the earlier one's change does not show. Palladion's default clock today lets each animation change the properties it names, so both show.

Under `frame_clock="manim"`, the option a translation turns on to match Manim frame for frame, nothing is being asked: the build draws what Manim drew or refuses the play by name. The question is only what the default clock means.

**Two of your plays, both ways.** Every frame below comes from a run of Manim CE 0.20.1; the per-property frames are the same scene with that one play replaced, and trunk's evaluated values agree with them to 4e-16. The files are in `docs/doperpowers/ledgers/2026-12-12-p1-c3-ad18-default-clock/`.

| Play | Manim's rule | Each animation changes what it names |
|---|---|---|
| amc10-u6c03-similar-triangles, `S15_P3_Solve` (`scenes.py:1536`): `FadeIn` of the two "missing point" markers, then a pulse of the same markers, 1 s | The markers never appear, in the play or after it, while the narration says "the two missing points". The fade set them invisible, and the pulse copied them in that state and redrew the copy every frame. Your published video shows exactly this: frames cut from it match the run. (`amc10-S15-play18_release_2-middle.png`, `_4-after.png`) | The markers fade in while they pulse, and stay on screen. (`amc10-S15-play18_perprop_2-middle.png`, `_4-after.png`) |
| apchem-u2c03-lewis-resonance-formal-charge, `S06_ResonanceHybrid` (`scenes.py:706`): two molecules slide together while their lone-pair dots fade out, 1.6 s | The molecules move; the dots stay where the molecules started and fade out there, left behind at the edges of the screen. (`apchem-S06-play23_release_2-middle.png`) | The dots ride with their molecules and fade as they go. The first and last frames are the same either way; only the middle of the play differs. (`apchem-S06-play23_perprop_2-middle.png`) |

**How many.** Over the record of your set, 78 plays in 35 videos have two animations of one object in one play. In 38 of them (27 scenes in 17 videos; 28 plays when repair copies are not counted twice) the two meanings draw differently: two `.animate` 10, a `Rotate` then an `.animate` 10, a `FadeIn` then an `Indicate` 5, an `.animate` then a `FadeIn` 5, a `FadeOut` then an `.animate` 5, and three others. These counts are a match on the play's shape, not a run of each play; the two plays above were run.

**The two choices.**

- **A. Each animation changes what it names** (what the default clock does today). Nothing changes for scenes that build today, and a scene written for Palladion means what it reads as: a fade and a highlight of one object both happen. A translation built on the default clock differs from your published video in those 38 plays, and the build lists each one with what differs; to match the video it turns the option on. To build: nothing new on the default clock. Manim's rule is built once, for the option.
- **B. Manim's rule on both clocks.** A script draws the same whichever clock it is built on, and the 38 plays match your videos on the default clock too. It changes the picture of every existing scene with this shape, scenes written for Palladion included, and it brings Manim's accidents into them: a `FadeIn` listed before a highlight leaves the object invisible for good, as in `S15`. It also reverses the rule the design already states for lagged groups ("a fade and a highlight of one term both apply"). To build: the same machinery as A with one meaning instead of two, plus recorded runs for every pair of classes on the default clock, and a pass over the existing scenes whose pictures move.

**Recommendation: A.** It matches your two earlier rulings on the same kind of question (the frame count and the zero step on 2026-12-08, the steps on live copies on 2026-12-11): the engine keeps its own meaning and a translation turns the option on to get Manim's. It is the better meaning for a scene written natively, and in both plays above it draws what the script was evidently written to show. B becomes the better pick if you want one script to draw identically under both clocks more than you want the default clock to mean what the script says.

*Done on the ruling.* `AD5`'s sentence in the C3 composite is widened from lagged groups to any play; acceptance item 8 of section 8 stands as written under A; and C3's issue #2 entry that logged these plays as a defect (and said 44) now calls the 38 a named difference, counted by shape.

## 11. Size

*Estimate, not measured.* The run's value half and the lowering: 1,500 to 2,500 lines in `timeline/`, against about that much deleted from `compile.py`, `scenelist.py` and `updaters.py` by the last stage. The rows' phase declarations are small each and mostly restate what `changes()` holds. The weight is in the records: every row used where order matters needs its phases pinned through the pinned release.

## 12. What the architectural read changed

| Finding | Where it is answered |
|---|---|
| A remover's restore is the class's clean-up call on its copies as last updated, not the begin capture | 3.1 step 3, 3.3 (clean-up), 3.5 (the capture at the copy's last updated frame), acceptance 1 |
| The keys must be the release's attributes; a fold over SDK properties decides the wrong winner | 3.2, 3.5 (an SDK clip only where it draws every attribute it covers), B9 as a census |
| Construction is a phase; write sets can depend on progress; B6 claimed more than the run orders | 3.1 step 0 and the stretch criterion, 3.3, B6, B7 |
| B5 dropped two of the four conditions and stated a count, not the value | B5, 3.5 (the step clip's read sides, no zero-length step clip) |
| The additive layer | 3.5, first bullet |
| The resume was paraphrased as one call | 3.1 step 3 from `resume_counts.out`, B2, acceptance 7 |
| "Ends before begins" was applied to an item's own lifecycle | 3.1 (causal order), 3.6 (the convention only between independent items), 5(a) |
| The value half cannot outrun a list stop | 3.7 |
| One arbitration was claimed for both clocks | 3.2, 3.6, section 6's last bullet, acceptance 8, section 10 |
