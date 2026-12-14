# Studio-level 3D under code control: departments, generated and procedural content, and what the engine must provide

Research report, 2026-12-12 (sources checked 2026-12-12/13). Scope: how each animation-studio department's output can be produced and controlled through code alone, at what quality as of late 2026, and what a closed, code-authored C++/GPU engine and its generative materializer must provide.

**Framing, as steered by the owner during the research.**
- The bar is not "no human artist" or "full autonomy". A human may steer: give direction, pick among candidates, approve a colour script or a style frame. What is required is that every department's output can be controlled **with no GUI, entirely through code and APIs**.
- Prior art is evidence, not a ceiling. Each section separates what is demonstrated from what is claimed, then proposes **frontier openings**: approaches an engine built for code-writing agents with about one-second render-and-look iteration could take that existing studio pipelines do not.

**Evidence labels.**
- **[D] / Demonstrated:** shown in primary documentation, code, shipped production with first-party technical talks, or measured by an independent or reproducible evaluation.
- **[C] / Claimed:** asserted by a vendor or by authors without independent check.
- **[W] / Weak:** a blog, review or aggregator.

Author-run benchmarks in papers count as demonstrated for what they measure, and are flagged as author-run.

**Sources and tools.** Research ran in four streams.
- Generated assets (section 1) and agents in layout, lighting and look development (sections 4–5) were researched in parallel. Those streams could not authenticate Exa and used web search plus direct fetches of primary pages until the shared search budget ran out.
- Sections 2, 3 and 6 began with web search and direct fetches. After the owner's instruction they switched to Exa, which was then used to re-check the claims a decision turns on:
  - Marble's discontinuation and the human-preference leaderboard;
  - Hi3D's API, which section 1 could not verify;
  - VibePrevisBench and AutoLight;
  - Runway's official video-edit limits, which replaced weak figures;
  - 3DCodeBench, the 2026 CAD benchmarks, terrain papers, studio procedural talks, Sketchfab and Houdini Engine terms.
- Roughly a fifth of the cited evidence rests on Exa; the rest on web search and direct fetches of primary pages.

Gaps caused by the search budget are named where they occur.

## Key findings

1. **Code can already control almost every department; the gaps are hero characters and stylized rendering features.**
   - Every leading 3D generator is scriptable over REST or CLI with seeds, references, topology, texture, part, rig and de-lighting knobs. That includes the top-ranked Hi3D, Meshy, Tripo, Hunyuan and Rodin, plus the open TRELLIS.2.
   - Houdini (Engine) and Blender run headless.
   - Agents write procedural modelling code that executes almost every time inside a retry loop.
   - **No verified automated route exists to hero-character deformation topology, facial rigs, hair and cloth setups.** Generated assets reach background quality; hero props need materials rebuilt.
2. **Agents' eyes are not enough for space and camera, and solvers beat eyeballing where a target exists.**
   - VibePrevisBench (Nov 2026): 11 frontier agents inspected their own renders but did not correct camera-height, angle and move errors. A VLM judge scored a wrong-height scene 95.5.
   - 3DCodeBench and ScIntBench: floating, disconnected and fused geometry persist.
   - AutoLight (Dec 2026): a light fitter reached 0.915 agreement with a target in about a minute; a frontier agent tuning lights by eye reached 0.692 in about 29 minutes for about $9 in tokens.
   - LayoutVLM: VLM relations plus a differentiable solver keep 94.9% of objects in the room, against 8–34% for LLM-only placement.
   - The engine should be built around **agent or human sets targets and judges; solver and exact checks hit the numbers.**
3. **Stylized looks are made inside the renderer and the compositing graph, not by generative restyling.** Every reference film (both Spider-Verse films, *Mitchells*, *Puss in Boots: The Last Wish*, *The Wild Robot*) combined per-show shaders, extra render outputs into comp, hand-drawn elements, and art direction given as painted examples. Commercial video restyling is limited to 1080p, input of 30 fps or lower, and 30 s clips, with seeds that reproduce only approximately (Runway Aleph 2.0 docs). The frontier is **inverse look development**: fit an in-renderer shading model and comp graph to approved, generated style frames, then render deterministically at 4K60.
4. **Generated worlds are backdrops, not lit sets.** World Labs Marble shuts down 2027-01-08; its successor Atlas, HY-World 2.x and others output splats and meshes with lighting baked in. OpenUSD added a Gaussian-splat schema in 26.03 and ray-traced splats exist, but relighting such worlds to production quality was not found.
5. **Ingest favours photoreal content.** Megascans and Megaplants became free on Fab on 2026-11-05, with AI training allowed. Poly Haven (1,003 HDRIs, 875 textures, 522 models, CC0, free API) and scientific data are strong. Stylized feature-animation assets are scarce (ALab is the one production set), and Fab has no public download API.
6. **Architectural items to settle before the GPU layer and Phase 2 harden** (section 6.2):
   - attributed multi-domain geometry;
   - nested instancing as one draw;
   - a material input record plus a shading-model hook that can read lights;
   - light groups and extra outputs accumulated before tone mapping;
   - a deterministic compositing graph in the package;
   - deformation evaluated per frame in the IR;
   - lines, strokes and per-element time;
   - splats in both tiers;
   - exact scene queries on `EvaluatedScene`;
   - solver-friendly runtime parameters;
   - a materializer that pins every expensive or non-reproducible derivation in a job graph.

## 1. Generated 3D assets and generated worlds (late 2026)

