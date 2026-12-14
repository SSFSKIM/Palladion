# Raising Palladion's 3D goal to animation-studio level (approved by the owner, 2026-12-13)

**Status:** approved by the owner on 2026-12-13 ("Approve and send"), as content for the root spec's writer: a delta to the root's purpose line, its Phase 2 and Phase 3 entries, two new phases and the parent acceptance (section 9). Points on contracts below the package go to that design's writer as candidate routes (section 7). This document binds nothing by itself; the root spec does, once the delta is written.
**Evidence:** four research reports beside this file (rendering, simulation, characters, content), each marking demonstrated against claimed; the answers of three Phase 1 design sessions on Phase 1's reservations; one design critique in two rounds, which ended with no architectural disagreement left (section 12). The reports' external citations were not re-verified, and nothing bound below depends on one of their numbers.

Markers: **[binding]** aim or property the phases are held to; **[bet]** a route worth trying, promoted only on its own evidence; **[owner]** turns on the owner's taste or budget.

## 1. What the owner has ruled (2026-12-12)

1. Four looks are in the goal: photoreal natural phenomena at VFX-film level; feature-animation worlds with hair, cloth and skin; stylized non-photoreal at Spider-Verse and Arcane level; scientifically accurate simulation at studio quality.
2. The top quality rung has no cost limit; a ladder of rungs keeps everything else light.
3. Rented nodes may carry final renders and large bakes.
4. Feature-quality rigs, deformation, and cloth and hair on characters now; acting later, planned now, with its hard-to-retrofit foundations built now.
5. Not "no human artists": every department's output is controllable through code with no GUI, and a human may steer.
6. Prior art is a floor: "we're focusing on what frontier we can expand."

Ruled on 2026-12-13, each the option offered as recommended:

7. Characters are their own phase, with a later acting phase.
8. The Macs carry previews and correctness only for path-traced 3D; the heavy presets and film-scale scenes are accepted on NVIDIA.
9. GPU-hours have a cap the authoring agent cannot edit, when the owner sets one, and the upper presets need a recorded go-ahead.
10. The phases are judged by reference shots the owner reviews, plus measured properties.

11. Acceptance also carries one short narrated sequence and a revision round the owner directs ("Add both").
12. Acceptance carries one visual ambition beyond matching references: one phenomenon through photoreal motion, a designed graphic transformation and an explanatory mathematical view ("Yes, that candidate"); the owner chooses the phenomenon when the phases are cut.
13. The proposal as a whole is approved.

## 2. The aim **[binding]**

> From code and approved assets, agents direct, finish and revise narrated 4K60 sequences that hold up beside feature work in motion, across cuts and in close-up, in four looks: feature-animation worlds and characters, VFX-film natural phenomena, studio-grade stylized pictures, and scientific simulation whose claims are verified. An approved choice survives a revision, and a shot spends the least render and bake time its result needs.

The unit of success is a sequence under revision, not a department's feature list and not a frame. A studio's facility can render a beautiful shot; what makes it a production is that identity, design, staging, colour and motion hold across cuts, and that the next note is cheap. That is also where Palladion's first priority, speed, and its bit-reproducibility pay most: the cost that matters is from an edit to a re-approved master.

Purpose line, replacing "Blender-class and beyond-Blender cinematic 3D": **"animation-studio-class 3D, directed and revised through code"**.

The named tools show dimensions of quality and control, as floors for the picture: RenderMan (rendering), Houdini's Pyro, FLIP, Vellum, RBD and MPM (effects), Presto (rigs and deformation), Nuke (compositing). They are not a promise of tool parity and never fix the method.

## 3. The properties the phases are held to **[binding]**

**H1. Holds up in motion.** Each look is judged in the delivered moving cut with sound, across cuts and in close-up: contact, silhouette, face and fabric deformation, line stability, intentional holds, continuity of light and identity. A stylized look directs shape, pose, timing and effects as well as shading.

**H2. Directly controllable and inspectable in code.** Every department's output is a function of code with no GUI step. The engine exposes what it evaluated (cameras, rig controls, contacts, bounds, exposure, per-light contributions) to authors and tools, and makes alternatives cheap to evaluate. A human steers by direction, by picking among rendered candidates, or by approving a reference. Pre-authored assets may arrive as inputs; what a shot does with them stays directable in code.

