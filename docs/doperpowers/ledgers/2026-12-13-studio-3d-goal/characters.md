# Characters at animation-studio level: rigs, deformation, and where acting comes from

Research report, 2026-12-12. Scope: (a) what feature-quality rig evaluation and deformation contain, (b) where acting-quality motion can come from with no human animator, (c) which foundations an acting phase needs that are costly to retrofit.

## How to read this report

Evidence labels used on every substantive claim:

- **[D] demonstrated**: shipped in a released product or library with documentation, used in a named production as stated by the studio itself, or released code/weights with reported results.
- **[C] claimed**: vendor marketing, self-reported benchmark numbers in a paper without independent replication, or an announced but unreleased capability.
- **[S] secondary**: the claim comes from a trade article or a summary rather than the primary source; treat as weak.

Dates are publication or release dates. Where a paper's numbers are self-reported (almost all research), it is [C] for the number even when the code is released [D].

Method note: the first part of the research (OpenUSD/OpenExec changelogs, Houdini, MetaHuman, auto-rigging, text-to-motion repositories) used WebSearch and a page fetcher; the session's WebSearch budget ran out partway, and the remainder (audio-driven face, video-to-motion, commercial services, studio publications, gesture, physics, cloth/hair solvers, retargeting, VLM-as-judge, AOUSD, Blender, Maya, UE 5.8 verification) used Exa search and fetch. No search query named the project or its owner.

---

## 1. Rig evaluation at feature level

### 1.1 What all of them share

Every production rig system examined evaluates a **directed acyclic dataflow graph of typed, side-effect-free computations** over transforms, scalars and point arrays, with caching and invalidation, compiled from an authoring representation into a separate evaluation structure that is scheduled in parallel. The differences are in where the graph lives, how it is authored, and what runs on the GPU.