Every system here is judged on two things: whether code can drive it with no GUI (headless control), and what knobs it gives a program. Full autonomy is not the bar (owner's steer).

### 1.1 Where the field stands, and what independent evaluation measures

The leading systems in quality are now closed APIs: Hi3D (formerly Hitem3D), Meshy, Tripo, Tencent's Hunyuan3D 3.x, ByteDance's Seed3D and Hyper3D's Rodin. The best open-weight models rank below them. Tencent moved Hunyuan3D from open releases to proprietary APIs after version 2.1, a shift a production-readiness survey also notes ([arXiv 2604.23629](https://arxiv.org/abs/2604.23629), April 2026).

The only large independent human-preference evaluation found is Rapidata's **[Image-to-3D leaderboard](https://www.benchmark.ai/image-to-3d)** [D]. Rapidata is a third-party annotation company, not a 3D vendor. The page was last updated 2026-12-12. It uses 357 fixed input images, 104,584 pairwise matches and 522,918 judgements. Raters watch turntable videos beside the input photo: a clay render for geometry and a textured render for appearance. Standings (Elo-scaled Bradley–Terry scores, ±95% CI):

| Rank | Model (vendor) | Score | Access |
|---|---|---|---|
| 1 | Hi3D v3.0 (Math Magic) | 1347 ±14 | closed, public API |
| 2 | Meshy 7.1 | 1325 ±14 | closed API |
| 3 | Meshy 7 | 1280 ±14 | closed API (retires 2026-12-31) |
| 4 | Tripo H3.1 (VAST) | 1237 ±13 | closed API |
| 5 | Hunyuan3D 3.6 (Tencent) | 1234 ±14 | closed API |
| 6 | Hunyuan3D 3.1 Pro | 1127 ±13 | closed API |
| 7 | Seed3D 2.0 (ByteDance) | 1064 ±13 | closed API |
| 8 | TRELLIS.2 (Microsoft) | 992 ±13 | open, MIT |
| 9 | Rodin Gen-2.5 High (Hyper3D) | 944 ±13 | closed API |
| 10 | Pixal3D (Tencent ARC) | 816 ±16 | open |
| 11–15 | Idol Max, Rodin Gen-2.5 Low, Hunyuan3D 2.1, TRELLIS, SAM 3D Objects | — | mixed |

**The benchmark has a hard limit.** It scores how faithfully a model reproduces the input photograph. It does not score topology, UV quality, whether the PBR maps are physically correct, whether lighting is baked into the albedo, whether the asset can be rigged, or its scale. It also misses the newest models: Meshy 7.5 and T3 (December 2026) and Tripo H3.5 (a preview of 2026-11-08).

The April 2026 survey states the gap directly: topology quality is "almost never quantified", and no UV benchmark against production standards exists. It finds no standard metric for separating material from lighting, and no unified production-readiness benchmark, so current benchmarks "systematically overestimate deployment readiness" ([2604.23629](https://arxiv.org/abs/2604.23629)) [D, as a literature finding].

### 1.2 The leading systems as headless, code-controlled tools

All the major commercial systems can be driven headlessly over REST. What separates them is how many knobs they give a program.

- **Hi3D v3.0** (Math Magic; August 2026) ([API docs](https://docs.hi3d.ai/), [pricing](https://docs.hi3d.ai/en/api/getting-started/pricing); checked 2026-12-13 with Exa) [D for the knobs].
  - **Control surface:** asynchronous REST with webhooks.
  - **Inputs:** one image, or 2–4 views.
  - **Modes:** geometry only, geometry plus texture, or **texturing a GLB you supply**.
  - **Geometry and appearance knobs:** face count 100k–5M, PBR on or off, and a **de-lighting strength** knob (`shading`, 0.0–1.0).
  - **Other endpoints:** model splitting and an "articulated figure" endpoint.
  - **Price:** $0.30 (2048flash), $0.90 (2048quality) or $2.90 (2048master) per task.
  - **Retention:** result links expire after one hour.
  - **Claims:** 2048³ voxel geometry and fine structure such as text and relief [C].
- **Meshy** ([API changelog](https://docs.meshy.ai/en/api/changelog), [models](https://docs.meshy.ai/en/api/v2/models), [pricing](https://docs.meshy.ai/en/api/pricing)). All capabilities are [D] from the docs; quality is [C].
  - **Control surface:** REST v2, plus a CLI 1.0 (2026-12-09) whose commands are generated from the API reference. An offline `meshy inspect model` command reports faces, textures and rig.
  - **Geometry:** Meshy 7.5 (2026-12-04) produces about 2M faces; `geometry_resolution: "4k"` reaches about 10M faces and about 490 MB. `add_low_poly` adds a low-poly mesh with UVs and a baked normal map.
  - **Quads:** Meshy T3 Preview (2026-12-07) gives a quad-dominant mesh, 100–15,000 quads. Quads survive in OBJ and FBX but are split into triangles in GLB and USDZ, and Remesh and UV Unwrap reject the T3 quad mesh.
  - **Textures:** 2K, 4K or 8K (native 8K), with base colour, metallic, roughness and normal maps. Meshy's own docs show shadows and highlights painted into base colour.
  - **Editing:**
    - Retexture works on any input model.
    - Model Edit (2026-12-03) reshapes from a prompt, optionally limited to selected faces.
    - Auto Split cuts a model into parts; parts lose their texture unless `keep_texture` is set (added 2026-10-30).
  - **Rigging and motion:**
    - Rigging covers bipeds and, from 2026-11-18, quadrupeds. It offers skeleton templates (`mixamo`, `ue5_mannequin`) and fingers.
    - Rigging Check costs 1 credit and says beforehand whether a model can be rigged.
    - There is an animation library, and Video-to-Motion (2026-12-04) turns video of a person into a motion clip.
  - **Cost:** about 35 credits for a 7.5 mesh with 8K textures; rigging 5 credits; 3 credits per animation clip.
  - **Units warning:** until 2026-10-12, Meshy's USDZ files declared feet while their coordinates were in metres, a 30% scale bug that sat in a production API for over a year.
- **Tripo** ([H3.5 page](https://developers.tripo3d.ai/en/models/v3-5), [Python SDK](https://github.com/Tripo-Developer/tripo-python-sdk/blob/master/docs/API.md)). Knobs are [D] from the docs.
  - **Pricing:** pay per task, $0.30 (no texture) to $0.60 (8K texture), plus $0.15 for detailed geometry and $0.30 for parts.
  - **Geometry:** up to 2M faces, or 5M with detailed geometry. v3.1 offers quads and a "smart low-poly" mode.
  - **Determinism and appearance knobs:**
    - `model_seed`: "the same seed and input produce the same mesh".
    - `texture_seed`: new textures on the same geometry.
    - `delight`: removes lighting from the reference before texturing.
  - **Format knobs:**
    - `auto_size`: scales the model to real-world size in metres.
    - `export_uv`: UV unwrapping on or off.
    - `export_orientation`: the export's forward axis.
  - **Parts and rigging:**
    - `generate_parts` returns separate parts, untextured only.
    - Rig-check, rig and retarget endpoints. A 2026-02-10 rig version adds quadruped, hexapod, octopod, serpentine, aquatic and avian presets.
  - **Retention:** results are kept 7 days.
  - **Independent report:** one review found H3.1's dense output to be "chaotic triangles" on complex shapes, with auto-rigging failing at the joints ([review](https://blog.neural4d.com/comparisons/tripo-3-1-model-review/)) [W, written by a competing vendor].
- **Hunyuan3D 3.x (Tencent)** ([API reference](https://www.tencentcloud.com/document/product/1284/75540)) [D].
  - **Documented API:** versions 3.0 and 3.1. Faces 3,000–1.5M. `GenerateType` is Normal, LowPoly or Geometry. Quads (`PolygonType: quadrilateral`, a mixed quad/triangle mesh) exist only in LowPoly. PBR is a switch, and up to eight input views are accepted.
  - **Version 3.6 (2026-11-27):** 2M faces and 8K PBR, API only ([Pandaily](https://pandaily.com/tencent-hunyuan-hy3d-3-6-professional-3d-assets)) [W/C].
  - **Open weights still available:**
    - Hunyuan3D 2.1 with PBR ([GitHub](https://github.com/Tencent-Hunyuan/Hunyuan3D-2.1)).
    - **Hunyuan3D-Omni** (2025-09-25), which conditions geometry on a **bounding box, skeleton pose, point cloud or voxels** ([GitHub](https://github.com/Tencent-Hunyuan/Hunyuan3D-Omni)) [D].
  - **Hunyuan3D Studio paper:** describes automated autoregressive retopology (PolyGen), learned UV seams (SeamGPT), PBR and template rigging ([arXiv 2509.12815](https://arxiv.org/abs/2509.12815)) [C; no independent evaluation found].
- **Seed3D 2.0 (ByteDance, [arXiv 2605.13862](https://arxiv.org/abs/2605.13862), 2026-04-22).** Coarse-to-fine geometry with albedo and metallic-roughness from one model. It adds part decomposition, "training-free" articulation and layout planning. Win rates of 69.0–89.9% against commercial models come from ByteDance's own study [C]. Independent rank: 7th.
- **Rodin Gen-2.5 (Hyper3D)** ([API docs](https://docs.hyper3d.ai/en/api-specification/rodin-gen2-5)) [D].
  - **Inputs and modes:** one to five images; `Raw` (triangles) or `Quad` mesh.
  - **Geometry:** up to 10M faces at the top tier.
  - **Textures:** 2K, 4K or 6K, with packs of 4K–12K.
  - **Rank:** independently low (9th and 12th).
- **TRELLIS.2 (Microsoft, MIT, [arXiv 2512.14692](https://arxiv.org/abs/2512.14692), December 2025)** ([GitHub](https://github.com/microsoft/TRELLIS.2)) [D].
  - **Model:** 4B parameters on a sparse voxel grid ("O-Voxel") at 512³–1536³. Takes about 3, 17 or 60 s on an H100 by resolution.
  - **Outputs:** base colour, roughness, metallic and opacity. Handles open, non-manifold and interior surfaces.
  - **Export:** GLB with a 4096 texture.
  - **Texturing a given mesh:** supported.
  - **Requirements:** Linux and an NVIDIA GPU with at least 24 GB.
  - **Caveat:** its model card says it is not tuned to human preference.
- **SAM 3D Objects (Meta, 2025-11-19)** ([GitHub](https://github.com/facebookresearch/sam-3d-objects)). Reconstructs objects with pose and layout from cluttered photos and exports splat PLY. It is a reconstruction tool, not an asset generator.

**Model churn is a real cost.** Meshy retired `meshy-5` on 2026-10-10 and retires `meshy-7` on 2026-12-31. Tripo retired a v2.5 model. World Labs' Marble shuts down on 2027-01-08 (section 1.8). A generation cannot be re-run months later, so **the pinned bytes are the asset** [D]. That confirms the materializer's lockfile design.

### 1.3 Topology

- **What generators emit.** The native generators produce dense, sculpt-density triangle surfaces [D]: TRELLIS.2 simplifies to about 1M faces in its example, Meshy 7.5 about 2M (10M at 4k), Tripo 2–5M, Hi3D up to 5M, Rodin up to 10M. The clay-render ranking rates the shape of these surfaces, not how they are wired.
- **The quad and low-poly options exist as knobs** [D]: Meshy T3 (up to 15k quads), `add_low_poly` with a normal-map bake, Tripo's smart low-poly and quads, Rodin's Quad mode, Hunyuan LowPoly. **Their quality is unevaluated.** No independent study compares them with artist topology on edge loops at joints, behaviour under subdivision, or deformation.
- **Research ceiling.**
  - QuadGPT (ICLR 2026) trains on meshes of 500–20,000 faces and "cannot explicitly control the final polygon count". It fractures on noisy AI-generated inputs ([2509.21420](https://arxiv.org/abs/2509.21420)) [D, authors' own limitations].
  - Q-MAGIC (Pacific Graphics 2026) trains on quad meshes of under 4,700 faces ([2610.19777](https://arxiv.org/abs/2610.19777)).

  Native learned quad meshing works in the thousands to low tens of thousands of faces: a game or background budget, not hero subdivision characters with deliberate edge flow.
- **Why this matters less here than in a game pipeline.** A path tracer at 4K is not hurt by dense triangles on static props. Topology matters for subdivision and displacement workflows, deforming characters, and editing. For static set dressing, dense geometry or a low-poly mesh with a normal or displacement map is acceptable now. Memory, level of detail and instancing are the engine's problem.

### 1.4 Textures, PBR, de-lighting, UVs

- **Resolution is solved; the material model is thin.** 8K is available from Meshy (native), Tripo and Hunyuan 3.6 [C], and Rodin's packs reach 12K. But every provider documented emits only the core glTF metallic-roughness set (base colour, metallic, roughness, normal, sometimes opacity). **None documents displacement or height, transmission, subsurface, sheen, clearcoat or anisotropy.** That is the distance to OpenPBR-class look development.
- **De-lighting.**
  - Tripo has a `delight` flag and Hi3D a de-lighting strength knob [D knobs].
  - Meshy's own docs show shading painted into base colour [D].
  - The only comparison found is an informal single-portrait test ([DEV](https://dev.to/minghui_gao_2d3346564327b/we-benchmarked-12-image-to-3d-ai-models-on-the-exact-same-34-portrait-plus-a-100-browser-local-3a8a)) [W].
  - No standard metric for de-lighting exists.
- **UVs** come from automated unwrapping (CuMesh in TRELLIS.2, learned seams in Hunyuan Studio [C], Tripo `export_uv`). Seam placement and texel density are unbenchmarked.
- **Texturing geometry you supply** is supported by Meshy Retexture, Hi3D `request_type=2`, TRELLIS.2 and Hunyuan3D 2.1 Paint. This matters most for an engine whose geometry is written in code, because code-made shapes can borrow generated appearance.

### 1.5 Parts and articulation

- **APIs.**
  - Tripo's `generate_parts` works only untextured.
  - Meshy's Auto Split rebuilds the surfaces it cuts, so parts lose texture unless `keep_texture` is set.
  - Hi3D has model-splitting and articulated-figure endpoints, not evaluated here.
  - Seed3D 2.0 claims part decomposition and articulation [C].
- **Research.**
  - PartCrafter, OmniPart and X-Part (CVPR 2026, [paper](https://openaccess.thecvf.com/content/CVPR2026/papers/Yan_X-Part_High_Fidelity_And_Structure_Coherent_Shape_Decomposition_And_Completion_CVPR_2026_paper.pdf)) are compared only in each other's papers. Later papers report fragmented boundaries and part identities that change across views ([ISAP-3D](https://arxiv.org/html/2606.12099)).
  - **Part-X-MLLM** (2025-11-17) writes parts as a program in a structured grammar: bounding boxes, semantic labels and edit commands that a geometry module executes ([2511.13647](https://arxiv.org/abs/2511.13647)) [C]. That is the interface a code-writing agent would want.
- **Articulated objects.** PhysX-Anything (CVPR 2026) exports URDF with joints and physical properties, but some of its dimensions are implausible ([2511.13648](https://arxiv.org/abs/2511.13648)). It targets robotics, not appearance.
- **Still manual:** collision meshes, level-of-detail chains and physics parameters, per the survey [D, literature].

### 1.6 Rigging and animation

- **APIs** [D knobs]: Meshy (biped and quadruped, templates, fingers, pre-check, animation library, video-to-motion) and Tripo (rig-check, rig, retarget, non-humanoid presets) produce **game-style skeletons with linear-blend skinning**.
- **Research.**
  - UniRig ([2504.12451](https://arxiv.org/abs/2504.12451)), Puppeteer (NeurIPS 2025) and AniGen, which generates shape, skeleton and skinning together ([2604.08746](https://arxiv.org/abs/2604.08746), SIGGRAPH 2026).
  - AniGen's comparison is the most useful third-party evidence, though its authors have a stake in it: UniRig adds redundant head bones, Puppeteer and RigAnything miss finger joints, and Puppeteer's skinning is "inadequate for practical animation" [C].
  - VAST won SIGGRAPH 2026 Real-Time Live Best in Show with rigged, animated assets generated in seconds ([schedule](https://s2026.conference-schedule.org/presentation/?id=real_132&sess=sess315)) [D as a demo; game-grade].
- **Not found:** generated **facial rigs** (blendshapes, FACS controls), corrective shapes, or cloth and hair setups, the things feature animation depends on. No dedicated search for facial-rig generation was run, so read this as "not seen", not "absent".

### 1.7 Scale, style and consistency across a set

- **Scale.** Knobs exist: Tripo's `auto_size` and Meshy's metre-unit USDZ [D]. The literature says generated assets lack real-world scale and estimates are unreliable ([EmbodiedGen 2506.10600](https://arxiv.org/abs/2506.10600)). **The scene's code should own scale and orientation; generators should not.**
- **Style.** StyleSculptor ([2509.13301](https://arxiv.org/abs/2509.13301)), DreamStyle3D ([2607.24721](https://arxiv.org/abs/2607.24721)) and a structured-latent method ([2605.04412](https://arxiv.org/abs/2605.04412)) stylize **one asset at a time** [C]. **No method found generates a style-consistent set**, and no corpus annotates style coherence across assets [D, literature]. The practical route is to make the reference images consistent first (section 5), then hold seeds and texture references fixed across the set.

### 1.8 Generated worlds and scenes

- **World Labs Marble.** [Official notice](https://docs.worldlabs.ai/discontinuation.md), checked with Exa 2026-12-13 [D]:
  - Marble and its API are discontinued on **2027-01-08**.
  - World files stay at their direct links until **2027-02-28**, when all account content is deleted.
  - New accounts are closed.

  Its exports ([specs](https://docs.worldlabs.ai/marble/export/specs.md)) [D]:
  - SPZ or PLY splats (about 2M, or about 500k at low resolution)
  - a collider mesh of 100–200k triangles
  - a high-quality mesh of about 600k triangles with textures, or about 1M with vertex colours; it takes up to an hour, at most 4 per hour
  - a 2560×1280 panorama
  - OpenCV-style axes (+y down, +z forward)
- **World Labs Atlas**, its successor, opened in November 2026 ([coverage](https://radiancefields.com/world-labs-opens-atlas-world-model-to-everyone), [W]). It has an agent-oriented API ([docs](https://docs.atlas.worldlabs.ai/llms.txt)) [D]: CLI, MCP server, agent skills, webhooks.
  - Tasks: `images2PosedRGBD`, `atlasGenerate`, `atlasChisel`, `posedImages2Splats` and `splats2Mesh`.
  - **atlasChisel** ([tutorial](https://docs.atlas.worldlabs.ai/atlas-chisel-tutorial.md)) takes **posed planar depth in metres, a camera and a prompt**, and returns RGB views, with masks and a seed. "Depth guides layout but does not guarantee exact geometric reproduction."
  - **splats2Mesh** ([reference](https://docs.atlas.worldlabs.ai/api-reference/splats2-mesh.md)) returns a GLB whose texture is *rendered views projected onto a UV atlas* (up to 8192), or vertex colours.
  - Code and weights are promised for early 2027 [C].
- **Genie 4** (DeepMind, 2026-10-27) outputs **video and audio only**. It has no 3D export, drifts over sessions, and is limited to trusted testers ([blog](https://deepmind.google/blog/genie-4-a-new-generation-of-world-simulation/)) [D]. It cannot serve as geometry; at most it is a source of reference video.
- **Tencent HY-World 2.0** (2026-04-16; version 2.1 July 2026) releases open weights for splats, meshes and point clouds: WorldMirror-2, HY-Pano-2 and WorldStereo-2 ([GitHub](https://github.com/Tencent-Hunyuan/HY-World-2.0)) [D release; quality C].
- **Splats are becoming a standard primitive.**
  - OpenUSD 26.03 (2026-02-24) added `UsdVolParticleField3DGaussianSplat`. 26.05 added an SPZ-to-USD converter and a filter that converts particle fields to points. The only renderer is a reference example ([CHANGELOG](https://github.com/PixarAnimationStudios/OpenUSD/blob/release/CHANGELOG.md)) [D].
  - NVIDIA's 3DGRUT ray-traces Gaussians with secondary rays (reflection, refraction, shadows), supports Vulkan, and exports USD ParticleField ([GitHub](https://github.com/nv-tlabs/3dgrut)) [D].
  - Houdini 22 ships production splat tools (section 2.2) [C].
- **Can generated worlds become lit, path-traceable geometry?** Geometrically, yes: splats can be ray-traced, or turned into meshes. But appearance arrives as **radiance with the generator's lighting baked in**, and Atlas's mesh texture is projected renders by design. No verifiable demonstration of relighting such worlds to production quality was found. Today they serve as backgrounds, matte paintings, layout and depth reference, or emissive far-field geometry. They are **not** yet hero sets lit by the engine's own lights.

### 1.9 Hero versus background assets: what post-processing is needed

| Concern | Background or set-dressing prop | Hero prop | Hero character |
|---|---|---|---|
| Geometry | Provider output as is (dense, or low-poly with normal map) | Dense output as a displacement source over a clean base; retopology only if edited or deformed | Deformation-ready quads with edge loops: **no route verified** (provider quad modes unevaluated; research capped near 20k faces) |
| Material | Provider 4K PBR after a de-lighting check | Rebuild in the engine's material model; add the missing lobes (sheen, coat, subsurface, displacement) | Same, plus skin, hair and cloth: none generated |
| Rig | None, or a provider auto-rig with library motions | Articulation from parts, made reliable under code control | Body: provider rig as a start. **Face rig: no automated source found** |
| Selection | One call | N seeded candidates, picked from contact sheets by an agent or human | Same |

Cheap calls ($0.30–0.60 at Tripo, $0.30–2.90 at Hi3D) make choosing among many candidates affordable.

### 1.10 Frontier openings (proposals, not findings)

1. **Generate a reference, then make the asset code.** The generated mesh and its renders become a target; the agent writes a parametric or procedural program in the engine that reproduces it. The program is editable, can be varied, and its scale is known. *Evidence:* MeshCoder turns point clouds into Blender Python split into semantic parts ([2508.14879](https://arxiv.org/abs/2508.14879)) [C]; CAD-Recode turns point clouds into CadQuery code ([2412.14042](https://arxiv.org/abs/2412.14042)) [C]; Part-X-MLLM writes part programs; the code-modelling benchmarks of section 2.3 apply. *Experiment:* 20 props, each generated and then rewritten as engine code by an agent. Compare silhouette IoU, Chamfer distance and blind preference against the raw mesh, and record agent time.
2. **Fit materials in the engine instead of trusting baked textures.** Optimise OpenPBR or procedural parameters against generated multi-view references. Because the engine knows its own lights, the fit separates material from lighting and can recover the lobes providers never emit. *Evidence:* BlenderAlchemy uses a vision-language model to search material edits against imagined references ([2404.17672](https://arxiv.org/abs/2404.17672)) [C]. *Experiment:* fit 10 references, then compare the fit with provider maps under three light rigs the generator never saw.
3. **Splats and neural assets as first-class render primitives beside meshes,** for far-field and backgrounds, under the OpenUSD ParticleField schema and ray-traced in the 3DGRUT style, with baked radiance handled explicitly. *Experiment:* an Atlas or HY-World backdrop with mesh foreground at 4K. Measure frame time and how consistent shadows and reflections are between the two.
4. **The engine's blockout as generator conditioning.** The agent lays out primitives in code; the engine renders metric depth and camera data. AtlasChisel, or Hunyuan3D-Omni (bounding box, point cloud or voxel input), adds detail that stays aligned with a layout the code owns. *Experiment:* a room written in code, run through Chisel and then splats2Mesh; measure alignment error and how many iterations converge.
5. **Generated parts reassembled under code control.** A kit of generated parts, assembled, varied, instanced and booleaned with Manifold; set consistency comes from shared parts and materials. *Experiment:* 30 parts producing 10 variants; measure watertightness, coherence, and how many repairs the agent had to make.

### 1.11 What this implies for the goal

- **Coverage today.** Generated assets reach background and set-dressing quality for static props now. Hero props need materials rebuilt (fitting). Hero characters (deformation topology, face rigs, hair and cloth) have no verified automated route.
- **Ingest.** The engine must take multi-million-triangle meshes with level of detail and instancing, plus normal and displacement maps. It needs a mapping from metallic-roughness to OpenPBR and the ability to replace a material wholesale. Units and axes must be normalised at ingest: the OpenCV-style axes and the feet-versus-metres bug show this is real.
- **Materializer.** It must run chained jobs (generate, then split, retexture, rig, animate) as a dependency graph with each intermediate result pinned, within provider retention windows (Hi3D links last one hour, Tripo keeps results 7 days, Marble deletes on 2027-02-28).
- **Renderer.** If splats are to sit beside meshes, the path tracer needs the primitive. That is architectural; the rest is additive.
- **Headless control.** Every leading system, the top-ranked Hi3D included, is scriptable through REST, CLI or MCP, with seeds, references and topology, texture, part, rig and de-lighting options. The step that needs a human is choosing among candidates, which matches the owner's steering role.

### 1.12 Open unknowns needing an experiment

1. Whether the commercial quad modes (Meshy T3, Tripo, Rodin) survive subdivision and rigged deformation.
2. How much shading residue remains in albedo after each provider's de-lighting (Tripo `delight`, Hi3D `shading`), measured against controlled references.
3. The cost of splat backgrounds in the 4K path tracer, and how consistent their lighting looks next to meshes.
4. Style variance across a set: consistent references first, versus generating assets independently.
5. How faithful and how fast code-fitting is (opening 1).
6. Whether Tripo's seed actually reproduces bytes.
7. Hunyuan 3.6's API parameters (not verified).
8. Whether facial-rig generation exists anywhere (not searched).

## 2. Procedural modelling that agents can write

The question here is how far code, written by an agent and steered by a human through parameters, reference images and review, can stand in for the modelling, set-dressing and surfacing departments. "Code" includes driving a DCC headlessly (Houdini, Blender), writing generator programs against a library, and engine-native operators.

### 2.1 What studios already do procedurally (first-party talks)

Feature studios already build most of their large-scale content procedurally. Hero assets stay hand-modelled; procedural tools are written by technical directors and art-directed through parameters and curves. That is the "code plus human steering" model this goal needs, with the artist's GUI step replaced by parameters an agent or a human sets.

- **Pixar, *Elemental*** ([SIGGRAPH 2023 talk](https://dlnext.acm.org/doi/10.1145/3587421.3595469), 2023-08-06): Fire Town buildings were procedurally assembled from base, centre and top variants in Houdini. Element City used "procedural, parameterized versions of several building designs that matched the style of the hand-modeled foreground buildings". There were phyllotactic apartment towers, buildings generated from Protein Data Bank molecules, a skyline art-directed by 2D curves, automated colour-palette generation, and asset-level animation stored as USD value clips with per-shot random offsets. *Demonstrated (shipped film; first-party).*
- **Pixar, *Elio*** ([SIGGRAPH 2025 talk](https://dl.acm.org/doi/10.1145/3721239.3734120), 2025-08-10; [PDF](https://research.pixar.com/docs/2025.BringingLifeToTheCommuniverseProceduralLookDevelopmentInPixarsElio.pdf)): terrain modelled procedurally in Houdini from a base mesh, with UVs carried through to drive shading signals. It also used time-driven procedural shading cycles with per-instance offsets, animated displacement, 4D ray-marched fractal signals inside shaders, groomed hex-tiling, and procedural light dressing. A small team built a vast set this way. *Demonstrated.*
- **DreamWorks, *The Wild Robot*** ([SIGGRAPH 2025 talk](https://dl.acm.org/doi/full/10.1145/3721239.3734089), 2025-08-10): environment rigging extracts curve skeletons from plant geometry procedurally. "Procedural rigging utilities sometimes struggled with stylized assets… significant artist intervention was required." Set dressing was done "with the final frame in mind": assets were placed under ground planes, flipped, or rescaled and instanced hundreds of times. 34 artists put environment motion into more than 560 of 1,108 shots. *Demonstrated.* So stylized looks break the assumptions that procedural tools make about the real world.
- **Sony Imageworks, Chronopolis** ([DigiPro 2023](https://dl.acm.org/doi/fullHtml/10.1145/3603521.3604292)): procedural layouts of hundreds of thousands of instanced structures in Maya and Houdini join the hand-built hero asset to matte-painted distance. *Demonstrated.*
- **Wētā, vegetation:** Lumberjack ([Wētā FX tech page](https://www.wetafx.co.nz/research-and-tech/technology/lumberjack)) grows trees procedurally by simulating sunlight, after which artists prune and shape them to match reference. Totara ([CGW, 2017-09-07](https://www.cgw.com/Press-Center/Web-Exclusives/2017/Growing-a-CG-Forest.aspx), secondary trade press) grows whole forests over about 100 simulated years by competition for resources and instances branches. *Avatar: The Way of Water* animated hundreds of thousands of plants with Lumberjack as Houdini custom primitives ([SIGGRAPH 2023](https://dl.acm.org/doi/abs/10.1145/3587421.3595411)). *Demonstrated.*

### 2.2 The two production systems, driven as code

**Houdini.** Geometry is points, vertices, primitives and a detail record, each carrying arbitrary named attributes. Dictionary attributes have existed since 18.5 and have "the same data model as JSON" ([SideFX docs](https://www.sidefx.com/docs/houdini/model/attributes.html)). There are also packed primitives, volumes and VDBs. **Houdini 22** shipped 2026-07-15 as 22.0.368 ([CG Channel](https://www.cgchannel.com/2026/07/sidefx-just-released-houdini-22/); [SideFX What's New](https://www.sidefx.com/products/whats-new-in-h22/)). SideFX claims "production-ready Gaussian Splats", a Quad Remesh with improved "quad flow, hard-edge detection, CAD topology, symmetry, and organic edge flow", terrain and oceans moved into the GPU image framework Copernicus, Copernicus texturing (grunge maps, baking) "ready for production", and new Solaris layout and set-dressing tools. *Claimed (vendor).* The AI assistant for APEX Script was only previewed ([report](https://renderu.com/en/news/post/28633)).

Headless use is first-class. A Houdini Engine licence runs "Houdini, without the interface": batch cooks, PDG wedges, USD output for Karma, Python-driven pipelines, and HAPI embedding in custom engines ([SideFX batch page](https://www.sidefx.com/products/houdini-engine/batch/); [FAQ](https://www.sidefx.com/faq/houdini-engine-faq/)). It costs $525/yr per workstation or from $795/yr floating. Engine Indie is free on up to 3 computers but opens Indie files only. *Demonstrated (official).* The friction is in authoring rather than execution: digital assets (HDAs) are usually built in the network editor. An agent can build node networks through the `hou` Python API, but the result is verbose and few agents have been trained on it.

**Blender.** Geometry-nodes attributes live on Point, Edge, Face, Face Corner, Spline, Instance and Layer domains, with types up to quaternion and 4×4 matrix ([Blender 5.3 manual](https://docs.blender.org/manual/en/latest/modeling/geometry_nodes/attributes_reference.html)). Blender 5.0 (late 2025) added bundles, closures, and volume grid nodes with OpenVDB SDF operations: Mesh to SDF, SDF Boolean, fillet and offset, and Advect Grid ([release notes](https://developer.blender.org/docs/release_notes/5.0/geometry_nodes/)). 5.1 (2026-03-17, per [CG Cookie](https://blog.cgcookie.com/posts/everything-new-in-blender-5-1/), secondary) added more grid nodes, and 2026 workshop notes describe Rasterize Points and Poisson Solver nodes that came out of fluid experiments ([Blender dev blog, 2026-10](https://code.blender.org/2026/10/geometry-nodes-workshop-september-2026/)). Blender runs headless (`blender -b`, `bpy`) and is the substrate for Infinigen and ProcFunc below. *Demonstrated.*

**Other tools as code.** Gaea 2 terrain builds from the command line with `Gaea.Build.exe` (Build Swarm). Its variables must first be "exposed" in the GUI and are then passed as name:value pairs ([Gaea docs](https://docs.quadspinner.com/Guide/Developers/Automation.html)), so a GUI step remains. SpeedTree: no official headless or Python generation API was found as of Dec 2026, only a third-party adapter around the licensed Modeler's CLI exporter ([dcc-mcp-speedtree](https://github.com/dcc-mcp/dcc-mcp-speedtree), weak evidence). The Substance Automation Toolkit (pysbs, sbsrender, sbscooker, sbsmutator; [docs](https://adobedocs.github.io/substance-automation-toolkit/)) renders `.sbsar` graphs headlessly with parameters set from code. Community reports say it is restricted to Enterprise and Team licences (weak), and graph authoring is still GUI work in Designer.

### 2.3 Research: code and LLMs producing 3D content (2025–2026)

| System (date) | What the agent writes | Result | Status |
|---|---|---|---|
| **Infinigen 2** alphas ([releases](https://github.com/princeton-vl/infinigen/releases); PyPI 1.26.0 on [2026-11-11](https://pypi.org/project/infinigen/)) | Blender-based generators behind a new controllable Python API (`infinigen2`) | 2.0.0a3 adds terrain generators (canyons, cliffs, mesas, mountains, rivers, volcanoes), rigged humans with procedurally fitted clothing, true displacement by default, metric UVs, subdivision kept on instances, wrinkle and wear materials, and triangle-budget reporting | Demonstrated as open code; quality judged from the authors' renders only |
| **ProcFunc** ([arXiv 2604.26943](https://arxiv.org/abs/2604.26943), 2026-04-29, v2 Sept) | Python against 497 pure functions that mirror Blender mesh and material tools. Every dependency is an explicit argument, every effect a return value, randomness comes from a passed-in generator, and a transpiler turns node graphs into code | From-scratch generation over 8 rounds: coding-error rate fell from 30.3% to 4.9% (gemini-2.5-pro) and from 44.7% to 21.4% (gpt-5.2) against Infinigen's API. Parameter editing was mixed: material error rose from 1.3% to 2.1% | Demonstrated (author-run benchmark) |
| **InfiniDream** ([arXiv 2610.26853](https://arxiv.org/html/2610.26853), 2026-10-20) | A VLM (Claude Opus 4.8) retrieves Infinigen generators and edits them under symbolic constraints, plans the scene, and pools assets (K prototypes, N clones); Gemini 3 Pro Image supplies reference images | Human preference 77.5% for objects and 83.2% for scenes against VLM-harness, VIGA and Infinigen baselines (30 raters). Diversity comparable to TRELLIS.2. Outdoor only; motion from a fixed menu | Demonstrated (small author-run study) |
| **3DCodeBench** ([arXiv 2606.01057](https://arxiv.org/html/2606.01057), 2026-05-31; [site](https://www.3dcodebench.com/)) | Blender 5.0 Python from text or an image, 212 categories | Single-shot executability ranges 0.41–0.92 (Fable 5 at 0.92, Opus 4.7 at 0.88, GPT-5.5 at 0.87). Inside agent harnesses it is 0.99–1.00, and the open problem becomes fidelity. Most failures are API mismatches, and even renders that succeed have "disconnected or floating 3D geometric components". The site's own summary: "physical plausibility supersedes executability" | Demonstrated (independent benchmark) |
| **Frontier3DBench** ([arXiv 2611.09017](https://arxiv.org/abs/2611.09017), 2026-11-06) | Objects, scenes and interactive worlds | Best overall 66.02/100. Reconstructing a reference is harder than generating from text for every configuration | Demonstrated |
| **3DCodeVerse** ([arXiv 2610.22341](https://arxiv.org/abs/2610.22341), 2026-10-15) | A 2M-program dataset of executable 3D code plus a multi-agent harness | 90% pairwise win against another agent product, judged by humans | Author-run; claimed until replicated |
| **CAD as code**: RealCADBench ([2609.03773](https://arxiv.org/html/2609.03773v2), 2026-09), Parametric CAD Bench v3 ([2611.02659](https://arxiv.org/abs/2611.02659v1), 2026-11-02), Text2CAD-Bench ([2605.18430](https://arxiv.org/html/2605.18430), 2026-05) | FreeCAD or CadQuery programs from text, drawings and photos | RealCADBench: frontier executability 0.57–0.81 per regime, Solid IoU 0.28–0.54, Surface IoU only 0.11–0.22; failures are missing fine structure, lost part identity and wrong assembly placement. PCB v3: best system 61.0% (image-to-CAD 84.7%), and 30% of trials score zero, mostly on create-and-edit tasks. Text2CAD-Bench: validity collapses at sweep, loft and shell | Demonstrated |
| **Image → program** ([buildings to CGA, 2611.03143](https://arxiv.org/html/2611.03143); [Thinking in Blender, 2606.02580](https://arxiv.org/html/2606.02580); [DI-PCG, 2412.15200](https://arxiv.org/pdf/2412.15200)) | Programs or procedural parameters recovered from an image | The buildings paper argues full-program generation by a VLM is brittle and recovers structure first | Research |

The earlier systems (3D-GPT 2023; SceneCraft and Holodeck 2024) mainly write layout and placement code and are covered in section 4.

**What the benchmarks say.** By late 2026 agents can write procedural modelling code that runs nearly every time inside a retry loop. The binding limits are physical and structural plausibility (floating parts, disconnected components) and fidelity to a specified reference: silhouettes come out right, exact geometry and fine features do not. The API the agent writes against measurably changes its error rate (ProcFunc). These limits are exactly what a renderer that shows the agent its own output in about a second helps with, so the engine's iteration speed is a lever on modelling quality and not only on throughput.

### 2.4 Vegetation

Film-quality vegetation is grown procedurally: Lumberjack and Totara simulate light and competition, and DreamWorks' Grasshopper rigs plants procedurally. Neither is available outside its studio. Code-first options are Infinigen's generators (Infinigen 2: broadleaf, ginkgo and maple leaves, phyllotactic plants, potted houseplants), Houdini's tree tools through Engine, and space colonisation or L-systems written directly. Quixel **Megaplants** can be ingested: free on Fab since 2026-11-05 and licensed for AI training (see 3.1). Motion is the harder part. Wild Robot needed curve skeletons, wind layers and instance-transform motion, and its automatic rigging failed on stylized plants.

### 2.5 Terrain

Terrain is the department closest to solved by code.
- **Erosion:** stream-power erosion in the uplift domain runs interactively up to 4096², reconstructs uplift from a real elevation model (inverse procedural modelling), and blends patches while keeping drainage consistent ([Schott et al., TOG 2023](https://dl.acm.org/doi/full/10.1145/3592787)). *Demonstrated.*
- **Learned terrain:** [Löchner et al. (CGF 2023)](https://doi.org/10.1111/cgf.14941) generate terrain from a sketch plus a style choice with cascaded diffusion upscaling to 2.39 m/pixel, backed by a realism user study. [InfiniteDiffusion / Terrain Diffusion (SIGGRAPH 2026, 2026-07-19)](https://dl.acm.org/doi/10.1145/3799902.3811080) is training-free unbounded diffusion sampling with "seamless infinite extent, seed-consistency, and constant-time random access". It runs in real time on a consumer GPU, and tiling costs little: FID 14.78 tiled against 12.72 for the base model. [MESA (CVPRW 2025)](https://www.openaccess.thecvf.com/content/CVPR2025W/MORSE/papers/Borne--Pons_MESA_Text-Driven_Terrain_Generation_Using_Latent_Diffusion_and_Global_Copernicus_CVPRW_2025_paper.pdf) generates terrain from text, and [TerraFusion (2025)](https://doi.org/10.1016/j.vrih.2025.11.001) generates height and texture together. *Demonstrated (papers).*
- **Real data:** USGS 3DEP, including a new seamless 1 m elevation model ([USGS](https://www.usgs.gov/3d-elevation-program)), and NASA LOLA lunar elevation at 4–64 pixels per degree ([CGI Moon Kit](https://svs.gsfc.nasa.gov/4720)).

The engine-facing need is attributes, not heightfields. Flow, sediment, slope, wetness and erosion masks have to survive as per-texel or per-vertex fields that drive material layering and scattering.

### 2.6 Procedural materials

- **MaterialX:** 1.39.4 (Sept 2025) added hex-tiled images, 2D fractals, new pattern nodes and OpenPBR Surface 1.1. 1.39.5 (May 2026) added *Slang shader generation*, flake nodes and retro-reflective BSDFs, and OpenUSD 26.08 (2026-07-20) builds against it ([MaterialX town hall 2026 deck](http://materialx.org/assets/ASWF_VTH2026_MaterialX_OpenPBR_Final.pdf); [OpenUSD changelog](https://github.com/PixarAnimationStudios/OpenUSD/blob/release/CHANGELOG.md)). OpenPBR 1.2 is feature-complete, and glints and thin-walled translucency are candidates for 1.3. How complete Slang code generation is was not stated; this engine's shaders are single-source Slang, so it matters directly.
- **Agents writing material graphs:** [VLMaterial (ICLR 2025)](https://arxiv.org/pdf/2501.18623) produces Blender material programs from an image, and [MultiMat (ICLR 2026)](https://arxiv.org/html/2509.22151) synthesises Substance graphs from images with constrained tree search. ProcFunc's BlenderGym material-editing results are in 2.3. All are research-grade and Blender- or Substance-bound. No evaluation of agents writing raw shader code at film quality was found.
- **Studio practice:** *Elio*'s looks came from custom shader code (time cycles, ray-marched 4D fractals, groomed hex-tiling), not from stock node graphs. A code-authored material system has to admit arbitrary shader functions, not only a fixed node vocabulary.

### 2.7 Quality: code-authored versus scanned or sculpted

**No controlled study comparing procedural with scanned or sculpted assets was found** (gap). Infinigen's photorealism claims rest on downstream depth and stereo transfer, and the Infinigen Indoors rater study confounds layout with asset and lighting quality ([CVPR 2024](https://arxiv.org/pdf/2406.11824)). The proxy evidence points one way:
- Scans win on micro-detail and real material response.
- Procedural wins on variation, scale, editability, animation-readiness (clean topology, metric UVs, attributes for rigging and shading) and determinism.
- Agents writing procedural code get silhouettes right, but structural integrity and fine detail lag.
- Studios combine all three: procedural structure, hand or scanned hero detail, and procedural shading driven by attributes.

### 2.8 Operator set and data model this requires from an engine

- **Geometry kinds:** subdivision meshes with creases and corners, face sets and holes; curves (linear and cubic, per-vertex width and normal; hair, grass, cables, line art); point clouds; instancers that nest and carry per-instance attributes; sparse volumes (density, temperature, velocity, SDF); heightfields; Gaussian splats; tet meshes for simulation.
- **Attributes:** arbitrary named attributes on point, vertex (face-corner), face, edge, curve, instance and whole-object domains. Types run from scalars through matrices and quaternions to strings and dictionaries, with USD primvar interpolation (constant, uniform, varying, vertex, faceVarying). Two attribute uses are what feature pipelines actually lean on: a stable **id**, so randomisation stays the same when counts change, and **rest position and rest normal** (Pref/Nref), so procedural textures stick to deforming surfaces. Materials must be able to read all of these.
- **Operators (agent-callable, pure, seeded):**
  - CSG (Manifold) and SDF operations (VDB mesh↔SDF, boolean, offset, fillet, advect)
  - subdivision and quad remesh
  - scattering by density attribute on surfaces and in volumes, and instancing with per-instance attributes
  - curve sweep, resample and frames
  - deformers (bend, twist, lattice, wrap, skinning)
  - metric UV unwrap with a triplanar fallback
  - attribute transfer, noise and fractal fields, erosion, growth (L-systems, space colonisation)
- **Where evaluation happens:** studios bake procedural results to USD and animate assets with value clips. *Elio* and *Elemental* evaluate time inside shaders and clips. An engine whose frames are pure functions of time can evaluate deterministic procedural operators per frame, which a baked pipeline cannot do cheaply (see Frontier openings).

### 2.9 What this implies for the goal

- A modelling department written as code is credible in late 2026 for environments, architecture, terrain, vegetation layout, props and hard-surface set pieces. It is not yet credible for hero organic and character modelling at feature quality: CAD surface IoU is 0.1–0.2, and benchmarks still find floating and disconnected parts. Hero characters will come from generated assets plus retopology (section 1), from ingest, or from a human-steered loop.
- The quickest route to studio-like breadth is to drive existing procedural ecosystems headlessly (Infinigen and Blender for organics and interiors, Houdini Engine for remeshing, terrain and scattering) as **build-time geometry materializers** whose outputs are content-addressed. Engine-native operators are needed only where per-frame evaluation or sub-second iteration matters.
- The authoring API for geometry should follow ProcFunc's measured lesson: pure functions, explicit inputs, a seeded generator, effects returned as values. This already matches the engine's closed-IR discipline.

### 2.10 Frontier openings (proposals)

1. **Procedural fitting to a generated reference.** An image model produces concept frames, and the agent writes or edits a procedural generator, then closes the loop by rendering and comparing about once a second until silhouette, proportion and material match. *Feasibility evidence:* InfiniDream already uses image-model references; 3DCodeBench's image track and inverse-PCG papers show the loop works at object level. *Experiment:* 20 hero props, each made three ways (procedural fitted to a reference, image-to-3D plus cleanup, ingested library asset), scored blind at 4K close-up for silhouette, detail, topology and animatability.
2. **Learned generators as procedural functions.** Terrain Diffusion shows a learned model can offer a noise-like interface: seed-consistent, random access, unbounded. Inside the IR, such a model is a deterministic function of (seed, coordinates) whose output is cached by content. Extending this to textures, rock and bark detail, and vegetation is open. *Experiment:* wrap Terrain Diffusion as a resident-resource generator and measure determinism across GPUs and the cost per tile.
3. **Time-varying procedurals inside the frame function.** Growth, blooming (*Elemental*'s Vivisteria) and breathing architecture (*Elio*) evaluated per frame on the GPU from closed-IR operators instead of baked caches. This is cheap where studios pay for per-shot caches. *Experiment:* a space-colonisation growth animation evaluated per frame on the GPU, measuring frame cost against a baked USD cache in package size and render time.
4. **A per-production generator library that accumulates.** Agents keep a versioned library of generators that grows across videos (the "asset library is code" idea; 3DCodeVerse's 2M programs serve as a retrieval corpus). *Experiment:* track reuse rate and quality drift over a season of videos.

### 2.11 Open unknowns needing an experiment

- Close-up quality at 4K of agent-procedural hero assets against generated and scanned ones (no published study exists).
- Whether Blender and Houdini cooks are byte-reproducible across versions and platforms. This decides whether they can be materializers with content-addressed outputs or need pinned binaries and recorded outputs.
- Cold-start and cook latency of Blender `-b` and of Houdini Engine through HAPI for typical generators, against an engine-native operator path. This sets which operators must be native to keep a loop of about one second.
- Whether agents writing Slang or MaterialX procedural materials directly reach the quality of Substance-graph materials.

## 3. Asset libraries to ingest

### 3.1 What exists (checked 2026-12-12/13)

| Library | Content and scale | Formats | Terms | Programmatic access |
|---|---|---|---|---|
| **Poly Haven** | 1,003 HDRIs, 875 PBR texture sets, 522 models (counted from the public API on 2026-12-13) | glTF/blend/fbx, EXR/HDR, texture maps at several resolutions | CC0 | Free [public API](https://github.com/Poly-Haven/Public-API), commercial use included. Live-API users must credit Poly Haven and send a unique User-Agent ([ToS](https://github.com/Poly-Haven/Public-API/blob/master/ToS.md)). *Demonstrated* |
| **ambientCG** | CC0 PBR materials, HDRIs, models (count not verified) | Texture sets | CC0 | API v1–v3, but "run by one person… potentially not as reliable or stable" ([docs](https://docs.ambientcg.com/api/)) |
| **Quixel Megascans and Megaplants** (on Fab) | Scanned surfaces, 3D assets, plants; about 23,000 assets per secondary reports | FBX, textures up to 8K (format details not re-checked) | **Full library free on Fab since 2026-11-05, and "all Quixel assets can now be used to train AI models"** ([Quixel](https://quixel.com/news/update-megascans-are-going-free-again)). Fab Standard License: "any compatible tools (usage is not limited to Unreal Engine)", commercial use allowed, no standalone redistribution ([Fab EULA summary](https://www.fab.com/eula)). Assets claimed before Fab stay under the older Unreal-only terms (secondary) | **No public Fab download API.** Community tools use undocumented launcher endpoints ([fab-downloader](https://github.com/Fobal/fab-downloader); weak). Bulk ingest needs a one-time human or assisted step |
| **Sketchfab** | Over 1M free models per the [Download API page](https://sketchfab.com/developers/download-api); over 700,000 CC-licensed per the [guidelines](https://sketchfab.com/developers/download-api/guidelines) (Sketchfab's own pages disagree). Quality varies widely | API serves glTF, GLB and USDZ only, not source formats | CC licences; attribution must follow the asset. **Sold by Epic to KitBash on 2026-08-10, "no changes" announced** ([Sketchfab blog](https://sketchfab.com/blogs/community/kitbash-acquires-sketchfab-and-artstation/)) | REST Download API with OAuth user authentication; unauthenticated app access by arrangement |
| **Objaverse-XL / Objaverse++** | Over 10M objects of mixed quality and licence; a 1.3M heuristic high-quality subset ([paper](https://objaverse.allenai.org/objaverse-xl-paper.pdf)); Objaverse++ adds quality annotations and an approximately 50k high-quality subset ([ICCV 2025 workshop](https://arxiv.org/html/2504.07334v1)) | Mixed | Per-object licences | Bulk download. Suited to retrieval, reference and training, not hero ingest |
| **Production scenes** | Moana Island (WDAS): 90M unique quads and triangles, over 15B primitives instanced; USD v2.1 (2022) with RenderMan bindings; 2018 original is OBJ plus Ptex ([CG Channel](https://www.cgchannel.com/2022/02/download-disneys-usd-version-of-moanas-motunui-island/)); research and benchmarking licence only. **ALab** (Animal Logic, now maintained by Netflix Animation Studios): 300+ assets, two animated characters, shot cameras, baked procedural fur and fabric ([Animal Logic](https://animallogic.com/technology/alab/)). **DPEL** ([dpel.aswf.io](https://dpel.aswf.io/)): Intel 4004 Moore Lane (USD house, interior and exterior), Intel Volumetric Cloud Library (30 VDB clouds, from under 1 MB to over 8 GB), NVIDIA MaterialX Teapot and Lion, Adobe OpenPBR Shader Playground, AWS *Spanner* character and airship (Maya rigs, groom); ASWF Digital Assets License v1.1 by default. **OpenUSD samples:** Kitchen Set, City Set (point-instanced), UsdSkel examples, [USD-WG assets](https://github.com/usd-wg/assets) ([OpenUSD downloads](https://openusd.org/release/dl_downloads.html)). Disney [Clouds](https://www.disneyanimation.com/resources/clouds/) (volumetric) | USD, MaterialX, VDB, Ptex/UDIM, Maya | Mixed; mostly research and education | Direct download |
| **Scientific** | [NASA 3D Resources](https://science.nasa.gov/3d-resources/) (free under NASA media guidelines, mirrored on GitHub); [CGI Moon Kit](https://svs.gsfc.nasa.gov/4720) (LOLA displacement, LROC colour); [USGS 3DEP](https://www.usgs.gov/3d-elevation-program); [JHTDB](https://turbulence.idies.jhu.edu/home) (multi-terabyte turbulence direct numerical simulation, HDF5 cut-outs and web-service queries); [IllustrisTNG](https://www.tng-project.org/data/) (cosmological simulations, API); [Smithsonian 3D](https://3d.si.edu/); RCSB PDB (Pixar built *Elemental* buildings from PDB molecules) | Meshes, rasters, HDF5 grids and particles, PDB/mmCIF | Mostly public domain or open | APIs and bulk download |

Intel Sponza is widely used as a benchmark but was not re-checked in this session.

### 3.2 What a USD-native ingest must handle

- **The standard to conform to:** AOUSD **Core Specification 1.0** (2025-12-17) defines the grammar, data types and a normative composition algorithm, and is the minimum an implementation must meet to claim compliance ([AOUSD](https://aousd.org/blog/foundations-of-open-3d-development-introducing-aousd-core-specification-1-0/)). The 1.1 roadmap covers materials, geometry, physics, and a new characters, motion and interactivity group (2026-03-25, [Linux Foundation](https://www.linuxfoundation.org/press/aousd_prmarch2026)). The current release is OpenUSD **26.11**; 26.08 shipped 2026-07-20.
- **Composition:**
  - layers, references, inherits and specializes
  - **payloads**, loaded on demand: the unit of out-of-core loading
  - **variant sets**, resolved at build by the agent's selection
  - **native instancing** (instanceable prims) and **PointInstancer** (the Moana scale depends on both)
  - **value clips**, which *Elemental* used for asset-level animation with per-shot offsets
  - time samples and `TsSpline` animation curves (revised throughout 25.x–26.x)
- **Geometry:** meshes with subdivision scheme, creases and corners, GeomSubsets, primvars with every interpolation, BasisCurves, Points, TetMesh, UsdVol fields backed by OpenVDB. **UsdVolParticleField3DGaussianSplat** arrived in USD 26.03 (2026-02-24) with a reference splat renderer (`hdParticleField`) and a ray-hit-distance sorting hint in 26.05. *Demonstrated (changelog).*
- **Materials:** UsdShade with MaterialX networks (UsdMtlx, MaterialX 1.39.5 in 26.08), OpenPBR, UsdPreviewSurface as fallback, and textures in UDIM and **Ptex** (the Moana original is Ptex). Colour spaces must survive ingest.
- **Lights and cameras:** UsdLux (including light linking and filters) and physical camera attributes.
- **Characters:** **UsdSkel** (skinning, blendshapes, joint animation; Hydra 2.0 imaging since 25.05). **OpenExec** is a new USD-native computation system. The preview in 25.08 (2025-07-31) brought "computational behaviors… published for USD schemas", with caching and sparse invalidation; **invertible rigs** followed in 26.08 (2026-07-20) ([changelog](https://github.com/PixarAnimationStudios/OpenUSD/blob/release/CHANGELOG.md); [OpenExec overview](http://openexec-overview.pixar.com/)). Rigs authored in Maya, such as the DPEL *Spanner* characters, still cannot be ingested without the DCC.
- **Also:** UsdSemantics labels (25.02); generative procedural prims (`UsdProcGenerativeProcedural` plus Hydra `hdGp`), which expand child prims at scene-index time ([API docs](https://openusd.org/dev/api/class_hd_gp_generative_procedural.html)).
- **Scale:** Moana is 15B primitives once instances are expanded. An ingest that flattens instancing, or loads every payload eagerly, cannot hold it. Instancing, payload boundaries and texture mip tiles have to survive into the package and onto the GPU.

### 3.3 What this implies for the goal

- Ingest covers photoreal natural content well (Megascans, Megaplants, Poly Haven, scientific data) and stylized feature-animation content poorly. ALab is the one production-grade stylized set, and no ingestible Pixar- or Spider-Verse-class asset library exists. Stylized worlds must come from generation, procedural code and per-show shading (sections 1, 2, 5).
- Licences do not constrain choices (owner's ruling), but two access facts shape the materializer:
  - Megascans has no public download API, so its ingest is a one-time mirror into the blob store, not a call made on demand.
  - Fab's licence forbids standalone redistribution and CC-BY requires attribution, so where the blob store's durable remote lives, and whether it is public, matters for those blobs. This is for the owner to decide.
- USD composition runs at build time in C++. The closed package keeps instancing, payload byte ranges, clip structure and MaterialX networks compiled to Slang, so the Python-free render side never sees USD's dynamic layers.

### 3.4 Open unknowns needing an experiment

- Ingest Moana USD and ALab end to end, and measure build time, package size, and resident memory and frame time at 4K, with instancing kept against instancing flattened.
- How complete MaterialX 1.39.5 Slang generation is on OpenPBR and on the DPEL MaterialX samples, against this engine's own Slang path.
- Whether OpenExec rig computations can be lowered into the engine's closed expression IR, so a rig evaluates per frame without Python, or must be baked.

## 4. Layout, set dressing, cinematography and lighting by agents

The test for each technique is whether a department's output can be **controlled entirely through code**, with a human free to steer (give direction, pick among options, approve a colour script). Full autonomy is not the bar. For each technique the section covers:
- whether it can be driven headlessly;
- which knobs a program or a steering human sets;
- where studio practice depends on interactive GUI work;
- what code-first substitute exists.

### 4.1 What the departments actually do, and where the GUI is load-bearing

**Lighting is a hierarchy of rigs.**
- Practitioner accounts describe three kinds of shot ([Brejon, *CG Cinematography* ch. 5](https://chrisbrejon.com/cg-cinematography/chapter-5-master-lighting/); practitioner; claimed):
  - a **master shot**, lit from scratch from a colour key to set the sequence's mood;
  - **key shots**, which refine the master for a new angle;
  - **child shots**, which are "copy-paste-render".
- The same account says masters should be approved before work is handed out, and that one rig across every angle "will not give you a proper cinematography".
- Blender Studio reduces lights to key, key-soft, fill and rim, each with an RGB value per scene stored in a library file linked into every shot, so a change reaches all of them on re-render. Per-shot cheats go through Python and an override add-on ([Blender Studio pipeline, 2023-10-20](https://studio.blender.org/tools/pipeline-overview/shot-production/lighting); demonstrated).
- Pixar's *Smash and Grab* shared lighting across a sequence through a "layered inheritance system" of Houdini digital assets ([SIGGRAPH 2017](https://history.siggraph.org/wp-content/uploads/2022/09/2017-Talks-Serritella_Smash-and-Grab-Off-the-Rails-Filmmaking-at-Pixar.pdf); demonstrated).
- A 2021 Pixar talk organises shading in USD as asset, set, sequence and shot components ([UsdShade in the Pixar Pipeline](https://dl.acm.org/doi/fullHtml/10.1145/3450623.3464670); weak on this detail).
- Animal Logic built a USD lighting workflow from Grip, a USD-native library for procedural edits, and Filament, a Qt front end ([SIGGRAPH 2020](https://animallogic.com/technology/publications/grip-and-filament-a-usd-based-lighting-workflow/); demonstrated).

**Layout and camera.**
- Arcane treated storyboards "like live-action previs", "didn't rely heavily on virtual cameras", and kept a "bible" of camera rules ([AWN, 2025-01-21](https://www.awn.com/animationworld/unveiling-arcane-conversation-pascal-charrue-and-alexis-wanneroy); primary interview; claimed).
- *KPop Demon Hunters* scattered props across Seoul procedurally, from satellite data, in Houdini ([80.lv](https://80.lv/articles/take-a-behind-the-scenes-look-at-the-making-of-kpop-demon-hunters); weak).

**Where the GUI matters, and why it doesn't bind us.**
- Studios rely on interactive lighting sessions, hand cheats per shot, painted colour keys, and camera blocking in rough layout.
- Underneath, those GUIs edit data. Houdini's Light Mixer is a Qt panel over USD light attributes (intensity, exposure, colour, colour temperature, solo and mute), configured through JSON ([SideFX docs](https://www.sidefx.com/docs/houdini/nodes/lop/lightmixer.html); demonstrated). The GUI is a viewer and a set of sliders, not where the truth lives.
- In a code-authored engine, master, key and child shot inheritance is simply functions and parameter overrides in the script. Here a code-first design is ahead of studio tooling, not behind it.

### 4.2 Evidence: multimodal agents composing scenes (layout and set dressing)

| System (date) | Approach | Evidence | Status |
|---|---|---|---|
| LayoutGPT (2023) | LLM outputs numeric poses | 83.8% collision-free, but only **24.2% inside the room boundary** (in LayoutVLM's evaluation) | Demonstrated failure |
| Holodeck (CVPR 2024) | LLM proposes relational constraints; a search solver places objects | 8.1% inside the boundary; search "ineffective with many assets and rigid constraints" | Demonstrated failure at scale |
| I-Design (2024) | Agent builds a scene graph; a solver places objects | 34.3% inside the boundary | Demonstrated |
| **LayoutVLM** ([CVPR 2025, arXiv 2024-12-03](https://arxiv.org/html/2412.02193v1)) | VLM writes code for initial poses and spatial relations; **differentiable optimisation** then enforces physics and the relations | **94.9% inside the boundary**; semantic-alignment score 58.8 against 18.0 for the best baseline | Demonstrated (author-reported, code open) |
| SceneCraft ([2024-03](https://arxiv.org/abs/2403.01248)) | Scene graph turned into Python constraint scripts; GPT-V critiques renders; reusable function library | No numbers in the abstract | Claimed |
| Infinigen Indoors ([2024-06](https://arxiv.org/abs/2406.11824)) | Constraint language and solver over procedural assets | Photoreal rooms | Demonstrated (section 2) |
| 3D-Generalist ([2025-07](https://arxiv.org/abs/2507.06484)) | VLM policies act on layout, materials, **lighting** and assets; self-improving fine-tune | Off-the-shelf VLMs "often struggle to generate action code that reliably improves" the scene | Demonstrated, after fine-tuning |
| Holodeck 2.0 ([2025-08](https://arxiv.org/abs/2508.05899)) | Style-conditioned asset per object (realistic, cartoon, anime, cyberpunk); edits from language feedback | Returned 70 of 70 scenes, against 44 and 14 for baselines | Partly demonstrated |
| SceneWeaver ([NeurIPS 2025](https://arxiv.org/abs/2509.20414)) | Planner over tools; self-reflection on physical plausibility, realism and semantics | 36.5 objects per scene on average; "substantial computational overhead" | Demonstrated (author-reported) |
| SceneOrchestra ([ECCV 2026, 2026-04](https://arxiv.org/abs/2604.19907)) | A trained orchestrator outputs the whole tool-call sequence at once, with no render-and-review per step | Claims better quality and lower latency | Claimed |

**Physical validity is still the weak point.**
- **3DCodeBench** ([2026-05-31](https://arxiv.org/html/2606.01057)), demonstrated:
  - Renders that succeed still have "disconnected or floating 3D geometric components".
  - Multi-turn refinement raises executability from 0.70 to 0.97.
  - Most failures are Blender API changes.
  - On the paper's table GPT-5.5 has the highest Elo, 1163. The live leaderboard ranks Fable 5 first at 1230.
- **ScIntBench** ([2026-10-27](https://arxiv.org/abs/2610.37326v1)) ran prescribed manipulations in a physics simulator. Demonstrated.
  - A system near-perfect on static plausibility completed only **11.54%** of interactions; the best completed 36.92%.
  - 7 of 12 systems produced scenes that support no interaction at all.
  - Film needs less interactivity than robotics, but the test exposes hidden defects (fused meshes, fake drawers) once characters touch the set.

**Spatial perception sets the ceiling.**
- **MultiView-Bench** ([2026-07](https://arxiv.org/abs/2607.08970)): VLMs handle 2D relations within one image well and struggle with 3D relations and with combining views. Letting the model *choose* its views adds 12–27 points (demonstrated).
- **BlenderGym** ([CVPR 2025](https://arxiv.org/html/2504.01786)): humans beat every VLM on every metric. The best verifier agreed with humans at 0.66, against 0.79 between humans (mid-2025 models; demonstrated).

### 4.3 Evidence: cinematography

**VibePrevisBench** ([arXiv 2611.15789](https://arxiv.org/abs/2611.15789), 2026-11-11, v2 2026-11-18; checked with Exa) is the most relevant current evidence. Demonstrated.

*Setup:*
- 242 tasks; 11 frontier coding agents turned scripts, photos, continuations and reference videos into multi-shot Blender scenes.
- Rule-based checks of the exported scene ran against hidden ground truth in nine dimensions, followed by a VLM screen check. Lighting and appearance were not scored.

*Scores:* GPT-6 Astra 77.7, GPT-6.1 Sol 76.1, Gemini 4 Argon 75.0, Opus 5.5 74.1.

*Hard requests revert to the common choice:*
- 66% of low-angle shots came out at eye level.
- Only 4% of orbits stayed orbits; 47% became sideways moves.
- One tilt shot failed for all 11 agents.
- Every agent put 32–41% of shots at the wrong camera height.
- The best agents added extra cuts in 55% of video runs.

*Looking at renders does not help:*
- Agents viewed 13–40 images per run. The third that looked most scored only 0.8 points higher.
- In 1,377 of 2,582 runs, the agent said its render matched the reference. Those runs got camera angles wrong just as often as the rest.
- The VLM judge gave 95.5 to a scene shot from the wrong height; the rule-based check caught it.
- The authors' conclusion: "agents inspect their own renders but fail to correct their errors". Agents need "explicit checks for challenging requests, and item-by-item verification of renders against the brief".

**Other cinematography evidence.**
- [CineRecon](https://arxiv.org/abs/2610.16577) (2026-10-12): 12 models rebuilding reference videos as editable 3D scenes fail across camera and dynamic consistency.
- [ShotBench](https://arxiv.org/abs/2506.21356) (NeurIPS 2025): the best of 24 VLMs scored under 60% on shot size, angle, lens and lighting type.
- [CameraBench](https://arxiv.org/abs/2504.15376) (NeurIPS 2025): VLMs miss geometric camera-motion primitives.
- Agent systems (all claimed): [FilmAgent](https://arxiv.org/abs/2501.12909) (2025-01), [Cutscene Agent](https://arxiv.org/abs/2604.25318) (2026-04, drives the engine through MCP) and [CineU](https://arxiv.org/abs/2610.38468) (2026-10, Unreal).

**The lens and exposure model is already standard data.** OpenUSD's `UsdGeomCamera` defines ([API](https://openusd.org/release/api/class_usd_geom_camera.html); demonstrated):
- focal length and apertures;
- `fStop`, `focusDistance`, shutter open and close;
- an exposure set: ISO, time, f-stop and responsivity.

### 4.4 Evidence: lighting

- **Colour:** BlenderGym found that even strong closed VLMs fail to produce lighting with accurate colours (2025).
- **AutoLight** ([arXiv 2612.12511](https://arxiv.org/abs/2612.12511), 2026-12-08, TOG; game studio with academic co-authors; checked with Exa) is the key result. Author-reported; demonstrated.
  - *Method:* an image model lights a render of the unlit scene, and AutoLight recovers lights that reproduce that target **in the renderer's own light types**, so artists can keep editing them. The renderer is not differentiable, so AutoLight builds a differentiable stand-in from measured light responses. It alternates gradient steps with inserting and removing lights.
  - *Results:* across eight views of four scenes from a game in production, it matched ground-truth lighting and AI-generated targets in one to three minutes per view.
  - *Against an agent:* the paper reports light agreement of 0.915, against 0.692 for a GPT-6 Astra agent driving the engine through MCP by eye. The agent took about 1,743 s and about 6.2M tokens (about $9), and used 17.3 lights where ground truth had 11.9.
  - *Limits:* no area lights or complex indirect light, one view at a time.
- **Per-light outputs make relighting a post step.**
  - OSL light-path expressions isolate one light's contribution, for example `C'obj''light1'` ([OSL LPE spec](https://github.com/AcademySoftwareFoundation/OpenShadingLanguage/wiki/OSL-Light-Path-Expressions); demonstrated).
  - Light groups in Cycles, Arnold, V-Ray, Redshift and Karma add up to the beauty pass, so lights can be rebalanced without re-rendering.
  - Radiance is linear in each light's emission, so intensity and colour edits are exact. Moving a light needs a re-render.
- **Generative relighting** is useful for making targets, not as ground truth (claimed): [LightLab](https://arxiv.org/abs/2505.09608) (2025-05) and [DiffusionRenderer](https://arxiv.org/abs/2501.18590) (2025-01).
- **Exposure:** no paper on agents setting exposure was found.

### 4.5 What has no automated counterpart yet

1. **Lighting motivated by the story and kept continuous across a sequence.** No benchmark scores continuity of light or colour across shots, and VibePrevisBench leaves appearance out.
2. **Authoring colour keys and colour scripts.** Existing work only extracts palettes from finished films ([KAIST, ICMR 2020](https://github.com/SuziKim/ICMR2020-MovieColorSchemer)). Pixar's *Elemental* generated colour palettes automatically per asset and shot (section 2.1), but that was variation within an approved script, not authoring the script.
3. **Adjusting a rig from the key shot to each child angle.** The inheritance is data; choosing the cheat each new angle needs is not automated.
4. **Set dressing that tells a story** (lived-in history, hero versus background props, guiding the eye). Benchmarks score collisions, boundaries and semantic match. DreamWorks dressed *The Wild Robot* "with the final frame in mind", including assets under ground planes (section 2.1).
5. **The harder camera grammar:** low angles, orbits, tilts, sticking to the shot count, and very likely the 180° rule.

### 4.6 Code-first control: what each department looks like headless

| Department output | Studio GUI practice | Code-first form | Knobs a program or steering human sets |
|---|---|---|---|
| Layout | Placing objects by hand in a DCC tool | VLM proposes relations, a solver places objects (the LayoutVLM pattern), the engine checks validity exactly | Relation list, bounds, density, hero objects, no-go zones |
| Set dressing | Houdini scatter, hand placement | Scatter and instancing operators with rule masks; procedural factories | Rules, densities, exclusion masks, seeds, asset palette |
| Camera | Virtual camera, previs blocking | A USD-style camera rig plus a **shot spec** the engine checks: shot size, pitch class, height, move type, subject's share of the frame, lens, focus | Spec fields; the human picks among rendered alternatives |
| Lighting | Interactive preview sessions; cheats per shot | Rig prims in master, key and child functions; per-light outputs; a solver fits them to targets | Rig template, colour-script targets, key-to-fill ratio, colour temperature, exposure |
| Colour script | Painted keys | Data: per-shot palette, value range, key-to-fill ratio, colour temperature, plus generated reference frames | Human approves the strip; the program enforces it |

### 4.7 Frontier openings (proposals, not demonstrated)

1. **Lighting as optimisation against a target.**
   - *Idea:* with per-light outputs, one render gives each light's exact response. A non-negative least-squares fit sets intensities and colours to match a target frame generated from the approved colour script, and the agent searches light positions.
   - *Evidence:* AutoLight, 0.915 against 0.692.
   - *Test:* on 20 shots, compare the solver, the agent by eye, and both combined, on target agreement, time and coherence across the sequence.
2. **Relighting as a post step agents can search.**
   - *Idea:* per-light outputs are written once; intensity, colour and exposure variants then cost only compositing. A human can steer from contact sheets of variants.
   - *Storage cost:* at 4K, half-float RGB is about 50 MB per light per frame, so search belongs at proxy resolution or on key frames.
   - *Exactness:* a post-relight equals a re-render only if light-selection probabilities don't depend on the edited intensities.
   - *Binding times:* light intensities and colours declared as typed runtime-input slots of the package would let a solver sweep them without rebuilding.
3. **Checkable shot specs instead of "looks right".**
   - *Idea:* the engine computes shot size, pitch and height class, move type, the subject's size on screen, cut count and the side of the 180° line, and returns pass or fail per item. The VLM judges only whether the shot reads.
   - *Evidence:* VibePrevisBench's rule checks caught errors its VLM judge scored 95.5.
4. **Layout as a pipeline: VLM, then solver, then exact validity checks, then VLM critique.**
   - *Idea:* the engine reports interpenetration, support contact, floating parts and boundary violations exactly.
5. **Diagnostic views that the critic chooses.**
   - *Idea:* at about 1 s per render, the agent asks for top-down orthographic views, ID and false-colour mattes, depth, contact maps and camera frusta.
   - *Evidence:* MultiView-Bench, +12–27 points.
6. **Sequence continuity as regularised optimisation.**
   - *Idea:* rig and grade parameters are shared across shots, deltas per shot are penalised, and the colour script acts as a constraint.
7. **Deterministic exposure.**
   - *Idea:* meter each shot from scene-referred luminance against key values from the colour script, and bake it at build time with temporal smoothing, so each frame stays a pure function of the package, time and settings.

### 4.8 What this implies for the goal

- **Architectural:**
  - lights and cameras (with the full USD-style lens and exposure model) as first-class parameter data in the IR;
  - light-group and light-path outputs, composited in linear radiance with tone mapping after the sum;
  - a scene-query surface the engine evaluates exactly (shot metrics, physical validity, exposure statistics).
- **Additive:** the lighting solver, the layout constraint solver, diagnostic render modes, variant contact sheets, and target frames from the materializer.
- **One contradiction with the brief.** Agents looking at frames do **not** reliably catch spatial and camera errors (VibePrevisBench, Nov 2026). Engine-computed checks, verified item by item, meet the brief's own rule for adding a mechanical checker: "a defect class agents looking at frames are observed to miss". This class is now observed.
- **A general lesson.** Where a target exists, optimisation beats a VLM tuning by eye, by a wide margin in quality, time and cost (AutoLight). VLMs and humans should set targets and judge readability; solvers should hit the numbers.

### 4.9 Open unknowns needing an experiment

- Whether an exact solver over per-light outputs, plus an agent searching light positions, beats AutoLight's interpolated version, including with area lights and strong indirect light.
- How much engine-computed shot-spec feedback improves camera accuracy on hard requests.
- Whether a VLM with diagnostic views can judge storytelling set dressing well enough that human steering is needed only occasionally.
- What per-light outputs cost in storage and bandwidth at proxy and final resolution, and how far a post-relight drifts from a re-render under the engine's light sampling.
- Whether humans rate sequence-regularised lighting above lighting done shot by shot.

## 5. Look development for stylized styles

### 5.1 How the reference looks were actually made

| Film (year) | Inside the renderer | Compositing | Hand-drawn or painted inputs | ML | Source |
|---|---|---|---|---|---|
| *Into the Spider-Verse* (2018) | Ink lines exported as polygon lines into Katana; lighting adjusts line thickness at render time | — | Artists draw lines | sklearn inside Houdini learned line placement "based on previous examples"; artists "start a shot with machine learning prediction and adjust only where needed" | [SideFX/Imageworks](https://www.sidefx.com/community/spider-man-into-the-spider-verse/) (vendor-hosted; production use) |
| *Across the Spider-Verse* (2023) | "Brush Bomber", an OSL node in Katana; hair system scattered strokes | Brush Bomber ported to Nuke GPU and C++; a 40-plus-node Stroke System "replaced more expensive 3D render techniques with an interactive comp solution"; procedural ink outlines, CMYK separation, hatching | Curves drawn on faces; Mari flow maps; paint simulation | — | [Foundry](https://www.foundry.com/insights/film-tv/across-the-spider-verse-nuke-mari-katana) (vendor; production use) |
| *Mitchells vs. the Machines* (2021) | Brushstroke-layering tool, with the lighting model rebuilt to suit it; watercolour outlines that respond to light | 2D FX painted over approved simulations | Art direction delivered as **six painted shader spheres** plus supplied brushstrokes; textures painted to match | — | [befores & afters, 2021-04-29](https://beforesandafters.com/2021/04/29/turning-a-painting-into-moving-images-reveals-a-lot-of-things/) (demonstrated) |
| *Puss in Boots: The Last Wish* (2022) | Edge breakup, graphic rims, stylised bokeh, brushstroke eye highlights; stepped animation in action scenes | Background-simplification filters | Hand-drawn 2D/3D FX | — | [SIGGRAPH 2023 talk](https://history.siggraph.org/learning/visual-style-of-puss-in-boots-the-last-wish-by-connors-jackson-van-opstal-necci-and-bouancheau/), [SIGGRAPH blog, 2024-02](https://blog.siggraph.org/2024/02/crafting-the-enchanted-universe-of-puss-in-boots-the-last-wish.html/) (demonstrated) |
| *The Wild Robot* (2024) | Normals, UVs and derivatives baked into groom curves; artist ramp shader that layers diffuse and specular separately into "accent" outputs; the renderer's display-filter compositor previews the look | "The final look came together in compositing" | **Doodle**: paint and sculpt in 3D, composed as reusable 3D sprites | — | [SIGGRAPH 2025 Talks](https://www.siggraph.org/wp-content/uploads/2025/08/Talks.html) (demonstrated) |
| *Arcane* (2021, 2024) | 3D | — | "Scratchy" hand-painted detail from the 2D art; 2D elements over 3D | — | [AWN, 2025-01-21](https://www.awn.com/animationworld/unveiling-arcane-conversation-pascal-charrue-and-alexis-wanneroy) (claimed; technique details weak) |
| *KPop Demon Hunters* (2025) | A CG take on anime faces | — | Substance materials | — | [Animation Magazine, 2025-06](https://www.animationmagazine.net/2025/06/the-directors-of-kpop-demon-hunters-take-us-backstage-of-their-netflix-sony-showstopper/) (claimed) |

**The common pattern.** Every look above combines four things:
1. Shaders written for the show, inside the renderer.
2. Rich extra render outputs feeding a compositing graph.
3. Hand-drawn 2D elements, placed in 3D or composited on top.
4. Art direction encoded as **examples**: painted spheres, comic-print references, colour keys.

None uses generative models for final pixels. The *Spider-Verse* writer has said there is no generative AI in the next film, and set this apart from the earlier ML tools, which were trained on the animators' own work ([TheWrap](https://www.thewrap.com/spider-man-beyond-the-spider-verse-no-ai-chris-miller/); press).

**GUI and hand-work dependencies, with code-first substitutes.** Studios draw and correct lines by hand, paint FX, paint textures in Mari, and tune the compositing graph interactively. The substitutes:
- procedural strokes and lines driven by surface attributes;
- 2D elements generated by the materializer and placed as 3D sprites;
- line placement learned from examples (the Spider-Verse precedent);
- the compositing graph written as code.

### 5.2 Specifying and keeping art direction without an art department

**The style bible as data.** A versioned set of:
- palettes and per-shot colour-script targets;
- a material library (MaterialX/OpenPBR looks plus non-photoreal parameters);
- parameter sets for the show's shading model (ramps, rim rules, line-width rules, stroke textures and densities);
- light-rig templates;
- OCIO grading looks;
- **approved style frames**.

A steering human approves the frames and the colour script; agents and solvers enforce them.

**Generated concept art and style frames.**
- **FLUX.2** ([BFL, 2025-11-25](https://bfl.ai/blog/flux-2)): up to 10 reference images, 4 MP.
- **Nano Banana Pro** ([Google, 2025-11-20](https://blog.google/innovation-and-ai/products/nano-banana-pro/)): up to 14 references, 2K and 4K output, and edits to lighting, camera and grade.
- Both make consistency claims as vendors; no independent evaluation was found.
- Both can *edit a render*, so a style frame can share the scene's exact geometry and camera. That makes it a target to fit against (5.5).

### 5.3 Restyling rendered frames with image and video models (late 2026)

**Runway Aleph 2.0** (released 2026-06-02; official docs checked with Exa: [models](https://docs.dev.runwayml.com/guides/models.md), [pricing](https://docs.dev.runwayml.com/guides/pricing/), [inputs](https://docs.dev.runwayml.com/assets/inputs/), [editing guide, 2026-10-22](https://dev.runway.com/learn/edit-and-finish-video-api)). Demonstrated as a product.
- **Input:** clips of 2–30 s at **30 fps or lower**.
- **Output:** at the source's resolution, **up to 1080p**.
- **Controls:**
  - up to 5 keyframe images;
  - edits limited to a time range;
  - a seed that "gives a similar edit again", not an identical one.
- **Price:** $0.28 per second, with a minimum per request.
- **Same endpoint:** Kling 4.0 (720p or 1080p, up to 10 references) and Kling O3 (a 4K tier, clips of 10 s or less).
- **Fit with 4K60:** 60 fps masters cannot go through Aleph directly, and no edit model documents 4K60.

**Luma Ray3.2 Modify Video** ([Runware docs, 2026-06-09](https://runware.ai/docs/models/luma-ray3-2/guides/editing-video)): strength bands and keyframes. Luma's motion-keeping claim against Runway comes from its own evaluation (claim).

**Research.**
- **VISTA** ([2026-05-17](https://arxiv.org/abs/2605.17312)) states that methods propagating keyframes "drift and flicker under occlusions, disocclusions and long-term motion".
- FreeViS (ICLR 2026) and VideoStylist (2026-03) report only their own results.
- Video conditioned on render buffers (all claimed):
  - [Cosmos-Transfer2.5](https://github.com/nvidia-cosmos/cosmos-transfer2.5): depth, edges and segmentation; NVIDIA reports less drift over long clips.
  - [AlayaRenderer-Flash](https://arxiv.org/abs/2607.18703) (2026-07): G-buffer streams to RGB at 31.5 FPS.

**What is missing.** No independent quantitative measurement of temporal stability for restyling CG was found.

**Fit with the engine.** A restyle would be a paid, content-addressed asset, which fits the existing path for generated video cuts. But:
- any upstream edit invalidates it;
- iteration goes from about a second to minutes, and costs money each time;
- 4K60 would need upscaling and frame interpolation, each adding its own temporal artefacts.

### 5.4 Looks produced inside the renderer

- **Exemplar-guided stylisation:**
  - [StyLit](https://dcgi.fel.cvut.cz/~sykorad/stylit) (SIGGRAPH 2016) transfers an artist's painted sphere onto a 3D render, using a path tracer's light-path channels as guides, so each lighting effect gets its own painted treatment. [EbSynth](https://github.com/jamriska/ebsynth) applies the same approach to video keyframes.
  - *Mitchells*' painted shader spheres show studios already specify style this way.
  - Demonstrated research; patch synthesis risks temporal flicker.
- **Fitting filter parameters:** [WISE](https://arxiv.org/abs/2207.14606) (ECCV 2022) makes XDoG, toon, watercolour and oil filters differentiable and fits their parameters to a reference. Its reference implementations are GLSL shaders (demonstrated).
- **Production practice is overwhelmingly renderer plus comp** (5.1).
  - *Strengths for this engine:* deterministic; temporally coherent when strokes are anchored in object space; native 4K60; about 1 s iteration; code-editable.
  - *Known hard problems:* keeping strokes coherent over time (the "shower-door" effect); extracting silhouette, crease and suggestive lines with attributes an artist can control; stepping animation on twos per element under a smooth camera; mixing frame rates between elements.

### 5.5 Frontier openings (proposals, not demonstrated)

1. **Inverse look development: fit an in-renderer shader to generated, approved style frames.**
   - *Idea:* the materializer edits the engine's own renders into style frames, keeping their structure. A human approves a handful. A fitter optimises the show's shading parameters (ramps, rims, stroke density and orientation fields, line widths, palette maps) and the compositing graph until the renderer reproduces them. Every frame then renders deterministically at 4K60.
   - *Evidence:* WISE (differentiable filter fitting), AutoLight (fitting through measured responses with a non-differentiable engine), StyLit (transfer guided by light paths).
   - *Test:* 10 style frames across three looks, compared with a video-restyle baseline on style similarity, flicker (warping error), preference and render cost.
2. **A painted "shader ball" per show, transferred in-engine.** A StyLit-style GPU pass, with a per-show sphere painted by an image model and broken down by light-path channel.
3. **Generated 2D elements as 3D assets** (the Doodle analogue): FX sequences, brush alphas and sprite sheets from the materializer, placed and lit by the engine.
4. **Learned line placement:** line offsets predicted from rig and pose, trained on examples drawn on a few key poses.
5. **Generative restyling limited to bounded layers:** restyle painted backgrounds or FX conditioned on render buffers, and bake the result as an asset.
6. **Style adherence as a checkable spec:** per-shot palette ΔE against the colour script and style-embedding distance to the approved frames, fed back item by item (agents' self-assessment is unreliable; section 4.3).

### 5.6 What this implies for the goal

- **Architectural:**
  - rich extra outputs as a standard part of every frame (light groups and light-path channels, IDs, normals, curvature, object-space coordinates, surface parameterisation for anchoring strokes, depth);
  - a **deterministic GPU compositing graph inside the closed package**;
  - first-class non-photoreal rendering: shading models pluggable per show, line rendering whose attributes lighting can control, instanced stroke primitives, and animation stepping and frame rate per element, independent of the camera.
- **Additive:** style frames and shader balls from the materializer, style fitters, style-adherence metrics, and generative restyling as a bounded, baked-asset path.
- **Positioning:** generative restyling should not be the main path at 4K60. Official limits confirm it: 1080p, at most 30 fps input, 30 s clips, seeds that reproduce only approximately. The frontier is fitting the look *inside the renderer* to generated references, which studios cannot do in a one-second loop.

### 5.7 Open unknowns needing an experiment

- How close inverse look development gets to an approved painterly or ink style frame with a bounded set of parameters, and whether the result holds steady in motion.
- The measured flicker of the best late-2026 video restyle on this engine's renders, compared with an in-renderer look.
- Whether multi-reference image models keep a style consistent across 50 or more style frames.
- Which way of anchoring strokes stays coherent under deformation and camera moves at an acceptable cost per frame.
- How much of an Arcane-class hand-drawn feel generated 2D elements plus procedural breakup can deliver before a human paint-over becomes necessary.

## 6. What the engine must provide, and what is costly to add later

This section draws on sections 1–5. Each item is marked **[A] architectural**: it touches a contract below or around the package (the IR, frame description, material contract, resolve, lockfile semantics, or the GPU layer's pass and resource vocabulary), so building on top of it first makes it costly to change. Or it is marked **[+] additive**: a new operator, importer, provider adapter or tool that can land at any time.

The judgement is made against the engine's standing design:
- a closed, Python-free package;
- frames as pure functions of package, time and settings;
- resident resources that are hash-addressed and loadable by byte range;
- a material defined as a function of a surface point with an explicit footprint;
- a materializer whose pinned bytes are the truth;
- an `EvaluatedScene` for exact, off-render-path queries.

### 6.1 Department by department: the code-controlled answer and what it needs

| Department | Code-controlled answer, late 2026 | Ready for | Engine and materializer needs |
|---|---|---|---|
| **Modelling: environments, props** | Agent-written procedural generators (Infinigen 2, ProcFunc-style libraries, Houdini Engine); generated meshes (Hi3D, Meshy, Tripo, Hunyuan, TRELLIS.2); ingest (Megascans, Poly Haven) | Background and mid-ground now; hero props with material rebuild and fitting to references | Attribute geometry [A], nested instancing [A], displacement and level of detail [A], subdivision with creases [+], CSG and SDF [+], operator library [+], build-time geometry materializers [A, lockfile semantics] |
| **Modelling: characters** | Generated body plus provider auto-rig (game-grade linear-blend skinning); UsdSkel ingest | Background and secondary characters; **no verified route to hero deformation topology or face rigs** | Deformers evaluated in the IR [A], UsdSkel import [+], blendshapes and correctives [+] |
| **Surfacing and look development (photoreal)** | MaterialX/OpenPBR plus procedural patterns plus agent-written shader code; generated PBR after de-lighting; materials fitted against generated references | Props and environments now, with fitting | Material input record (attributes, ids, rest position, spaces, ray type, time, footprint) [A]; MaterialX→Slang codegen [+]; texture streaming, UDIM, Ptex conversion [+, byte ranges reserved] |
| **Look development (stylized)** | Per-show shading models, lines and strokes, extra outputs into a compositing graph, art direction as approved style frames; inverse look development (fitting) | Requires engine features that do not exist yet; studio precedent is all renderer plus comp, none generative | Shading-model extension point that can read the light loop [A]; line and stroke primitives [A]; per-element time stepping [A]; GPU compositing graph in the package [A]; style fitter [+] |
| **Rigging** | Provider auto-rigs; research rigging models; OpenExec (USD-native rig computation: preview 25.08, invertible rigs 26.08) | Bodies (game-grade); not faces | Rig evaluation as closed-IR computation, or baked [A]; OpenExec lowering [+, later] |
| **Layout and set dressing** | VLM proposes relations; a differentiable or constraint solver places objects (LayoutVLM: 94.9% inside the room boundary, against 8–34% for LLM-only); procedural scattering by attribute; exact validity checks | Plausible interiors and natural sets; storytelling dressing needs critique and a steering human | Exact scene queries on `EvaluatedScene` (contact, penetration, support, bounds) [A-lite]; physics settling at build (Phase 3) [+]; stable instance ids [A] |
| **Camera** | USD-style camera with lens and exposure model; **shot specs the engine checks** (size, pitch and height, move type, cut count, 180° side) | Basic staging now; hard requests fail systematically, and agents do not catch it by looking (VibePrevisBench) | Camera as IR data [+]; shot-metric queries [A-lite]; diagnostic views (orthographic, mattes, frusta) [+] |
| **Lighting** | Rigs as parameters written as code functions (master, key, child); **solvers fitting lights to generated targets** (AutoLight: 0.915 against an agent's 0.692, about 27 times faster); per-light outputs for relighting search; deterministic exposure | Single shots via fitting; continuity across a sequence via regularised fits plus a steering human | Light groups and light-path outputs accumulated before tone mapping [A]; light linking [A]; light parameters as typed runtime inputs, so sweeps need no rebuild [A-lite]; UsdLux import [+] |
| **Effects** | Phase 3 solvers; VDB ingest (Intel clouds, Disney Clouds); generated video cuts | As planned | Time-varying sparse volumes, particles and curves in the GPU-layer vocabulary [A]; baked recurrences (reserved) |
| **Compositing** | In-engine compositing graph over extra outputs; image-model restyle only as bounded, baked layers (Aleph 2.0: at most 1080p, input of 30 fps or lower, 30 s clips) | Graph-based comp is standard studio practice; generative restyle cannot carry 4K60 | Deterministic GPU compositing graph inside the package [A]; output framework (depth, normals, motion vectors, ids and mattes, per-light, line art, curvature, surface parameters) [A] |
| **Worlds and backgrounds** | Generated splat or mesh worlds (Atlas, HY-World) as backdrops in the matte-painting role | Backgrounds and far field, with lighting baked in | Gaussian-splat primitive in raster and path tracer [A]; mesh-from-splat ingest [+] |

### 6.2 Architectural items: decide now, or pay later

1. **Geometry as attributed, typed, multi-domain resident data [A].** Arbitrary named attributes on point, vertex, face, edge, curve, instance and object domains, with typed values and USD interpolation semantics, plus stable ids and rest position and rest normal.
   - *Who depends on it:* every procedural tool (sections 2.2, 2.8), every ingest path (3.2), every studio shading trick (*Elio*'s per-instance time offsets, *Elemental*'s per-point flower data) and every stroke system (5.1).
   - *Why architectural:* the material contract, the frame description's value hashing and the GPU layer's binding model all have to carry attribute streams. Adding them after the GPU layer and material code generation settle means rewriting both.
2. **Instancing as a first-class, nested primitive in the frame description [A].**
   - *Scale:* Moana has over 15B primitives once instances are expanded (3.1); scattering and set dressing produce millions of instances.
   - *Requirement:* a frame description that lists active draws one by one and hashes them by value cannot list 10⁸–10¹⁰ instances. An instancer must be one draw that refers to a resident per-instance attribute array, hashed once, with nesting and per-instance overrides.
3. **A material input record and a shading-model extension point [A].** Procedural and per-show shading needs access to:
   - named attributes, instance ids, rest position, object, world and camera spaces, and time;
   - **ray type** (camera, shadow, reflection);
   - **the light loop**, or per-light terms, for toon ramps and painterly shading;
   - pixel-scale footprint quantities for line widths.

   The current rule, "a material is a function of a surface point with an explicit footprint", stays compatible if the "surface point" record is defined as an extensible set of named inputs now. Separately, a shading model must be allowed to consume lights alongside the OpenPBR BSDF path. Widening this after OpenPBR code generation and the integrator are built is costly.
4. **Extra outputs and light groups in the resolve [A].**
   - *What needs them:* lighting by solver (4.4, 4.7), relighting search, compositing graphs and stylization (5.1), and buffer-conditioned restyling (5.3). All lean on per-light or light-group radiance, depth, normals, motion vectors, ids and mattes, curvature, surface parameters and line art.
   - *The constraint:* the resolve contract tone-maps backdrop radiance once per class of shutter steps that share an overlay state. Light groups must therefore be accumulated separately *before* that tone mapping, with relight weights applied pre-tonemap.
   - *Exactness:* a post-relight equals a re-render only if light-selection probabilities do not depend on the edited intensities (4.7). That is a sampling-design choice, not a fix that can come later.
5. **A deterministic GPU compositing graph inside the package [A].** Every studio stylized look finished in comp (5.1). Spider-Verse moved strokes from render to comp for speed, and *The Wild Robot* previewed its look through the renderer's display filters. Today the resolve composites overlays over the scene. Generalising it into a typed node graph over the extra outputs, evaluated as part of the frame function, decides where stylization, grading and relighting live. Bolting on an external compositor later breaks the closed-package and one-second-loop properties.
6. **Deformation evaluated per frame in the IR, alongside cache playback [A].**
   - *What it covers:* skinning, blendshapes, correctives, lattice and wrap deformers, and procedural growth, as pure functions of time over constant-bound data, evaluated on the GPU. Cache playback stays for simulations.
   - *The trade-off:* baked caches alone make every animation edit a re-bake and every package large. In-IR evaluation means the frame description carries pose values and the GPU layer refits acceleration structures per frame.
   - *Where it belongs:* the decision shapes the IR and the GPU-layer pass vocabulary (per-frame geometry generation, BLAS refit and rebuild), so it belongs in the current GPU-layer design, not in Phase 2.
7. **Non-photoreal primitives: lines, strokes, per-element time [A].**
   - *Silhouette and crease lines* need mesh adjacency in resident geometry and either a per-frame extraction pass or edge detection on id and normal outputs. Spider-Verse rendered lines as geometry whose thickness lighting controlled.
   - *Strokes anchored on surfaces* need instanced stroke primitives that read surface parameters and attributes.
   - *Stepping on twos per element under a smooth camera* needs a time remap per subtree in the IR, with motion blur defined against the remapped time.

   None is exotic. All three touch the IR or the GPU-layer vocabulary.
8. **Gaussian splats as a render primitive in both tiers [A].** Generated worlds and Houdini 22 output splats, OpenUSD has a schema since 26.03, and ray-traced Gaussians exist (3DGRUT). Mixing splat backdrops with mesh foregrounds under one camera, depth of field and motion blur needs the primitive in both the rasteriser and the path tracer, with explicit handling of its baked radiance. Relighting splats is unsolved (1.8).
9. **Exact scene queries and engine-computed checks [A-lite].**
   - *Evidence:* VibePrevisBench shows agents inspecting their renders do not catch camera-height, angle and move errors, and a VLM judge scored a wrong-height scene 95.5. 3DCodeBench and ScIntBench show floating, disconnected and fused geometry. Under the owner's rule for mechanical checkers this defect class is now *observed to be missed*.
   - *Where they run:* the checks (shot metrics, contact, support, penetration, bounds, exposure statistics) belong on `EvaluatedScene`.
   - *The architectural part:* `EvaluatedScene` must carry 3D transforms, bounds, cameras and enough geometry for contact tests at exact time. The individual checks are additive.
10. **Solvers in the loop [A-lite].** Where a target exists (a generated lighting target, an approved style frame, a reference silhouette), optimisation beats a VLM tuning by eye: AutoLight scored 0.915 against 0.692 in about 64 s rather than about 1,743 s, at no token cost against about $9 per run. To make solvers cheap:
    - each light's basis response comes from per-light outputs (item 4);
    - fit parameters are typed runtime inputs of the package, so sweeps need no rebuild;
    - the renderer may later expose derivatives where cheap.

    The VLM's and human's role becomes setting targets and judging readability.
11. **Materializer semantics for chained, local and non-reproducible jobs [A].**
    - *Chains:* generated assets arrive as generate, then split, retexture, rig, animate.
    - *Expiry:* results expire on provider retention (Hi3D links last one hour, Tripo keeps results 7 days) and in shutdowns (Marble, 2027-01-08), and models are retired every few months.
    - *Local cooks:* the cheapest procedural route runs Blender, Houdini or local models (TRELLIS.2, Terrain Diffusion) as cooks that may not be byte-reproducible across versions.

    The lockfile and ledger should treat **every** expensive or non-reproducible derivation, paid or local, as a pinned job in a dependency graph with recorded output bytes: "paid once" generalised to "derived once".
12. **Displacement and level of detail in the tracing architecture [A, moderate].** Generated assets and Infinigen 2 rely on true displacement and dense meshes. A tessellate-on-demand path and per-instance level of detail shape Tier 2's geometry pipeline.
13. **Two loops, stated in the authoring model [A, process].**
    - *Fast loop:* about one second for code edits to layout, lighting, procedural parameters, shading and comp at preview quality. Procedural evaluation and preview rendering must therefore be engine-side or warm-cached.
    - *Slow loop:* generation. TRELLIS.2 takes 3–60 s on an H100, provider calls take minutes, a Marble high-quality mesh up to an hour, a video restyle minutes and money. Those edits go through the materializer asynchronously.

### 6.3 Additive items (any time, by priority)

- **Import:** USD (composition, payloads, variants, instancing, value clips, UsdSkel, UsdLux, UsdVol, MaterialX, ParticleField); glTF/GLB; Alembic; OpenVDB/NanoVDB; Ptex→UDIM; splat PLY/SPZ; URDF.
- **Operators:** remeshing (or Houdini Engine Quad Remesh as a materializer job), scattering by density, curve tools, deformers, metric UV unwrap, attribute transfer, noise and fractal fields, erosion, growth.
- **Solvers:** a layout solver (relations to poses, differentiable), a lighting solver over per-light outputs, a material and style fitter, deterministic exposure metering, sequence-regularised lighting.
- **Provider adapters:** Hi3D, Meshy, Tripo, Hunyuan, Rodin, Seed3D, Atlas (Chisel and splats2Mesh), image models for targets and style frames, and local TRELLIS.2 (NVIDIA hosts only: the Linux nodes, not the Macs). Each exposes its seeds, references, topology, texture, part, rig and de-lighting knobs to code.
- **Agent tools:**
  - diagnostic views (top-down orthographic, false-colour ids, contact maps, frusta);
  - contact sheets of N seeded candidates and relight variants for human steering;
  - colour-script data with per-shot ΔE checks;
  - scene-query reports.
- **Libraries:** a mirrored Megascans and Megaplants set (a one-time human-assisted pull; Fab has no API); Poly Haven by API; the DPEL and ALab test scenes; scientific loaders (DEMs, HDF5 grids, particle catalogues, PDB).

### 6.4 What this implies for the goal

- **The four looks split by readiness.**
  - **Scientifically accurate simulation** depends least on generation. It needs solvers (Phase 3), real data ingest and correct shading, all controllable by code today.
  - **Photoreal natural phenomena** are well served by code plus scanned libraries (free with AI-training rights since 2026-11-05), procedural terrain and vegetation, and VDB volumes.
  - **Feature-animation worlds:** environments and props are reachable through procedural code, generated assets and fitting. Hero characters with feature-grade deformation and facial performance are the gap, and no verified automated route exists. A realistic plan: generated bodies plus game-grade rigs for secondary characters; hero characters ingested, steered by a human, or the subject of a dedicated research thread.
  - **Stylized non-photoreal** depends most on renderer programmability: the shading-model hook, lines and strokes, per-element time and the compositing graph. Every studio precedent built its look there, not with generative restyling.
- **The renderer matters more than the framing suggests,** in two places. For stylized looks and for relighting, the departments' tools *are* renderer features. For photoreal environments the framing holds: gains come from content, layout and lighting, not from the integrator.
- **Agents' eyes are not enough for space and camera,** and optimisation beats eyeballing wherever a target exists. Designing the engine as "agent sets targets and judges, solver and checker hit the numbers" lifts the ceiling more than any one feature.

### 6.5 Open unknowns needing an experiment

1. The cost of attribute-carrying geometry and nested instancing through the frame description and resolve on the current GPU layer: a synthetic Moana-scale scatter (10⁹ instances), measuring frame-description size, render key hashing time and frame time.
2. In-IR deformation against baked caches on a 2-minute character shot: package size, edit-to-preview latency, 4K render time.
3. Whether engine-computed shot and validity reports close the gap VibePrevisBench measured, by re-running a slice of its tasks with and without the reports.
4. Inverse look development: whether a bounded per-show shading model plus comp graph, fitted to approved style frames, holds a painterly or ink look steady at 4K60.
5. A splat backdrop with mesh foreground in Tier 1 and Tier 2: frame time and how consistent the composite looks.
6. Whether light groups can be accumulated before the per-class tone mapping without breaking the resolve's correlation rules: a design check on the resolve contract.
7. The quality ceiling of generated and agent-procedural hero assets at 4K close-up against scanned ones, rated blind.