**H3. Revision is cheap, shared edits propagate, and approved choices survive.** An edit re-renders and re-bakes only what it can change. A shared edit (a key light, a look, a character's design) reaches every shot that uses it, and a deliberate exception made for one shot (a silhouette cheat, a contact fix, a corrected highlight or stroke) is kept, in every department and not only in animation; no layer system is prescribed. Products an edit cannot reach keep their bytes; choices it does reach are held to their stated intent; where a shared edit and a local exception conflict, the conflict is reported for re-approval, neither frozen silently nor overwritten. Measured per revision: edit to useful preview, edit to re-approved master, GPU work including rejected variants, and what was redone against a cold run.

**H4. Cost follows need.** The kind of light transport and the quality are separate choices. Quality is set per shot by a preset, with render, bake and asset refinement independently adjustable under it, and allocation inside a shot (samples, geometry detail, simulation detail per object) left open. Work resumes exactly within a preset. Across presets the engine reuses what is sound and faster, and says what a preview is reliable for. The top preset has no cost limit. Renders and bakes on the minutes and reference presets are accounted in GPU-hours, carry an estimate before launch and a recorded go-ahead naming who gave it, and fall under a cap outside the authoring agent's reach when the owner sets one, as provider spend does (owner's ruling, 2026-12-13).

**H5. A scientific claim carried into the film is verified.** A displayed quantity that the narration presents as true carries its units, the model and regime it was computed in, evidence fit for that quantity (reference data, a validation case, an uncertainty where one applies), and an explicit "not established" when it has none. A verified observable may drive a narrated graph beside a separately labelled art-directed visualization in the same shot; verification is not passed through embellishment.

The standing rule on mechanical checkers is unchanged: one is added for a defect class agents looking at frames are observed to miss, or one no frame can show. Research found two candidate classes (camera and spatial errors; fine body motion and timing). Each is tested with Palladion's own agents on the normal moving review artifacts before any checker is added (U3). Accuracy checks under H5 already qualify, since no frame shows them.

## 4. Quality presets **[binding: H4; the rest is direction]**

- Presets are named by typical cost (*preview*, *seconds*, *minutes*, *reference*); those names are planning estimates, not error definitions, and the time-to-quality frontier is tracked per pinned shot with no pass or fail number.
- Calibration from research: film quality at 4K is minutes per frame on one GPU (Pixar's published timings, scaled by pixel count, not measured at 4K); the seconds preset gives real-time-grade pictures; film quality in seconds is not demonstrated by anyone.
- Different presets may use different estimators, so a lower preset is not in general a prefix of a higher one. What carries across is the decision: framing, silhouettes, timing, large-scale motion, lighting intent.
- For art-directed simulation, a final guided or up-resed from the approved preview is the route studios use to make a preview predict the final, and is the proposed default **[bet, high confidence]**. A verified simulation is never constrained to resemble a coarser one.
- External deep image files are left out. The ability to isolate one asset or strand behind partial coverage, for a local compositing or art-direction note, is kept (from per-sample ids, depth and coverage).
- The Macs run the same path tracer for previews and for cross-checking the backends on scenes of bounded size; the heavy presets and film-scale scenes are accepted on NVIDIA only, and the root's closing check says which presets each backend must reach (owner's ruling, 2026-12-13, "Previews and correctness only"). Tiers 0 and 1 stay fully supported on the Macs.

## 5. The goal per department