| System | Graph model | Status |
|---|---|---|
| Pixar Presto Execution System | "exec network": DAG of named computations on scene objects, value-driven (pull) with automatic caching and sparse invalidation; callbacks must be stateless and side-effect free; scales to "hundreds of thousands or even millions of nodes" | In-house; open-sourced as OpenExec (below) [D] ([OpenExec intro](https://openusd.org/dev/intro_to_openexec.html)) |
| DreamWorks LibEE (Premo) | Multithreaded dependency graph built from the start for parallel character evaluation (DigiPro 2012); LibEE 2 (DigiPro 2018) splits an authoring graph from an evaluation graph, reporting 100x faster authoring edits; two levels of parallelism: internally threaded nodes and parallel node groups | In-house, published [D for production use as stated by DreamWorks] ([LibEE 2 talk](https://research.dreamworks.com/wp-content/uploads/2018/08/talk_libee2-Edited.pdf), [highly parallel rigs](https://research.dreamworks.com/wp-content/uploads/2018/07/highly_parallel_characters-Edited.pdf)) |
| Maya | Dependency graph; Evaluation Manager builds an evaluation graph for parallel evaluation; Cached Playback caches evaluated results in the background; GPU Override runs the tail deformer chain in OpenCL (threshold `MAYA_OPENCL_DEFORMER_MIN_VERTS`) | Shipping [D] ([Cached Playback 2026 white paper](https://damassets.autodesk.net/content/dam/autodesk/www/html/maya-cached-playback/2026/MayaCachedPlaybackWhitePaper.pdf), [Using Parallel Maya](https://damassets.autodesk.net/content/dam/autodesk/www/html/using-parallel-maya/2024/UsingParallelMaya.html)) |
| Bifrost rigging | Compiled visual-programming graph; Rigging Module Framework (modules encapsulate structure and behaviour) since Maya 2026.1 / Bifrost 2.14 | Shipping, young; broke compatibility with its experimental predecessors [D] ([Autodesk What's New 2026.1](https://help.autodesk.com/cloudhelp/2026/ENU/Maya-WhatsNew/files/GUID-1721E613-94C8-4339-930D-9EE5670D06E9.htm)) |
| Houdini APEX / KineFX | APEX ("All-Purpose EXecution") graphs; "the structure of a graph is represented as geometry"; extensible type system ("procedural VOPs with support for more types"); rig logic assembled in SOPs and evaluated only when invoked ("delayed evaluation") | Shipping; H21 (Aug 2025) declared KineFX production-ready [S]; H22 (July 2026) adds parallel rig evaluation, animation caching, rig inversion improvements, and an APEX Animate LOP that is "a Hydra scene index plugin for render-time evaluation and deformation of APEX characters" (beta) [D] ([APEX graph basics](https://www.sidefx.com/docs/houdini/character/kinefx/apexgraphbasics.html), [H22 KineFX news](https://www.sidefx.com/docs/houdini/news/22/kinefx.html)) |
| Unreal Control Rig | A compiled rig VM executing forward-solve and backward-solve (inversion) events; UE 5.8 (23 June 2026) moved Control Rig Physics to beta, added Control Rig Dynamics (particle solver "five times the speed"), and experimental Direct Mesh Controls ("inspired by workflows from some of the biggest feature animation studios"); UE 5.8 is "the last planned major Unreal Engine 5 release" before UE6 | Shipping [D] ([UE 5.8 announcement](https://www.unrealengine.com/news/unreal-engine-5-8-is-now-available)); the forward/backward-solve description is from product knowledge, not re-verified this session |
| Blender | Dependency graph with constraints/drivers; slotted actions landed in 4.4 as phase one of layered animation; 5.0 (18 Nov 2025) added a Geometry Attribute constraint that samples matrices from geometry nodes; 5.1 (17 Mar 2026) made action evaluation ~2.3x and shape-key evaluation up to ~4x faster; 5.2 LTS and 5.3 are incremental | Shipping; true multi-layer animation still not exposed [D] ([5.0 notes](https://developer.blender.org/docs/release_notes/5.0/animation_rigging/), [5.1 notes](https://developer.blender.org/docs/release_notes/5.1/animation_rigging/), [5.3 notes](https://developer.blender.org/docs/release_notes/5.3/animation_rigging/)) |
| Disney Animation | Maya-based rigs; 2019 talk: on an optimized rig, Maya parallel evaluation gave 4.4x over the DG and GPU deformation a further 1.7x, but the original rig "was not structured for GPU deformation" and gained nothing | Published [D] ([Kahwaty 2019](https://media.disneyanimation.com/technology/publications/2019/RealTimeRigManip.pdf)) |

The common shape is therefore: **controls (animation variables, "avars") at the top; a transform/constraint/solver layer over a joint hierarchy; a deformer stack over point arrays; optional inversion from joints back to controls.** UsdSkel, glTF skins and FBX carry only the *output* of the middle layer plus linear blendshapes (Section 3).

### 1.2 Presto, OpenExec, and their state in OpenUSD (verified against the OpenUSD changelog)

What OpenExec is, per Pixar's documentation: the open-sourcing and redesign of the Presto Execution System, which in Presto supports "character rigging, direct manipulation, transform hierarchy computation, attribute inheritance chains, dataflow connections, bounding volume calculation, constraint target computation". It is explicitly **not a rigging system**: Presto's rigging stack is (1) the execution system, (2) a rigging object model on top, (3) a library of deformers and rigging primitives; OpenExec provides only (1). Computations cannot change stage topology, are registered in C++ only, callbacks must be stateless, and batching value requests is required for performance ([OpenExec intro, docs at 27.02-dev](https://openusd.org/dev/intro_to_openexec.html)).

Release history from the [OpenUSD CHANGELOG (release branch)](https://github.com/PixarAnimationStudios/OpenUSD/blob/release/CHANGELOG.md) and [dev branch](https://raw.githubusercontent.com/PixarAnimationStudios/OpenUSD/dev/CHANGELOG.md) [D]:

| Release | Date | OpenExec content |
|---|---|---|
| 25.08 | 2025-07-31 | "OpenExec preview release": computation-definition DSL, client request API, compilation/scheduling/evaluation with caching and sparse invalidation |
| 25.11 | 2025-10-24 | Plugin attribute computations; new input parameters (connection-targeted objects, metadata, constants); preliminary cycle detection |
| 26.03 | 2026-02-24 | `IrFkController` schema, "the beginnings of invertible rigging... extremely limited and not for production use"; cycle handling no longer aborts. Same release: a vertex-shader UsdSkel skinning prototype in Storm |
| 26.05 | 2026-04-24 | `ExecIrControllerBuilder`, `ExecUsdSystem::ComputeWithOverrides`, attribute expressions |
| 26.08 | 2026-07-20 | "OpenExec invertible rigs support": `IrJointScope`, `IrFkController`, `IrSwitchController`; example usdview plugin; single-connection dataflow; `usdExecImaging` scene index overlaying exec-computed transforms in Hydra (behind an env var) |
| 26.11 / 26.11.1 | 2026-10-20 / 10-21 | Restricts pointer result types; UsdImaging no longer loads OpenExec unless the env var is set |

Pixar's own invertible-rigs example page says the example rig is "a toy version", "isn't wired up to pose any geometry", and is "not yet ready for production use" [D] ([OpenExec invertible rigs example](https://openusd.org/release/api/md_examples_2_r_e_a_d_m_e.html)). So as of December 2026, OpenUSD ships an execution engine and FK/switch controllers, **no deformers, no IK, no skinning through exec**. One third-party project (usdRig / RigExec, MIT, "an early AI-generated prototype") builds FK/IK/spline IK, skinning, blendshapes, lattices, delta mush and Vulkan GPU deformation and cloth on OpenExec from OpenUSD 26.08 [C] ([usdRig](https://github.com/usdCharacter/usdRig)).

In Presto itself, published capabilities include ML posing (a production realization of the SIGGRAPH Asia 2023 neural IK paper, shown on Buzz Lightyear), invertible rigs ("each rig component can run bi-directionally"), and interactive motion blur, shown at SIGGRAPH Asia 2024 Real-Time Live [D as a live demo] ([SIGGRAPH history](https://history.siggraph.org/experience/whats-new-in-pixars-presto-ml-posing-invertible-rigs-and-interactive-motion-blur-by-kanyuk-moon-brown-and-goerner/)). Pixar's 2026 face-rigging talk (Hoppers) describes curvenets (curve-based rigging that separates controllers from the deforming surface), a Profile Mover deformer, and weight solves as a pre-factored sparse linear system [D] ([Talbot, Sheffler, de Goes 2026](https://research.pixar.com/docs/2026.SiggraphTalks.TSG.pdf)).

Note the tension in USD's own documentation: UsdSkel's introduction still says rigging and execution behaviours "are beyond the scope of USD's core concerns" ([UsdSkel intro](https://openusd.org/release/api/_usd_skel__intro.html)), while OpenExec now exists to bring exactly that. The AOUSD formed a Characters, Motion and Interactivity interest group (charter effective 2 March 2026, announced 25 March 2026); interest groups "cannot develop, propose or publish any normative documents"; its charter covers posing, pose-driven deformation, "rig nodes... but not implementation details", and portable evaluation, with a progress review in March 2027 [D] ([charter](https://aousd.org/wp-content/uploads/sites/28/2026/03/26.03.02-AOUSD-Characters-Motion-and-Interactivity-Interest-Group-Charter-Approved-1.pdf), [press release](https://www.linuxfoundation.org/press/aousd_prmarch2026)). A portable procedural rig standard is therefore at least a year away.

### 1.3 GPU evaluation of production rigs today

The consistent pattern is **controls, constraints and skeleton on the CPU (small, branchy, sequential), deformer chains on the GPU (large, data-parallel)**, and the rig must be *structured* for this:

- Maya GPU Override: tail deformer chain on OpenCL; Autodesk says GPU use "may require some rig re-engineering" [D] (Cached Playback 2026 white paper, above).
- Disney (2019): GPU gave nothing until the rig was restructured [D] (above).
- Animal Logic "Bond" (SIGGRAPH Talks 2020): USD-integrated hybrid CPU/GPU deformation in CUDA, ~11% faster than Maya's OpenCL evaluator [D as a published production system] ([Baillet 2020](https://history.siggraph.org/wp-content/uploads/2022/08/2020-Talks-Baillet_Bond_-USD-Integrated-Hybrid-CPU-GPU-Deformation-System.pdf)).
- Framestore (SIGGRAPH Talks, 10 Aug 2025): proprietary deformers moved to the GPU including BVH construction, with CPU/GPU outputs matching; used for Toothless (~200K vertices) on How to Train Your Dragon and The Gorge; GPU rigs removed the need for low-resolution proxy rigs and cut rig development time by 10% [D, abstract-level] ([ACM](https://doi.org/10.1145/3721239.3734131)).
- Houdini 22 ships a production frog rig with "real-time CUDA deformers" and FACS face rig "with wrinkle deformation" as samples [C, vendor page] ([H22 characters](https://www.sidefx.com/products/whats-new-in-h22/characters/)).
- MetaHuman RigLogic is CPU, SIMD (AVX) dense-block matrix evaluation; per-platform FP16; UE 5.8 adds "joints-only ML rigs" in RigLogic [D] ([RigLogic white paper](https://cdn2.unrealengine.com/rig-logic-whitepaper-v2-5c9f23f7e210.pdf), [MetaHuman 5.8 notes](https://dev.epicgames.com/documentation/metahuman/metahuman-5-8-release-notes-in-unreal-engine?lang=en-US)).

### What this implies for the goal

1. The engine's existing model (a closed dataflow of pure computations, evaluated per frame, frame a pure function of package and time) is **structurally the same model** as Presto exec, LibEE, APEX and OpenExec. A feature rig fits as a set of first-class node kinds in that IR; no second evaluation paradigm is needed. This is the single most useful finding for the architecture: "rig as general evaluated graph" costs little now and a great deal later.
2. OpenExec is a **reference design, not a runtime** for this engine: it is CPU-only, C++-registration-only, tied to a live `UsdStage`, and ships no deformers. Linking it would add a second evaluator next to the engine's own. Its concepts (named computations on providers, static input dependencies, batched value requests, invertible controllers) are worth copying; its code is not on the critical path.
3. Split rig evaluation by the industry pattern: control/constraint/skeleton evaluation in the frame-description stage (CPU, tiny data), deformer chain as GPU passes in the engine's own GPU layer. Studios report that GPU benefit depends on rig structure; an engine that defines the node library can enforce GPU-friendly structure from day one, which studios retrofitting Maya rigs cannot.
4. Invertibility (joints to controls) is needed for the acting phase (Section 5), and every modern system has it (Presto invertible rigs, Control Rig backward solve, Houdini rig inversion). In this engine it belongs in the Python builder (build time), so the package stays closed.

### Open unknowns that need an experiment

- Cost of evaluating a feature-class rig per frame inside the engine at 4K60 render cadence, including subframe shutter steps: controls+skeleton on CPU and a 200K-vertex skin/corrective/delta-mush chain on GPU. Expectation (unmeasured) is a small fraction of render time; the experiment is a synthetic rig in the GPU layer timed on both backends.
- Whether OpenExec's invertible-controller math is reusable for the builder's inversion solves, or simpler to reimplement.

---

## 2. Deformation quality

### 2.1 Skinning beyond linear blend skinning

| Method | What it fixes | Cost / status |
|---|---|---|
| Linear blend skinning (LBS) | baseline; "elbow collapse" and "candy wrapper" volume loss | universal |
| Dual-quaternion skinning (DQS) | removes candy wrapper and collapse; introduces joint bulging; rigid joints only unless the two-phase variant handles scale/shear | universal in DCCs; in UsdSkel as GPU and CPU computation since 23.02 [D] ([Kavan et al. 2008](https://users.cs.utah.edu/~ladislav/kavan08geometric/kavan08geometric.pdf); OpenUSD changelog) |
| Optimized centres of rotation (CoR, Le & Hodgins, SIGGRAPH 2016) | precomputes a per-vertex centre of rotation from rest pose and weights; removes LBS artifacts and reduces DQS bulging; runtime is "one LBS step on CoRs followed by one quaternion blending step"; same inputs as LBS | [D as paper] ([paper](https://studios.disneyresearch.com/wp-content/uploads/2020/04/Real-time-Skeletal-Skinning-with-Optimized-Centers-of-Rotation.pdf)) |
| Delta Mush (Rhythm & Hues, 2014) | smooth then re-add rest-pose detail; near "rigid bind" authoring; iterative so costly | "widely used in industry" per the DDM paper [D] |
| Direct Delta Mush (Le & Lewis, SIGGRAPH 2019) | direct (non-iterative) form of delta mush at roughly LBS cost (about 1.4-2.2x LBS per vertex in their table); 2-10x more weights; explicit bend/twist separation and skin sliding; no collision, secondary motion or volume preservation; "has not been incorporated in real game engines" (2019) | [D as paper] ([paper](https://binh.graphics/papers/2019s-DDM/Direct_Delta_Mush_and_Variants.pdf)) |

### 2.2 Correctives and pose-space shapes

Feature rigs rely on **pose-space deformation**: sculpted corrective shapes triggered by joint angles or by combinations of other shapes (Lewis et al., SIGGRAPH 2000, from general knowledge), commonly interpolated with RBFs and twist/swing decomposition. MetaHuman's face rig quantifies the scale: "around 800 joints and more than 200 controls for expressions, complemented with 1,000+ corrective expressions"; correctives exist because combined expressions "multiply" deformations; the number of combinations grows exponentially so only important ones are authored [D] ([RigLogic white paper](https://cdn2.unrealengine.com/rig-logic-whitepaper-v2-5c9f23f7e210.pdf)). RigLogic's rig-system flags list joints, blend shapes, animated maps, ML, RBF and twist-swing as the evaluated subsystems (MetaHuman 5.8 notes, above).

### 2.3 Wraps, cages, lattices, curve-based rigging

Wrap/cage deformers bind a dense render mesh to a lighter driven mesh; lattices give coarse volumetric shaping; Pixar's curvenets are a curve-network layer that is posed by "any preexisting rigging techniques such as skinning and sculpting" and propagated to the surface by the Profile Mover [D] (Pixar 2026 talk, above). Houdini 22's "surface deform" component binds static geometry to a skinned surface; delta mush and joint-rotate correctives are rig components [D] (H22 KineFX news).

### 2.4 Muscle and tissue

- Ziva VFX (FEM muscle/fat/skin with ML-accelerated real-time variant) was discontinued by Unity; reports say January 2024, with an exclusive licence held by DNEG [S] ([CG Channel on AdonisFX 2.0, March 2026](https://www.cgchannel.com/2026/03/is-adonisfx-2-0-the-new-ziva-vfx/)). AdonisFX 2.0 (Maya, now Houdini) is a commercial successor [C].
- Houdini: the H21 test character Otto has "anatomically-correct muscle and skeletal bone geometry"; Houdini's muscle and tissue tools are FEM/Vellum based [D] (H21 KineFX news).
- Wētā FX BodyOpt 2.0 (SIGGRAPH Talks, 10 Aug 2025): a learned mesh-CNN predicts skin from pose plus measured muscle strains, then an XPBD neo-Hookean tetrahedral solver adds secondary dynamics on top, with the learned shape as the rest state; it is "the default method for handling digi-doubles at WetaFX" [D as studio statement] ([ACM](https://dl.acm.org/doi/abs/10.1145/3721239.3734097)). This is the clearest published feature-VFX recipe: **learned quasi-static deformation (a pure function of pose) plus a thin baked dynamics layer**.

### 2.5 ML deformers approximating heavy rigs

- DreamWorks (SIGGRAPH 2018): linear part from the skeleton, nonlinear residual from a network; 5-10x less deformation time on lead-character production rigs, real time on a CPU-only mobile device [D as paper, C for numbers] ([Bailey et al.](https://research.dreamworks.com/wp-content/uploads/2018/08/Rig_Approximation-Edited.pdf)).
- Pixar FaceBaker (SIGGRAPH Talks 2020): ML approximation of facial rigs to cut rig computation, extend character longevity and port proprietary rigs to other platforms [D as talk] ([SIGGRAPH history](https://history.siggraph.org/learning/facebaker-baking-character-facial-rigs-with-machine-learning-by-radzihovsky-goes-and-meyer/)).
- Golaem (DigiPro 2024): ML deformer for crowds, 5-10x rig speed-up and portability [D as paper] ([arXiv 2406.09783](https://arxiv.org/pdf/2406.09783)).
- Unreal ML Deformer (Neural Morph Model): trained on randomized poses exported from Maya as Alembic; outputs compressed morph targets whose weights a small network predicts from bone rotations/curves; CPU inference [D] ([Epic docs](https://dev.epicgames.com/documentation/unreal-engine/ml-deformer-framework-in-unreal-engine?lang=en-US)).
- Practitioners at SIGGRAPH 2025 described ML deformers as lightweight posing proxies, with the caveat that every rig or skeleton change needs retraining [S] (3DVF coverage).

### 2.6 Subdivision-surface characters

Feature characters are Catmull-Clark subdivision surfaces: deformers run on the control cage and the limit surface is evaluated afterwards; OpenSubdiv is built for "drawing deforming surfaces with static topology" [D] ([Pixar technology libraries](https://www.pixar.com/technology-libraries)). Consequence: the deformer chain targets the cage, so cage-level point counts (tens of thousands) not render tessellation set the deformation cost.

### 2.7 Collision-aware skin

Geometric skinning methods do not handle self-collision (DDM paper, above). Studios add an explicit step: Disney's Moana 2 mudskippers used "an additional simulation step to deform the skinned character meshes to resolve contact" [D, event listing] ([Disney Animation SIGGRAPH 2025](https://disneyanimation.com/events/siggraph-2025/)); BodyOpt's XPBD layer plays this role for digi-doubles.

### 2.8 Facial rigs

What a studio face rig contains, from published sources:

- **FACS-based control layer** (MetaHuman: 200+ expression controls, GUI-to-raw control mapping), **joints and/or blendshapes** driven by linear functions of controls, **corrective expressions** for combinations, **animated maps** (wrinkle and blood-flow multipliers fed to shaders), **LODs**, all split into DNA layers: Descriptor, Definition (names, hierarchy, bind pose), Behavior (controls to joints/blendshapes/maps) and Geometry (mesh, skin weights, blendshape deltas). Behavior and Geometry are independent, so one rig behaviour can drive differently shaped heads [D] (RigLogic white paper).
- **Anatomical alternatives**: Wētā's APFS / "Animatomy" (SIGGRAPH Asia 2022) replaced FACS blendshapes with ~178 muscle-fibre curves whose length changes feed a network; used on 15+ characters and 3,000+ performances in Avatar: The Way of Water [D, S for the counts] ([fxguide](https://www.fxguide.com/fxfeatured/exclusive-joe-letteri-discusses-weta-fxs-new-facial-pipeline-on-avatar-2/)). Pixar uses curvenets and Profile Movers (above).
- **Open formats**: MetaHuman 5.8 released OpenRigLogic (RigLogic plus the DNA reader/writer, C++ with Python bindings) under the MIT licence; `5.8` branch "Production-Ready" [D] ([OpenRigLogic](https://github.com/EpicGames/OpenRigLogic), [MetaHuman 5.8 notes](https://dev.epicgames.com/documentation/metahuman/metahuman-5-8-release-notes-in-unreal-engine?lang=en-US)). Mesh to MetaHuman now conforms both head and body of any-topology humanoid meshes to the MetaHuman topology and rig (humanoids only) [D].
- **Face control vocabularies for interchange**: ARKit's 52 blendshapes (Audio2Face's solve target), MHR's 72 "artist-sculpted, sparse semantic blendshape weights that follow FACS" ([MHR](https://github.com/facebookresearch/MHR)), MetaHuman's control set, Khronos' planned `KHR_character` "expressions" extension (Section 3).

### 2.9 Groom

Production hair is curves: a groom of tens of thousands to millions of render strands, a smaller set of simulated guides, and interpolation of render strands from guides, with clumping and per-region constraints. Published pipeline evidence: Untold Studios' FMX 2025 talk describes guides wrapped to animation, preroll, intersection fixes, VEX-initialized pin/glue/bend constraints, ~30 min per 100 frames, and a 100-million-point groom needing 45 GB to unpack [D as a talk] ([video](https://www.youtube.com/watch?v=381Bveq2vak)). Disney's Moana 2 talk: hair and cloth "choreographed" by categorizing performances, drawovers, per-condition rig variants (wet, underwater, wind strengths), sequence-level wind tags, multiple passes guided by sculpted goal shapes and post-sim fixes; Moana appears in 1,000+ shots [D] ([ACM](https://dl.acm.org/doi/abs/10.1145/3721239.3734105)). Pixar is reported to have moved hair into its cloth simulator Fizt with two-way cloth coupling for Toy Story 5 [S, an engineer's profile]. MetaHuman 5.8 adds Dataflow nodes that build a skeleton from hair guide curves, i.e. a joint-driven groom for real time [D].

### 2.10 Character cloth

- Pixar tailors garments in its C3D system (3D-first, with separate simulation and render meshes) and simulates with Fizt; the 2025 "blended UVs" work lets draping transition smoothly to prescribed stylized 3D forms; used on Inside Out 2 and Elio [D] ([Pixar 2025](https://research.pixar.com/docs/2025.SiggraphTalks.CdGWE.pdf)).
- Wētā (SIGGRAPH Talks 2025, "How We Aped It"): asset-centric CFX, costume collections merged into one solve, configurable animation preroll from a default pose, shot overrides applied hierarchically so upstream changes re-run automatically; thousands of shots with a handful of TDs [D] ([SIGGRAPH history](https://history.siggraph.org/learning/how-we-aped-it-thousands-of-shots-and-character-simulations-with-only-a-handful-of-tds-by-haryono-merlo-johnston-and-hawker/)).
- Fast robust GPU solvers now exist for baking: Vertex Block Descent (2024), Offset Geometric Contact (SIGGRAPH 2025; guaranteed penetration-free codimensional contact; cloth on a body at 15.6K vertices in 1.2 ms per step on an RTX 4090; 343x faster than GPU IPC in their test), Augmented VBD (2025), Stable Cosserat Rods (2025; 1.4M-vertex hair at 7 ms per frame excluding collisions), all in NVIDIA Warp/Newton (`SolverVBD` experimental) [D as papers/code, C for numbers] ([OGC](https://www.cemyuksel.com/research/papers/Offset_Geometric_Contact-SIGGRAPH2025.pdf), [AVBD](https://dl.acm.org/doi/10.1145/3731195), [Cosserat](https://doi.org/10.1145/3721238.3730618), [Newton VBD](https://newton-physics.github.io/newton/latest/solvers/vbd.html)).

### What this implies for the goal

1. "Feature-quality deformation" concretely means a **deformer stack** per character: skinning (LBS/DQS/CoR or DDM), pose-space correctives (RBF/twist-swing drivers), wrap/cage/surface-bind, delta mush, optional learned quasi-static correction, then subdivision; plus a face system of FACS controls driving joints, blendshapes and animated wrinkle maps with combination correctives. Each is a pure function of the pose, so it can be evaluated per frame in the package. The engine needs these as GPU node kinds; the specific algorithms can be added incrementally.
2. **Only the dynamic layers are stateful**: cloth, hair, flesh jiggle/secondary dynamics, contact resolution between characters. These must be baked per shot, and they depend on the animation (Section 5, F). BodyOpt's split (learned quasi-static, baked dynamics on top) is the template.
3. Storage arithmetic favours procedural deformation: a 200K-vertex character baked as float positions is 2.4 MB per frame, 144 MB per second at 60 fps, before shutter substeps; the controls that generate it are a few kilobytes per frame. Baking only dynamics (stored as offsets from the skinned result, compressible) keeps packages tractable.
4. Since no animator fixes shots, the cloth/hair pipeline must be the Wētā-style procedural kind (preroll, collections, overrides re-applied automatically) with penetration-free solvers (OGC/VBD class) and mechanical validation of the result, not the Disney-style drawover-and-pass loop.

### Open unknowns that need an experiment

- Whether DDM or CoR plus a learned corrective reaches acceptable quality on stylized (Kurzgesagt- or Pixar-like) proportions without hand-sculpted correctives, judged on renders.
- Determinism of GPU ML-deformer inference across runs on the same host (needed for the engine's same-host bit identity).
- Robustness of OGC/VBD-class solvers on long automated shot batches with no human fixes: failure rate and how failures can be detected mechanically.

---

## 3. Portable rig and motion representations

### 3.1 What each format can and cannot express

| Format | Expresses | Does not express |
|---|---|---|
| **UsdSkel** | Skeleton (joint names, rest and bind transforms), joint animation as time-sampled translations/rotations/scales, blendshapes with inbetweens, blendshape weight animation, skinning weights with LBS or DQS (DQS since 23.02), instancing for crowds | Controls, constraints, IK, solvers, correctives driven by pose, deformer stacks, wraps, animated maps; by its own statement "general rigging and execution behaviors" are out of scope ([UsdSkel intro](https://openusd.org/release/api/_usd_skel__intro.html)) [D] |
| **glTF 2.0** | Skins (joints, inverse bind matrices, LBS), morph targets, keyframe animation | Rigs, DQS, constraints; Khronos plans `KHR_character`, a skeleton/rig layer ("biped classification, bindpose storage, and joint remapping"), "expressions" across morph targets/joints/textures, VRM-derived springbones; RC proposal September 2026, ratification target December 2026, animation and secondary animation in 2027 [C, planned] ([Khronos SIGGRAPH 2026 deck](https://www.khronos.org/assets/uploads/developers/presentations/glTF_2_1_and_Beyond_-_SIGGRAPH_Jul26.pdf)) |
| **FBX** | Skeletons, skin clusters, blendshapes, baked animation; the de facto exchange for mocap and generated motion (Flow Studio, Move, Cartwheel all export it) | Portable rig logic; "any deformers or constraints that are not supported by the export file format chosen will not be preserved" (Flow Studio docs) [D] |
| **SMPL / SMPL-X family** | Parametric body (shape betas, pose, hands, jaw/expressions in SMPL-X); the lingua franca of research motion datasets and capture models | Production topology, correctives beyond its pose blendshapes, stylized bodies |
| **MHR (Meta, Nov 2025)** | Parametric body decoupling skeleton from surface: 45 identity, 204 pose (joint angles and scalings), 72 FACS-like expression parameters; neural pose correctives; 7 LODs; FBX/GLB export; SMPL conversion; output space of SAM 3D Body [D] ([MHR](https://github.com/facebookresearch/MHR)) | USD not mentioned; licence not stated on the page |
| **SOMA / SOMA-X (NVIDIA, 2026)** | A canonical body/hand representation that maps MHR, Anny, SMPL/SMPL-H/SMPL-X and its own identities onto one topology and rig (77-joint body skeleton in Kimodo); Warp skinning; USD/NPZ I/O; Apache-2.0 [D] ([SOMA-X](https://github.com/NVlabs/SOMA-X)) | Face not mentioned |
| **MetaHuman DNA** | Full face rig behaviour and geometry (above); reader/writer and evaluator open under MIT since 5.8 [D] | Body rig logic beyond the MetaHuman body; humanoid only |
| **OpenExec schemas** | Computation registration; FK and switch invertible controllers | Not a rig interchange format yet; no deformers (Section 1.2) |

No portable procedural rig standard exists as of December 2026: AOUSD's CMI group is explicitly pre-normative until at least March 2027, and Khronos' first character extensions target skeleton classification and remapping, not rig logic.

### 3.2 Automatic rigging and skinning (2025-2026)

- UniRig (April 2025), RigAnything (Feb 2025), Puppeteer, MagicArticulate and SkinTokens/TokenRig (Feb 2026, ACM TOG; self-reported 98-133% skinning accuracy gains) are autoregressive skeleton-plus-weights predictors [C for metrics] ([UniRig](https://arxiv.org/abs/2504.12451), [SkinTokens](https://arxiv.org/abs/2602.04805)).
- The most decision-relevant evidence is TailorRig's blind study (arXiv 2611.02902, Nov 2026): 50 in-the-wild assets, 5 professional technical artists, 1-5 scale (5 = production-ready), with expert-estimated repair time to production standard: Pinocchio 2.23 / 3.48 h, Puppeteer 2.98 / 2.70 h, UniRig 3.37 / 1.38 h, TailorRig 4.56 / 0.80 h [C, self-reported but blind and with ICC 0.95] ([TailorRig](https://arxiv.org/html/2611.02902v2)). Even the best auto-rig still needs about an hour of expert repair per asset.
- SPRig (Feb 2026) finds temporal instability under animation is "a general weakness of SOTA static models" [C] ([SPRig](https://arxiv.org/html/2602.12740v1)); PIS (Dec 2026) refines UniRig weights, cutting fragility 19% and ARAP energy 23% [C] ([PIS](https://arxiv.org/html/2612.10443)).
- ViPS (Apr 2026) learns a per-mesh *pose space* (valid joint configurations, avoiding hyperextension and self-intersection) for auto-rigged meshes by distilling a video diffusion model [C] ([ViPS](https://arxiv.org/abs/2604.17623)).
- Commercial conforming is the reliable route for humans: Mesh to MetaHuman maps any-topology humanoid meshes onto a production face/body rig [D].
- Houdini 22 previews MCP-driven AI agents in KineFX rigging [S] and an APEX Script AI-assisted coding preview [C].

### What this implies for the goal

1. The portable layer that exists is **skeleton plus linear blendshapes plus baked joint animation** (UsdSkel/glTF/FBX). It is adequate as an *import* format for motion clips and simple characters, and as an *export/interchange* of baked output, but it cannot carry the feature rig. The engine's rig must be its own node graph; imported characters get "promoted" by building a rig over the imported skeleton.
2. "Rigs from outside without a human rigger" is reliable today only for **humanoids conformed to a known template** (MetaHuman via Mesh to MetaHuman and OpenRigLogic; SMPL-X/MHR/SOMA families). Arbitrary generated characters can be auto-rigged, but blind expert ratings put the best at roughly "needs an hour of repair"; the engine's agents would have to do that repair, with rendered pose tests as their evidence.
3. A canonical humanoid representation (SOMA-like unification over SMPL-X/MHR/MetaHuman) is the natural hub for motion assets; Section 5 C.

### Open unknowns that need an experiment

- Can an authoring agent with rendered range-of-motion tests and mechanical checks (self-intersection, weight bleeding, joint limits) repair an auto-rig to the quality a technical artist would accept? This is the experiment that decides whether non-template characters are in scope.
- Whether the DNA behaviour layer (OpenRigLogic) can drive non-MetaHuman stylized heads acceptably via its geometry-independence.

---

## 4. Where acting comes from without animators (the later phase)

### 4.1 Text-to-motion and controllable motion generation

| Model | Date | Facts | Label |
|---|---|---|---|
| HY-Motion 1.0 (Tencent) | 29 Dec 2025 | 1.0B DiT flow matching; 3,000 h pretraining, 400 h curated fine-tune, RLHF; **SMPL-H 22 joints without hands**; listed limitations: non-humanoids, "complex emotions", objects/scenes, multi-person, loops; human ratings 3.43/5 quality vs 2.79-3.11 for prior open models | weights released [D]; ratings [C] ([paper](https://arxiv.org/html/2512.23464), [repo](https://github.com/Tencent-Hunyuan/HY-Motion-1.0)) |
| Kimodo (NVIDIA) | 16 Mar 2026, checkpoints to Oct 2026 | Kinematic diffusion on 700 h optical mocap (Bones Rigplay, 170 subjects); text plus full-body keyframes, sparse joint constraints, 2D waypoints and paths; **body only, no fingers**, no face; 2-5 s per motion on an RTX 3090; designed for offline authoring | code Apache-2.0, checkpoints NVIDIA Open Model [D]; no perceptual study [C] ([paper](https://arxiv.org/html/2603.15546), [repo](https://github.com/nv-tlabs/kimodo)) |
| Cartwheel Swing (Sketch, Edit, Choreo, Interactive) | API March 2026 | Claims "the largest, highest-quality motion dataset ever assembled"; Choreo: "faces, fingers, multi-character"; exports FBX/glTF/USD/BVH/Maya; API, MCP for agents, retargeter "Cartographer" | vendor [C] ([Swing](https://getcartwheel.com/model/swing), [API post](https://getcartwheel.com/blog/api-announcement)) |
| Maya MotionMaker | Maya 2026.1 (2025) to 2027.2 (July 2026) | Live-inference network for locomotion and actions from keyframes/paths; humans, dogs, horses; 2027.2 trains on the studio's own rigs and data locally; output is ordinary keys refined on animation layers | shipping [D]; quality for locomotion/blocking per reviewers [S] ([Autodesk blog, 27 Jul 2026](https://blogs.autodesk.com/media-and-entertainment/2026/07/27/whats-next-for-animation-in-autodesk-maya/)) |

Measured gaps: in-the-wild research (VideoMDM, June 2026) shows 3D priors can be trained from 2D video poses, nearly matching fully 3D-supervised MDM on HumanML3D (FID 0.88 vs 0.54) [C] ([VideoMDM](https://arxiv.org/abs/2606.13364)), which matters because video is far more plentiful than mocap.

### 4.2 Generative keyframing and in-betweening (what studios actually build)

- Disney Research "Generative Motion Rig" (SIGGRAPH Talks, July 2026): a Blender plugin over a generative motion model (ML-Poser neural IK plus an Implicit Bézier Motion Model betweener); artists author with sparse poses, handles on "neural motion curves", window lengths and noise; a professional made a 22-second two-character chase in under two days; motion is stored in a **generative layer and a traditional layer** that can be blended; stated limits: "out-of-distribution movements, such as non-physical dynamics and more stylized animations", constraint stability, and "scaling to more complex rigs and different character morphologies" [D as talk] ([paper](https://studios.disneyresearch.com/app/uploads/2026/07/A-Generative-Motion-Rig-for-Artist-Driven-Motion-Authoring-Paper.pdf)).
- Disney Research "Cartoon Motion Model" (SIGGRAPH Asia, 30 Nov 2026): a human mocap prior (~40 h) adapted with ~8 h of hand-animated feature data across 8 characters (most 10-25 minutes each) via a last-layer ControlNet, with spectral inpainting that keeps low-frequency content from a driving clip and generates high-frequency "style"; exaggeration parameter; retargets human performances to stylized characters [D as paper] ([ACM](https://acm-stag.literatumonline.com/doi/full/10.1145/3829340.3842315)).
- Animaj (SIGGRAPH 2026): learned in-betweening from block poses trained on 8.5 h of one character's hand-keyed animation; in Maya, two animators finished 70.2 s of in-betweens in 83 min vs 289 min manual (3.5x), "only minor retakes"; per-character model; in production on Pocoyo and Maya the Bee [D as paper and studio claim] ([ACM](https://dl.acm.org/doi/full/10.1145/3799902.3811157)).
- Pixar Presto ML posing (neural IK) [D, 2024 demo].

### 4.3 Audio-driven facial animation

- NVIDIA Audio2Face-3D, open-sourced 24 Sep 2025: SDK (MIT), training framework (Apache-2.0), regression v2.3 and diffusion v3.0 models (NVIDIA Open Model licence), Audio2Emotion; outputs skin, jaw, tongue and eyeball motion, solved to ARKit blendshapes or other rigs; the paper's own limitations: noisy audio fails; upper face and eyes are "simple and fail to capture the semantic context" because of the short audio window; no natural idle or listening motion [D] ([NVIDIA blog](https://developer.nvidia.com/blog/nvidia-open-sources-audio2face-animation-model/), [paper](https://arxiv.org/html/2508.16401), [repo](https://github.com/NVIDIA/Audio2Face-3D/)).
- MetaHuman Animator 5.8: new real-time audio-driven model, "more animator-friendly" curves; face solving from mono video on Linux/macOS [D] (MetaHuman 5.8 notes).
- JALI (SIGGRAPH 2016) and its Cyberpunk 2077 production use (SIGGRAPH Talks 2020): **transcript plus audio, forced alignment to phonemes, a co-articulation model to visemes with lexical stress setting amplitude**, plus language models driving neck, brows and eyes, with directorial tags in the transcript; ten languages; animators preferred editing JALI output over mocap [D] ([JALI](https://dgp.toronto.edu/~elf/JALISIG16.pdf), [Cyberpunk talk](https://doi.org/10.1145/3388767.3407339)). This is the most directly relevant precedent, because the engine already has narration and word timings.

### 4.4 Speech-driven gesture

The October 2026 perceptual benchmark (101 raters; EMAGE, SemConFlow, SemTalk, GestureLSM vs BEAT2 mocap) found mocap ground truth highest on all five dimensions "with particularly large margins for human-likeness, absence of animation errors, speech timing, and content match"; generated motion approaches mocap only on diversity; a commonly used semantic score shows "no significant association" with perception [D as study] ([arXiv 2610.11669](https://arxiv.org/html/2610.11669)). Another 2026 study puts ground truth at MOS 3.84 and the best model at 3.19 [C] ([HAAS](https://dl.acm.org/doi/pdf/10.1145/3776574.3831201)). Gesture models train on BEAT2 (76 h, 30 speakers, with text and semantic annotations).

### 4.5 Video-to-motion from real footage

- Research state (EMDB-2 world-frame W-MPJPE, lower is better): GVHMR 276.5 mm, PromptHMR-Vid 216.5, GENMO 210.9, GravHMR (Nov 2026) 154.0 [C] ([GravHMR](https://doi.org/10.48550/arxiv.2611.29614)); hands from video remain the weak point, addressed by DanceHMR (2026) and ExMR (Oct 2026) [C] ([DanceHMR](https://arxiv.org/html/2605.18102v3), [ExMR](https://arxiv.org/abs/2610.26213)). SAM 3D Body (19 Nov 2025) is single-image body, feet and hands into MHR [D] ([repo](https://github.com/facebookresearch/sam-3d-body)).
- Products: MetaHuman Animator 5.8 single-camera body (experimental) plus face [D]; Autodesk Flow Studio exports face, body and hand mocap to FBX/USD/Maya, added Live AI MoCap on 3 Dec 2026 [D] ([release notes](https://help.wonderdynamics.com/release-notes/)); Move AI API with single-camera s2 and finger tracking, outputs FBX/BVH/USDC/GLB [D] ([Move API](https://developers.move.ai/docs/models/)).
- Cleanup is still needed: EA's SIGGRAPH Asia 2025 study lists floating/lack of weight, penetration, phantom contact and foot sliding as what keeps video capture short of production, and fixes them with physics-based tracking (one policy per clip) [D as paper] ([EA](https://arxiv.org/html/2601.19036v1)).

### 4.6 A generated video as the performer

- Video models still fail biomechanically: HumanScore (Stanford, Apr/Nov 2026; NeurIPS 2026) scores real video 94.3 overall; best generators 91.1 (Seedance 1.0 Pro fast, HunyuanVideo 1.5), Kling 2.5 Turbo 90.8, Sora-2 86.1, Veo 3.1 fast 85.9; the largest gap is kinematic correctness (joint range of motion, self-collision), and per-action scores collapse on gymnastics and cartwheels (41-48 for one model) [C, but independent of the vendors] ([HumanScore](https://arxiv.org/html/2604.20157)).
- Generate-then-capture pipelines: "Animating the Uncaptured" (ICLR 2026) renders the static mesh, generates a video, then fits SMPL; morphing artifacts (front of body becoming back) are the stated failure [C] ([paper](https://proceedings.iclr.cc/paper_files/paper/2026/file/23916f5e6753ea88d0924a1be0ad54c7-Paper-Conference.pdf)); AnimaMimic (Dec 2025) adds auto-rigging and differentiable soft-tissue simulation [C]; AKD (CVPR 2025, NVIDIA) distils joint angles by score distillation and notes motion "may still float above the ground or slide" [C].
- Co-generation for arbitrary rigs: NVIDIA's "Joints, Camera, Action!" (20 Oct 2026) co-generates video and 3D motion for any supplied skeleton through cross-attention bridges to a pretrained video model, recovers the camera, accepts keyframes, and converts video to rig motion; ~200K training pairs [C] ([arXiv 2610.28632](https://arxiv.org/abs/2610.28632)). TopoCap (June 2026) captures video onto arbitrary topologies but in camera space without global trajectory or contact [C].
- Performance transfer in pixels (not 3D): Runway Act-Two (up to 30 s, 24 fps, 720p-class), Wan-Animate / Wan-Animate-2 (Aug 2026, open weights promised), Kling-MotionControl (Mar 2026) transfer a driving actor's face and body to a character image [D as products]. These need a human performer and stay in 2D; they are relevant only as the engine's existing generated-video cut path.

### 4.7 Physics-based character control

NVIDIA's SONIC (Nov 2025/May 2026) scales motion tracking to 42M parameters on 700 h of mocap and tracks unseen motions [C] ([SONIC](https://arxiv.org/html/2511.07820v3)); MaskedMimic (2024) unifies physics-based control through motion inpainting [D code]; InterMimic (CVPR 2025) handles human-object interactions [C]. For an offline animation engine the useful role is **build-time cleanup**: make kinematic, generated or captured motion grounded (weight, contacts, no penetration), as EA's study does. Real-time control is not needed because nothing is interactive.

### 4.8 Retargeting and stylization

Shipping: Houdini 22 biped retarget and "rig inversion" for transferring skeleton animation to controls [D]; UE 5.8 foot definitions and Retarget Override Sets for stylized anatomy [D]; Flow Studio and Cartwheel retargeters [C for quality]. Research: skeleton-agnostic latent retargeting (AnyTop 2025; learnable-flattening transformer, Oct 2026, 43-47% lower zero-shot error; PALUM, Jan 2026, which notes that 4-joint vs 6-joint spines produce over-curvature) and geometry-aware retargeting that preserves self-contact under exaggerated proportions (May and Sep 2026) [C] ([spatially adaptive guidance](https://doi.org/10.1145/3811354), [artifact-driven refinement](https://arxiv.org/html/2609.06517)). All report residual penetration, foot sliding and failures on "highly exaggerated skeletal morphologies". Stylization is the bigger gap: generative models trained on mocap produce realistic motion; Disney's Cartoon Motion Model is the only published route found from mocap priors to feature-style exaggeration, and it needed in-house hand animation.

### 4.9 LLM-authored keyframes and pose control

- EMNLP Findings 2025: LLMs are "strong at interpreting the high-level body movements but struggle with precise body part positioning"; poor joint-rotation comprehension; timing only in whole or half seconds [D as study] ([paper](https://doi.org/10.18653/v1/2025.findings-emnlp.747)).
- GenRA (2026): an MLLM predicts sparse joint keyframes for arbitrary rigged USD assets, preferred over Puppeteer in 74.5% of 1,080 blind judgments, but margins narrow for rigs with 25+ joints because coordinating coupled joints needs IK-like reasoning [C] ([GenRA](https://research.macpaw.com/publications/genra/GenRA__End_to_end_Framework_for_LLM_Driven_Animation_of_Rigged_3D_Models__ECCV_OpenSUN3D.pdf)).
- A December 2026 agentic system writes keyframed bone transforms in Blender Python to match a reference video, with an independent agent reviewer comparing candidates [C] ([arXiv 2611.38609](https://arxiv.org/html/2611.38609v2)). CoMA (AAAI 2026) uses agents to plan, call a part-aware motion generator and self-correct [C].

The consistent finding: **LLMs are good directors of motion (what, when, in which order, with which intent) and poor animators of joints**; the working designs route LLM intent into a motion model's constraint interface (keyframes, paths, part masks) and use IK solvers rather than raw rotations.

### 4.10 Can an agent see motion well enough to judge it?

- NextMotionQA (June 2026): with Gemini 3.1 Flash as judge, agreement with human experts is high for single actions (instance r = 0.774), halves for composite actions (0.495, system ranking still right), and collapses for fine, part-level, temporally localized motion (instance r = 0.116; system-level r = -0.146, i.e. anti-correlated) [C, single study] ([NextMotionQA](https://arxiv.org/html/2606.04773v1)).
- VeMo (ICML 2026): rendered-video VLM judging correlates with human text-motion alignment at τ, ρ > 0.3 versus < 0.1 for reference-free metrics, while human-human agreement is ~0.7 [C] ([VeMo](https://proceedings.mlr.press/v306/ji26l.html)). HY-Motion uses a video-VLM question set (SSAE) as an automatic metric [D].
- HumanScore's and EA's metrics (bone-length stability, joint range of motion, self-collision, jitter, foot sliding, penetration, phantom contact) are mechanical and cheap on skeleton data.

### 4.11 What studios publish about ML in animation

Feature studios publish ML as **assistance inside animator workflows**: Pixar ML posing (2024), Disney Research generative keyframing, motion editing and cartoon stylization (2025-2026), Disney's Neural Facial Deformation Transfer (Eurographics 2025), Animaj in-betweening in series production, Autodesk's positioning of MotionMaker for "base motion" refined by animators, Wētā's learned deformation (BodyOpt) and learned facial system (APFS). Wētā's hero acting comes from **performance capture**, carrying "roughly 90% to 95% of an actor's performance" on Avatar: Fire and Ash [S] ([postPerspective](https://postperspective.com/inside-wetas-vfx-pipeline-for-avatar-fire-and-ash/)). No feature studio publication found claims hero acting generated without a human performer or animator.

### 4.12 Assessment: closest to feature acting, and what is missing

Closest to feature-film acting quality today, in order:

1. **Performance capture of a human actor** (optical, or markerless from real video with physics cleanup), retargeted to the character and polished. Demonstrated at the top end (Wētā). It needs a human performer, which the goal excludes, unless an owner-recorded reference counts.
2. **Narration-driven face**: forced-alignment visemes (JALI-class) or Audio2Face-class models for the mouth, plus a separate layer for brows, eyes, blinks and head driven by text semantics and tags. Lip sync is near production for speech; upper-face acting from audio alone is a stated weakness.
3. **Generated body motion under strong constraints**: a controllable motion model (Kimodo-class keyframes and paths, HY-Motion-class text) directed by an agent's plan, stylized with an adapter trained on target-style data, cleaned with physics tracking and IK, then layered. Good for locomotion, staging and broad action; hands, fingers, face, object interaction, multi-character contact and stylization are the gaps.
4. **Generated video as performer**, captured to 3D. Research only; biomechanical failure rates (HumanScore) and morphing make it a reference source rather than a final performance today. JCA-style co-generation is the most promising direction to watch.

What remains missing, across all routes: subtext and intent (acting choices that read as thought, not as described action), consistent character-specific style without hand-animated training data, fingers and hand-object contact, eye darts and gaze tied to scene targets, listening and idle behaviour, long-horizon continuity across shots, multi-character interaction with contact, and an evaluator that can tell good acting from merely plausible motion at the level of fine timing.

### What this implies for the goal

The acting phase will be a **pipeline of conditioned generators and solvers composed on a layered animation stack**, not one model: plan (LLM, from script and narration) to constraints, constraints to body motion (motion model), motion to grounded motion (physics cleanup, IK, contact), narration to face (phoneme visemes plus semantic upper face), gaze and head from scene targets, all retargeted onto the character's controls and refined by agents with motion-specific diagnostics. Every one of these pieces can be acquired later through the materializer or the builder, provided the foundations in Section 5 exist.

### Open unknowns that need an experiment

- Generate-then-capture with current video models on the engine's own characters: what fraction of clips survive mechanical checks (bone-length stability, joint limits, contacts) without manual repair.
- Whether a few hours of target-style animation (or agent-authored keyframe animation) can stylize a mocap prior the way Disney's Cartoon Motion Model does.
- Whether the engine's agents, given motion-specific views and diagnostics, can rank acting quality in agreement with a human viewer; NextMotionQA suggests current VLMs cannot at fine grain.

---

## 5. Foundations that are costly to add later

Each item states the decision, whether it can be deferred cheaply, and why.

| # | Foundation | Defer? | Reason |
|---|---|---|---|
| A | **The rig is a general evaluated graph of typed IR nodes** (controls, transforms, constraints, solvers, deformers over point arrays), not a fixed skeleton-plus-blendshapes model | **Do not defer** | Every studio system is this shape; the engine's IR already is; a fixed skeleton+blendshape model would have to be replaced, along with every asset and track that targets it. The node *library* can grow later; the node *kinds* (transform nodes, point-array deformer nodes on GPU, driver/RBF nodes) and their typing cannot change cheaply. |
| B | **Animation targets rig controls (avars), with joint-space motion entering through a build-time inversion** | **Do not defer** | Motion from every source (generators, capture, retargeters) arrives as joint transforms; agents and procedural layers edit controls. Presto, Control Rig, APEX all invert joints to controls. If tracks target joints directly, adding control rigs later means re-authoring every track. Inversion runs in the Python builder, so the package stays closed. |
| C | **Motion clip as an asset kind with a canonical, skeleton-independent representation** (a canonical humanoid skeleton plus a retarget map per character; root motion separate; contact intervals, phase/beat markers and source metadata stored with it), content-addressed through the materializer | Partly deferrable | The asset kind and lockfile entry are cheap to add, but choosing the canonical skeleton late means re-ingesting and re-retargeting everything. SOMA-X shows a unification over SMPL-X/MHR/Anny exists; HY-Motion is SMPL-H 22 joints without fingers, Kimodo SOMA-77 without fingers, MetaHuman has its own skeleton. Pick a canonical that has fingers and a face slot even if early sources leave them empty. |
| D | **Layered animation stack evaluated per frame**: base clip(s), additive layers, override layers, procedural layers (IK, foot lock, look-at/gaze, lip sync from narration), each with weights over time | **Do not defer the structure** | Disney's generative rig stores a generative layer and a traditional layer; Maya MotionMaker output is refined on animation layers; Houdini 22 adds override layers in the motion mixer. A flat track model forces either destructive baking or a rewrite. All layers must remain pure functions of time: foot-lock and contact intervals are computed at build time and stored, not discovered by stateful evaluation. |
| E | **Rig and motion evaluation valid at any time t, not only frame samples** | **Do not defer** | The engine averages shutter steps and 3D samples inside a pixel; deformation and baked dynamics must be available at subframe times. Clips need continuous interpolation (splines, quaternion slerp on resampled curves); sim bakes need subframe samples or velocities consistent with the render preset's shutter. Retrofitting continuous-time evaluation onto per-frame caches is expensive. |
| F | **Per-character baked simulation as a dependent artifact**: cloth, hair, flesh dynamics and inter-character contact baked per shot with preroll from a rest pose, keyed by a content hash of (character asset, all animation inputs over the sim range including preroll, colliders, solver and settings), stored as offsets from the procedural deformation, invalidated automatically when any input changes | **Do not defer the dependency model** | The engine already bakes anything stateful; what is new is that these bakes depend on animation that agents iterate on. Wētā's system re-runs shot overrides automatically on upstream change; without the dependency key, edits silently invalidate cloth or force full re-sims. Solvers can be swapped later (OGC/VBD-class GPU solvers are a good fit); the cache key, preroll convention and storage format cannot. Determinism of the solver on the same host is required for bit identity. |
| G | **Deformation evaluated procedurally in the package, dynamics baked** (time-sampled points only for stateful layers) | **Do not defer** | Storage: ~144 MB per character per second at 60 fps for 200K-vertex float positions versus kilobytes of controls. Baking everything would also defeat render-key caching granularity. ML deformers that are pure functions of pose (Unreal neural morph, BodyOpt's quasi-static part) can be evaluated per frame if inference is deterministic in the GPU layer; otherwise they fall back to bakes. |
| H | **A face control schema** (FACS-based control set that maps to ARKit-52, MetaHuman controls and MHR expressions; separate mouth/viseme channels; eye, lid, brow and head channels; animated-map outputs) | **Do not defer** | Every face source speaks a control vocabulary (Audio2Face solves to ARKit, JALI to FACS AUs, MHR 72 FACS-like weights, MetaHuman 200+ controls). Without a fixed schema, each face rig needs its own retarget for each source. The DNA behaviour/geometry split shows one behaviour driving many heads. |
| I | **Narration as a structured, time-indexed performance input**: audio asset, word timings (already present), phoneme alignment, stress/prominence, and authorable directorial tags (emotion, emphasis, gaze targets), all available to the timing-constraint solver so gesture strokes and expressions can snap to words | Partly deferrable | Phoneme alignment and audio features can be added as derived assets later. What must exist now: the solver's ability to bind motion events (keys, layer weights, clip boundaries) to narration events, and a place for directorial tags in the authoring API. JALI's production pipeline is exactly this: transcript plus audio plus tags. |
| J | **Subdivision ordering: deformers act on the control cage; subdivision and displacement after** | Do not defer | Determines where every deformer node sits and the point counts the GPU deformer passes see; changing it later changes every character asset. |
| K | **What an agent can see of motion** | Mostly cheap to defer, except the data path | Stills and contact sheets cannot show timing, foot skate, jitter or lip-sync offset. Needed: rendered clips at final frame rate, multi-view and slowed playback, motion trails and onion skins, curve plots of controls, and mechanical diagnostics computed from the evaluated skeleton (foot sliding, penetration, joint-limit violation, bone-length stability, jitter, contact timing, phoneme-to-viseme offset). The tooling is cheap later; the evaluator exposing per-frame skeleton, contact and control values to tools is the part to build now. Evidence that VLM judges fail on fine part-level motion (NextMotionQA) suggests motion defects are a defect class agents looking at frames miss, which under the project's own rule justifies mechanical checkers; that needs the experiment in 4.12 to confirm for these agents. |
| L | Physics-based cleanup, retargeting solvers, text-to-motion, audio-to-face, generate-then-capture | Cheap to defer | All are build-time or materializer steps producing motion assets or control curves; they plug into C, D, H and I. Choose them when the acting phase starts; the field changes monthly. |
| M | Character asset composition (USD variants for costume, groom, LOD) | Cheap to defer | USD composition handles this; it does not constrain the evaluation model. |

### What this implies for the goal

Build now: A, B, D, E, F, G, H, J, plus the canonical-skeleton choice in C, the narration binding in I, and the evaluator's data path in K. These are the decisions that every later acting source plugs into, and each is far cheaper while the character system has no content than after scenes and assets exist. Defer the generators, cleanup solvers and stylization models (L), which are replaceable components behind stable interfaces.

### Open unknowns that need an experiment

- End-to-end smoke of the stack on one humanoid: import a MetaHuman (OpenRigLogic face, MetaHuman body), drive it with a Kimodo or HY-Motion clip retargeted through a canonical skeleton and inverted to controls, add JALI-style visemes from narration timings, bake cloth with a VBD-class solver, render with shutter substeps, and measure evaluation and bake costs.
- Whether same-host determinism holds for GPU cloth/hair solvers and GPU ML deformers under the engine's GPU layer.

---

## Source quality summary

Primary sources carried most decisions: OpenUSD changelogs and docs; SideFX, Epic, Autodesk and Blender official notes; RigLogic white paper and OpenRigLogic; studio papers and talks (Pixar, Disney Animation, Disney Research, DreamWorks, Wētā, Framestore, Animaj, EA); arXiv papers with released code (Kimodo, HY-Motion, Audio2Face-3D, SAM 3D Body, MHR, SOMA-X). Weaker sources, flagged inline: Ziva's discontinuation details, Houdini 21/22 release dates, MotionMaker reviewer opinions, Pixar's hair-in-Fizt note, APFS counts and the Fire and Ash performance percentage. Vendor quality claims (Cartwheel, Move, Flow Studio) are claims.