| Department | Floor (picture and control to match) | Required for H1 to H5 |
|---|---|---|
| Rendering | RenderMan XPU | Scale (instancing kept as instancing, compression, texture paging, displacement); hair curves and volumes as primitives; many-light sampling; outputs by light group and class of light path; a denoiser reading declared neighbouring frames |
| Look and compositing | Nuke; Spider-Verse, Arcane, The Wild Robot | A deterministic compositing graph in the package over render outputs, within the product and conversion rules of `I4`; non-physical shading and a per-sample hook; lines and strokes as geometry; time stepped per element; plate integration for generated video |
| Lighting, layout, camera | A studio's lighting and layout departments | Lights and cameras as inspectable parameters; evaluated scene data exposed; cheap variants; continuity across cuts |
| Effects | Pyro, FLIP, Vellum, RBD, MPM in picture, scale and breadth of control; films exceed Houdini in two-way coupling and hero cloth and hair | Controls as fields, expressions, targets and constraints in code; bit-identical bakes and resumption on one host; products with stated time semantics |
| Science | None: studio tools promise plausible | H5; solver families validated in stated regimes |
| Modelling and assets | Studio sets, props and heroes | Attributed geometry and procedural operators in code; OpenUSD ingest; generated and pre-authored assets pinned by their bytes; splats |
| Characters | Presto's rig evaluation and deformation | Section 8 |
| Direction across shots | A studio's sequence supervision | H1 and H3: identity, look and intent held across cuts and through revisions, in the existing single-script model. No sequence editor and no automatic director is implied |

## 6. Bets on the frontier **[bet: each is tried by a spike and promoted where it shortens the time to an accepted result at matched quality, or extends the picture or the degree of direction attainable on the top preset]**

1. **Inverse lighting**: light parameters fitted to a target frame from per-light contributions, against an agent adjusting by eye, across a cut and a held-out angle. Tried first among the inverse problems, on a narrow case that tests the fixed-light basis and the fit together, before any general relighting mode is built. (Reported: 0.92 against 0.69 agreement, on eight views of four game scenes, author-run.)
2. **A relightable mode**: declared disjoint light contributions reconstruct the scene-linear signal before any nonlinear operation, for emission edits at fixed geometry and materials; downstream nonlinear steps are re-run; checked against a converged re-render at a stated tolerance. Other edits re-render, and the faster production sampler is kept elsewhere.
3. **Re-baking from the first affected step**, proved by interval bounds over time.
4. **Parallel variant search** with a human or agent picking, every variant cached by hash.
5. **Layout solved from stated relations**, with exact validity reported.
6. **A show's look fitted inside the renderer** to approved style frames.
7. **Simulation parameters fitted to a reference**; control by gradients (the most speculative).
8. **Verification tests generated from the symbolic IR** for each numerical operator the engine supports, run per release and compared against an independently known solution, not against the lowering that produced the test. Verifying arbitrary agent-written PDEs is a research programme beyond it and not a condition of the goal.

A later bet is run only if what it stands on held: bet 2 follows bet 1, and bet 7 follows bets 3 and 4.

Not pursued: learned simulation surrogates (GPU preview solvers are already fast); restyling finished frames with a video model as the main route to a stylized look (limited to bounded layers baked as assets).

## 7. Crossings between phases, and who holds them **[binding: one steward, consumers gated; no foundation phase]**

Rendering, effects, characters and content each read the same few things. Draft 1 made them a foundation phase ahead of the others; that would build abstractions before any picture exists, and most of its eleven items belong to one discipline. Instead:

- **One steward**, named by role and not by session (the writer of the root spec and its versioned cross-phase contracts), holds a short map of crossings: attributed, time-sampled data with stable authored identity across meshes, curves, points, volumes and instances; what a bake is keyed by and how a closed package reads it; which authored change invalidates which product.
- **Each crossing is extended by its first real producer and consumer together, with a moving picture and an edit**: Phase 2's recurrence job with Phase 3's first changing field rendered through Tier 1; the first rig with Phase 2's first deforming, shaded, instanced asset; the clothed, haired hero when solvers and curve rendering exist.
- **The map is an index, not a second spec.** It is a committed document beside the root spec, and each crossing points at the document that binds it (the package schema and its version step for package data, a phase's interface ledger for names inside a phase). A crossing changes by the route a schema change takes today: the producer proposes, the steward rules, and the change lands with its first consumer. (Conditions of the root spec's writer, who has no objection to this section, 2026-12-13.)
- **Specific consumers are gated, not phases.** The order stays `P1 → {P2, P3, PC, P5}`.
- Everything else stays with its discipline: sampling, film outputs and spectral readiness with Phase 2; solver internals, checkpoints and determinism primitives with Phase 3; motion with Characters; ledgers with the spend and asset owners. The first material return shape is already the Tier-1 3D child's to settle.

Candidate routes handed to those owners, not bound here: a material record per class of primitive returning labelled lobes; a "per element" product structure and counts that vary per step; instancing as one nested draw under the value-hashing and oracle rules; time semantics stated per product; a ray's time drawn from fixed steps (ray query has no hardware motion on Vulkan); a lossless restart checkpoint distinct from the render product; "same host" including driver and compiler versions; runtime parameter sweeps within `I2`'s sink rules. Two points go to the owner when they come up, and are not settled here: the scope of the inside-pixel overlay correlation against a path tracer or denoiser (already pending), and whether the blob store's remote may be public (it decides what licensed libraries can be mirrored).

## 8. Characters and acting (their own phases: owner's ruling, 2026-12-13)

**Before the Characters cut is made, one feasibility demonstration** (U0), with the tools available today and real inputs, not with a character system built in Palladion first: a single approved, distinctive hero is sourced or built, posed at extremes, re-costumed or re-groomed, shaded and revised through code, in close-up, with its dependencies intact and no hidden manual repair. Research found no demonstrated automated route to hero topology, face rigs or groom, so this is the largest content risk, and the proof says what may arrive as input and what must stay directable.

**Characters (`PC`).** A rig is a graph of engine nodes (controls and constraints evaluated when the frame is described, the deformer chain on the GPU, on the subdivision cage); deformation is evaluated per frame and dynamics are baked and re-run when what they depend on changes; animation carries editable controls, source and retarget relations, contacts, timing markers and shot overrides; a canonical humanoid skeleton is an interchange form, not the ceiling for stylized rigs; face controls map to the common vocabularies; visible speech has aligned phoneme data, not word timings alone, with expression layers independent of it. OpenUSD's skeleton schema carries baked results in and out; the rig model is the engine's. *Coarse acceptance:* the hero of U0, clothed and with hair, performs a supplied motion and a lip-synced line in close-up and in a reverse angle, and survives a revision of the motion. Gates the parent.

**Acting (`PA`).** Where a performance comes from when it is not supplied: generated motion, capture from filmed or generated video, speech-driven face and gesture. No one has shown feature-quality acting without a performer or animator. *Coarse acceptance:* a directed performance sourced through code, judged by the owner in motion. Listed now and dispatched later; whether it gates the parent is the owner's call at dispatch.

## 9. The root spec: a delta, not a replacement

Everything the root's Phase 2 and Phase 3 entries own today stays, except that "3D rigging" moves from Phase 2 to Characters (rig evaluation and deformation are `PC`'s; rendering deformed geometry and importing skeletons are Phase 2's), so that there is one implementation. Kept, by name: baked recurrences and the product disk cache in Phase 2 (owner's ruling), audio, perception passes, compatibility with Phase 1 packages, MaterialX and OpenPBR, Alembic, CSG, subdivision, Phase 3's bakes rendering through Tier 1 with the Tier-2 join verified when both have landed, and the non-3D work staying independently dispatchable. Added:

- **Purpose:** the line of section 2; the aim; H1 to H5.
- **P2:** the purpose gains scale, outputs, the compositing graph and stylized shading, plate integration, OpenUSD ingest beyond import of meshes, generated and pre-authored 3D assets, and the quality presets. Acceptance gains its part of section 10.
- **P3:** "Blender-class" becomes the floor of section 5, with methods chosen by measurement; two-way coupling and penetration-free hero cloth and hair as stretch targets; previews that carry the approved decision into the final; H5. Phase 3 is not blocked on Phase 2; the joint showcase is named.
- **New:** `PC` and `PA`; the steward and crossings of section 7.
- **Parent acceptance:** the reference shots and properties of section 10 with its sequence, revision round and visual ambition; which presets each backend must reach; the GPU-hour rule of H4 beside `I5`'s spend rule.

## 10. How it is judged

**Ruled (owner, 2026-12-13): reference shots the owner reviews, plus properties.**

**Reference shots**, each from an agent-written script with no GUI step, reviewed moving, beside named film references. They are distinct failure modes, and they share sets where they can: fire and destruction (an explosion bringing down a structure); free-surface water (an ocean storm around a vessel); light in participating media (a camera that enters lit cloud, in the storm or on its own); a dressed interior and a natural exterior with millions of instances, shown in a photoreal and a stylized treatment; the hero of section 8 in close-up and reverse angle; a verified experiment whose displayed quantity drives a narrated graph, with in-world mathematics crisp in the path-traced shot, beside an art-directed visualization; a 3D object locked into a generated video cut. An ingested film-scale public set renders, as a check of scale and not of art. The list is the owner's to edit.

**Properties**, checked separately and not by taste: throughput at matched quality on pinned work, with no pass or fail number; determinism of bakes and resumption; H5's records; H3 measured on scripted revisions of the reference shots (a shared edit across two shots with one shot-local exception kept); and, for each bet that was promoted, its own check (the relightable mode against a re-render, if bet 2 is promoted).

**A sequence and a revision the owner directs** (owner's rulings, 2026-12-13). Reference shots show that each picture can be made; these show that identity, look and light hold across cuts, and what a note costs when it was not scripted in advance.

- *One short original narrated sequence* joining a subset of the reference shots and reusing their sets, with a camera move not seen while the fixtures were built.
- *A revision round*: after first approval the owner gives a note unknown beforehand that includes a shared change and asks that one local fix made in a single angle be kept; what changed, what survived and what was reported as a conflict are reviewed, with H3's measurements recorded.
- *One visual ambition beyond matching references*: one phenomenon (a wave, a flame, an orbit; the owner chooses it when the phases are cut) followed through photographed-looking motion, a designed graphic transformation and an explanatory mathematical view, with the same motion, spatial relations and narrated beat legible throughout. It is an acceptance item and not a fifth look.

## 11. Delegated unknowns

- **U0.** The hero proof of section 8.
- **U1.** Ray query against ray-tracing pipelines on both backends (motion, curves on the L4 and L40S, Metal's intersector form). Phase 2's first spike already.
- **U2.** What the seconds preset shows at 4K on an L40S.
- **U3.** Per defect class, whether Palladion's agents miss it on the normal moving review artifacts, and whether a check's feedback fixes the outcome. A Tier-1 camera trial authorizes camera checks only.
- **U4.** Inverse lighting (bet 1). **U5.** Core simulation kernels in Slang: throughput and bit identity on the L4, L40S and M1 Max. **U6.** How far a guided final drifts from its preview on named features. **U7.** Memory of a film-scale set on an L40S. **U8.** Rig evaluation cost per frame. **U9.** Look fitting (bet 6). **U10.** Re-baking from the first affected step (bet 3).

## 12. What the critique changed (drafts 1 to 3)

- The aim: from departments and reference frames to a sequence under revision; direction across shots named as the missing department; a revision round in acceptance.
- The foundation phase is withdrawn for a steward of crossings, with consumers gated and each crossing proved by its first producer and consumer.
- "Each rung continues from the one below" is withdrawn: decisions carry across presets, computations only where sound. Per-shot presets no longer rule out allocation per object, which needs no deep compositing.
- The hero proof is put before the Characters cut; Characters and Acting each get coarse acceptance.
- The assumption that agents see well is not revised; the existing rule is applied per class after a test. Solvers are bets, not a principle; the bound property is direct, inspectable control and cheap alternatives.
- Relighting is a defined mode on the scene-linear signal, not a property of every render; the claims "no studio can" and "gradients can be trusted" are dropped.
- Science verifies the claim shown, with regime and evidence fit for it, not a badge on a solver.
- The root change is written as a delta; mechanisms from the research are candidate routes for their owners.
- Second round: a bet is also promoted when it extends the attainable picture, not only when it saves time; the sequence carries one owner-chosen visual ambition; H3 covers shared edits and shot-local exceptions in every department; acceptance tests of bets are conditional on their promotion; rigging has one owner; the hero proof uses today's tools. Conceded by the critic: guided finals as the default for art-directed simulation; generated operator tests; keeping the bets listed.
