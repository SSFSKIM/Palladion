# Studio-level 3D rendering: what the bar contains, how to reach it fast, and what must be decided early

Research report, 2026-12-12. Written for the rewrite of the rendering phase's goal after the 3D bar was raised from "Blender-class" to "animation-studio level" (RenderMan, Hyperion, Manuka, Karma). Sources are dated; each substantive claim is marked:

- **[D] demonstrated**: published numbers, a paper, shipped behaviour documented by the vendor, or source code.
- **[C] claimed**: a vendor or studio statement without data.
- **[S] secondary**: trade press or a blog reporting someone else's work. Treat as weaker.
- **[I] inference**: my own reasoning from the sources, not a sourced fact.

Method: Exa search and fetch, the earlier WebSearch/fetch tools, and direct reads of primary files (the Vulkan registry XML, SPIR-V extension specs, Apple's Metal Shading Language spec and feature tables, renderer source code on GitHub). Every claim a decision turns on was checked against a primary source; where only a secondary source exists, that is said.

---

## 1. What separates a film production renderer from Cycles today

### 1.1 Calibration: what "film quality on a GPU" costs today

The best primary measurement of a film renderer on a GPU is Pixar's RenderMan XPU paper ([Christensen et al., HPG 2025, CGF 44(8)](https://research.pixar.com/docs/2025.HPG.CFKGRSFJBRNSS.pdf)) **[D]**:

- *Bonnie's room* (Toy Story set: 13 toys, complex shading networks, many textures, 15 lights, subsurface scattering, 4 bounces) at 1024×554: GPU-only on an RTX A6000 (Ampere, 24 GB) takes **3.4 s at 4 spp, 53 s at 64 spp, 768 s at 1024 spp**. CPU+GPU: 615 s at 1024 spp. Peak memory 16.8 GB on GPU.
- Speedups over the CPU-only RIS renderer: 1.8–2.3× on CPU, 4.9–9.7× on GPU, 5.3–11.3× combined.
- An interactive Katana session at 4 spp with denoising, 32 AOV channels and filters: 5 s per update.

Extrapolating by pixel count to 3840×2160 (14.6× the pixels) **[I]**: about 50 s per frame at 4 spp, about 13 min at 64 spp, about 3 h at 1024 spp on one A6000-class GPU, before any gain from a newer GPU (an L40S is one generation newer than the A6000). Weta's Manuka paper ([Fascione et al., ACM TOG 2018](https://jo.dreggn.org/2018_manuka.pdf)) reports that a converged production frame at 2K takes about 500 progressions, about 5 billion paths **[D]**. **Film-grade 3D at 4K is minutes per frame on one GPU, with denoising, and hours without. Nobody has published film-grade frames at seconds per 4K frame.** That calibrates the ladder in section 2.

Production adoption: XPU became Pixar's final-frame renderer in RenderMan 27 (2025-11-13). In RenderMan 28 ([Pixar press release, 2026-12-08](https://renderman.pixar.com/news/pixar-animation-studios-releases-renderman-28)) Pixar says an entire *Toy Story 5* sequence was rendered with XPU and all future Pixar films will use it ([Pixar production story](https://renderman.pixar.com/stories/pixars-transition-to-renderman-xpu)) **[C]**. In the same story Pixar reports that XPU's better sampling let the pixel-variance threshold rise by more than 40% at the same quality, for about 20% less render time **[C]**. Disney's Hyperion is still a CPU renderer ([Path Guiding in *Zootopia 2*, SIGGRAPH 2026 talk](https://www.yiningkarlli.com/projects/pathguidinginzootopia2.html)), and Disney has built a *separate* real-time GPU ray tracer for previews ([SIGGRAPH 2025 talk on its Ptex streaming](https://www.siggraph.org/wp-content/uploads/2025/08/Talks.html)) **[D]**.

### 1.2 Area by area

**Scene scale.**

- *Reference scale.* Disney's Moana Island dataset (2018; [README](https://datasets.disneyanimation.com/moanaislandscene/island-README-v1.1.pdf)) has more than 90 M unique quads and triangles, 5 M curves and 28 M instances, which expand to more than 15 billion primitives; the base package is 93 GB unpacked. It omits motion blur and many lights **[D]**. pbrt-v3 needed 81 GB of RAM for the scene and a reworked pbrt 41 GB ([Pharr, 2018](https://pharr.org/matt/blog/2018/07/15/moana-island-pbrt-4)) **[D]**. Manuka's three sample frames referenced 0.95–5.5 TB of textures and read 3.6–105 GB from disk per frame ([Manuka, TOG 2018](https://jo.dreggn.org/2018_manuka.pdf)) **[D]**.
- *Who handles it best on GPU.* RenderMan XPU compresses and deduplicates geometry: the *Coco* station (53,874 subdivision meshes tessellated to 72.4 M micropolygons) went from 21.2 GB to 6.2 GB; it uses quantized BVH nodes, octahedral normals and Bézier curves stored as 3 points instead of 4 ([XPU paper](https://research.pixar.com/docs/2025.HPG.CFKGRSFJBRNSS.pdf)) **[D]**. Scenes that exceed GPU memory render only on the CPU in XPU, which is why its CPU path exists **[D]**. Multi-GPU in XPU needs identical GPUs, each holding the full scene ([DP on RM27, 2025-11](https://digitalproduction.com/2025/11/14/pixars-renderman-27-0/)) **[S]**; Karma XPU states that "memory is not pooled" across GPUs ([SideFX docs](https://www.sidefx.com/docs/houdini/solaris/karma_xpu.html)) **[D]**.
- *Subpixel displacement.* XPU, Manuka and Karma all tessellate to micropolygons and then displace; XPU does all tessellation and displacement on the CPU before rendering and keeps tessellation watertight (Pixar credits this with removing subdivision-seam leaks on *Toy Story 5*) **[D]**. Manuka shades the grid vertices before tracing ("shade before hit") **[D]**. Houdini 22 halved XPU memory for diced meshes and added a "bump added to displacement" mode for coarse dicing ([Karma notes, Houdini 22](https://www.sidefx.com/docs/houdini/news/22/karma.html)) **[D]**. Cycles has adaptive subdivision but no out-of-core path (see §3).
- *Out-of-core textures on GPU.* XPU's GPU texture cache is CUDA device code with fixed-size pages, LRU replacement, a small CPU-side cache for partly requested tiles and lazy allocation of page tables (up to 80% memory saved); it is up to 4× faster than the CPU cache. Ptex stays on a CPU-managed cache even during GPU renders **[D]**. Disney's real-time ray tracer streams Ptex into a small fixed GPU cache with LRU eviction (SIGGRAPH 2025 talk) **[D]**. Cycles: no GPU texture cache in the 5.x notes I read.
- *Volumes.* Production uses OpenVDB on disk and NanoVDB in memory, with delta/ratio tracking guided by a majorant structure (XPU: an octree over all volumes, "aggregate volumes"; RenderMan 28 keeps half-float grids at half precision and saves 30%+) ([RM28 release notes](https://renderman.atlassian.net/wiki/spaces/REN28/pages/1390242048)) **[D]**. XPU's GPU speedup on a cloud was only 3.4× over CPU because tracking-step counts diverge; Pixar duplicates surviving rays speculatively to fill the GPU **[D]**. Cycles moved smoke and fire to NanoVDB in Blender 5.0 **[S]**.
- *Gaussian splats* became a native primitive in RenderMan 28 XPU and Karma XPU (Houdini 21–22), using USD's `ParticleField3DGaussianSplat` **[D]**. This is new since 2025 and relevant to captured natural scenes and AI-generated cuts.

**Light transport robustness.**

- *Path guiding.* Hyperion's second-generation guiding (on OpenPGL) was used on 202 shots (11%) of *Zootopia 2* by 54 lighters, for a **1.61× average efficiency gain**, ranging from 0.88× (a loss) to 4.83× on a volumetric pass; Disney estimates the gain from one 8 spp pass and lets artists switch it on per shot packet ([SIGGRAPH 2026 talk and paper](https://www.yiningkarlli.com/projects/pathguidinginzootopia2/pathguidinginzootopia2_published-version.pdf)) **[D]**. Guiding does not yet cover subsurface or hair in Hyperion **[D]**. Fitting guiding into a wavefront renderer needed a "Radiance Recorder" to keep path histories that wavefront kernels otherwise discard ([SIGGRAPH 2025 course, Karl Li's summary](https://blog.yiningkarlli.com/2025/08/path-guiding-in-production.html)) **[D]**. OpenPGL is CPU-only: Intel discontinued it in August 2025, it was proposed to the ASWF in December 2025 with CUDA/SYCL/HIP/Metal ports "work in progress" ([ASWF TAC proposal, 2025-12-10](https://tac.aswf.io/meetings/2025-12-10/OpenPGL-ASWF-project-proposal.pdf)) **[D]**. Cycles guiding is CPU-only ("Path Guiding is not supported on any GPU", [Blender 5.3 manual](https://docs.blender.org/manual/en/latest/render/cycles/gpu_rendering.html)) **[D]**. Karma CPU has guiding; Karma XPU's settings list has none **[D]**. **No production GPU renderer ships path guiding today.** Disney Research is experimenting with neural guiding trained asynchronously on a GPU ([Karl Li, 2026-07](https://blog.yiningkarlli.com/2026/07/path-guiding-on-zootopia-2.html)) **[C]**.
- *Caustics.* RenderMan RIS keeps bidirectional path tracing, VCM and manifold walking; **XPU has none of them** and documents that such scenes need RIS ([XPU feature limits, RM28](https://renderman.atlassian.net/wiki/spaces/REN28/pages/1390240257)) **[D]**. Cycles has manifold next-event estimation for shadow caustics through refractive objects only (Blender 3.2, [notes](https://developer.blender.org/docs/release_notes/3.2/cycles/)) **[D]**. Hyperion handles caustics with path guiding (one *Zootopia 2* caustics shot: 2.16×) **[D]**. Real-time research: ReSTIR BDPT reaches a mean absolute percentage error of 0.312 in 70 ms against 1.368 for ReSTIR PT at equal time, 1080p ([Hedstrom et al., TOG 2025](https://research.nvidia.com/labs/rtr/publication/hedstrom2025restir/)) **[D]**.
- *Many lights.* Light trees: Cycles since 3.5 ([notes](https://developer.blender.org/docs/release_notes/3.5/cycles/)), Karma (geometry and volume lights joined the tree in Houdini 22), RenderMan 28 XPU (tree, tree + importance sampling, for "millions of lights"; XPU lacked this until RM28 and the HPG paper called it XPU's most important missing feature) **[D]**.
- *Volumetric multiple scattering.* All the film renderers do brute-force multiple scattering with tracking; Karma 22 adds equiangular MIS for lights inside volumes **[D]**; RenderMan replaces joint sampling with a "volume guiding workflow" on XPU **[D]**.
- *Spectral.* Manuka is fully spectral with a continuously sampled wavelength per path, used for camera-sensor matching (metamerism), dispersion, interference, iridescence and Rayleigh scattering ([TOG 2018](https://jo.dreggn.org/2018_manuka.pdf)) **[D]**. RenderMan, Arnold, Karma and Cycles are RGB renderers (Cycles 5.3 added dispersion to the Principled BSDF inside its RGB pipeline, [5.3 notes](https://developer.blender.org/docs/release_notes/5.3/cycles/)) **[D]**. Spectral transport is the one area where a VFX-film renderer (Manuka) differs in kind from the animation renderers.

**Shading.**

- *Layering.* Film renderers use either fixed-layer uber-BSDFs (Pixar PxrSurface: 10 lobes, 127 inputs, fixed layer order) or arbitrary layering through combiner closures (ILM's MaterialX Lama on XPU, ported by Pixar, GPU-accelerated in RM28) **[D]**. MoonRay ships "layerable materials" with any number of layers ([openmoonray.org](https://openmoonray.org/about)) **[C]**. OpenPBR (MaterialX 1.39, 2024) is the standard parameter set; MaterialX 1.39.6 (2026-12-02) added formal scattering equations for each node and for OpenPBR "enabling a new wave of open path tracers" ([changelog](https://github.com/AcademySoftwareFoundation/MaterialX/blob/main/CHANGELOG.md)) **[D]**.
- *Hair and fur.* Chiang hair is standard (in XPU, and in MaterialX since 1.39.2, 2025-01) **[D]**. Karma's Fur VOP models a medulla ([Karma XPU docs](https://www.sidefx.com/docs/houdini/solaris/karma_xpu.html)) **[D]**. XPU ray traces untessellated cubic curves with its own intersector and reports smoother curves than RIS; Pixar found curve "look differences" with OptiX's hardware intersectors and did not use them **[D]**.
- *Skin.* Brute-force random-walk subsurface scattering is the production default; XPU on GPU adds speculative path extension because random-walk lengths diverge (up to 256 steps) **[D]**. The XPU paper's head test (pale skin, path-traced SSS) ran 11.6× faster than RIS **[D]**.
- *Cloth.* Sheen/fuzz lobes (Zeltner sheen in OpenPBR and MaterialX 1.39; MoonRay `DwaFabricMaterial` and velvet) **[D]**.

**Camera and motion.** Production renderers support transform, deformation, camera and light motion blur with several time samples, deformation blur of volumes by velocity, and physical lens models (Karma XPU: "all camera settings including Physical Lens Shader", OpenCV distortion) **[D]**. XPU traverses motion-blurred geometry in its own CUDA kernels because "lack of RT hardware acceleration for motion blur in many cases" and custom intersectors erased OptiX's advantage on Pixar scenes when XPU began; Pixar plans to re-evaluate ([XPU paper](https://research.pixar.com/docs/2025.HPG.CFKGRSFJBRNSS.pdf)) **[D]**. See §7.1 for what Vulkan and Metal offer.

**Production outputs.**

- *Light path expressions (LPEs).* RenderMan, Karma, Arnold and MoonRay route radiance into AOVs by OSL-style LPEs; RenderMan's denoiser itself consumes LPE AOVs (diffuse `C(D[DS]*[LO])|[LO]`, specular `CS[DS]*[LO]`, albedo, normals, each with a variance "mse" channel) ([Denoiser AOVs, RM27](https://renderman.atlassian.net/wiki/spaces/REN27/pages/542232567/Denoiser+AOVs)) **[D]**. Lobe labels limit what an LPE can split: Karma XPU supports only the `coat` and `sss` BSDF labels ([SideFX LPE docs](https://www.sidefx.com/docs/houdini/solaris/support/lpe.html)); RM28 added per-instance lobe names on XPU for LPE routing **[D]**. **Cycles has no LPEs**: it offers fixed passes, light groups (since 3.2), shader AOVs and Cryptomatte ([Blender manual, passes](https://docs.blender.org/manual/en/latest/render/layers/passes.html)) **[D]**.
- *Per-light outputs* (light groups) are in every renderer listed, Cycles included **[D]**.
- *Deep images.* RenderMan RIS and XPU (XPU without volume segments), Karma XPU, and MoonRay (surfaces and volumes, plus OpenDCX) write deep EXR **[D]**. Cycles does not.
- *Cryptomatte.* Everywhere; XPU gained it in 27.3/28 **[D]**. DreamWorks extended it as "Crypto-Deep" (see §7.3).
- *Checkpoint and resume.* XPU, MoonRay and Arnold resume interrupted renders and add samples to them **[D]**.

**Denoising.** The film denoisers are cross-frame: RenderMan's (Disney Research, Sci-Tech award 2025) recommends a 7-frame network for motion blur that needs three frames before and three after the current one ([RM28 denoise config](https://rmanwiki-28.pixar.com/space/REN28/1390235782/Advanced+Denoise+JSON+Config)), and can compute optical flow itself **[D]**. Arnold's noice (non-ML) uses extra "temporal stability frames"; Arnold's own table says the OptiX denoiser and OIDN are not built for animation ([Arnold denoising](https://help.autodesk.com/cloudhelp/ENU/AR-Core/files/arnold_user_guide_ac_denoising_html.html)) **[D]**. Arnold's table also flags whether denoised AOVs sum to the denoised beauty ("composable AOVs") **[D]**.

### 1.3 Who leads where (summary)

| Area | Leader(s) | Method | Evidence |
|---|---|---|---|
| GPU final-frame at film scale | RenderMan XPU | Wavefront, sorted rays and hits, compressed geometry, GPU texture cache | [D] paper and shipped film |
| Path guiding | Hyperion (CPU) | OpenPGL second generation + Radiance Recorder | [D] 1.61× avg on 202 shots |
| Spectral transport | Manuka | Continuous wavelength per path, spectral MIS | [D] TOG 2018 |
| Caustics | RenderMan RIS (VCM, manifold walk); Hyperion (guiding) | BDPT/VCM/MNEE | [D]; absent from XPU |
| Many lights | RenderMan 28, Karma, Cycles | Light trees | [D] |
| Deep and NPR compositing data | MoonRay | Deep incl. volumes, OpenDCX, display filters, Crypto-Deep | [D]/[C] |
| Temporal denoising | RenderMan/Disney | 7-frame KPCN-family network on LPE AOVs | [D] |
| Arbitrary layering | Lama (ILM) on XPU; MoonRay | Combiner closures | [D] |

### 1.4 What this implies for the goal

1. "Studio level" is mostly not a list of exotic algorithms: XPU, the newest of the film renderers, dropped BDPT, VCM and manifold walking and still renders Pixar films. The bar is (a) scale (geometry compression, out-of-core textures, instancing, curves, volumes), (b) production outputs (LPEs, light groups, Cryptomatte, deep, denoiser AOVs with variance), (c) robust unidirectional transport (light tree, MIS, guiding where available), and (d) a cross-frame denoiser **[I]**.
2. Two things separate a VFX-film renderer from the animation renderers: spectral transport (Manuka) and deep output of volumes for compositing. Both matter to the owner's "photoreal natural phenomena" and "scientifically accurate" looks **[I]**.
3. The goal should state its quality bar as properties a frame shows (no fireflies at the target error, no seam leaks, correct caustics where the shot needs them, AOVs that sum to the beauty), not as a renderer's feature list **[I]**.

### 1.5 Open unknowns needing an experiment

- Memory per 4K film frame for the owner's four target looks on a 24 GB L4: does an XPU-style compressed scene plus a page-based texture cache fit, or does the top tier need the 48 GB L40S as its floor?
- The efficiency gain from guiding on the owner's own shot types (Disney's range was 0.88×–4.83×).

---

## 2. The quality ladder at speed

### 2.1 Techniques for the fast end

- **ReSTIR PT and successors.** ReSTIR PT Enhanced ([Lin, Kettunen, Wyman, I3D 2026 best paper](https://dl.acm.org/doi/10.1145/3804494)) is 2–3× faster than the 2022 original: **15.5 ms per 1080p frame** on an RTX 5880 Ada with all quality features, 13.0 ms at its fastest, against 35.7 ms for the original; 265 MB of reservoirs at 1080p **[D]**. It reduces but does not remove spatiotemporal correlation; its decorrelation is biased, and the authors write that "when a noise-free unbiased image is desired, accumulating it with temporal reuse disabled is typically more efficient" **[D]**. ReSTIR PT ships in NVIDIA's RTXDI ([RestirPT.md](https://github.com/NVIDIA-RTX/RTXDI/blob/main/Doc/RestirPT.md)) with footprint-based reconnection and a decorrelation mode because DLSS Ray Reconstruction misreads correlated noise as signal **[D]**. Area ReSTIR (SIGGRAPH 2024) adds antialiasing and depth of field; reservoir splatting ([SIGGRAPH 2025](https://research.nvidia.com/labs/rtr/publication/liu2025splatting/)) adds motion blur by splatting at several time steps; ReSTIR BDPT (2025) adds caustics at about 50 ms per 1080p frame; ReSTIR PG (SIGGRAPH Asia 2025) fits guiding distributions from resampled paths **[D]**.
- **Neural radiance caching.** Still research for offline work: the original real-time NRC costs about 2.6 ms at 1080p (2021); 2026 work extends caching to differentiable rendering and specular light. I found no production offline renderer using it **[D]** (absence across RenderMan, Karma, Arnold, Cycles documentation). OpenPGL 0.7 (2024) added experimental CPU radiance caches and guided Russian roulette ([releases](https://github.com/OpenPathGuidingLibrary/openpgl/releases)) **[D]**.
- **Adaptive sampling to an error target.** Standard in film renderers (RenderMan pixel variance; Omniverse "target error"; MoonRay non-local adaptive sampling). For sub-1 spp budgets, a learned sampler beats super-resolution: at 0.25 spp, 25.4 dB PSNR against 22.9 dB for DLSS upscaling from half resolution ([Bálint et al., TOG 2026](https://dl.acm.org/doi/10.1145/3811377)) **[D]**. Rendering full-resolution G-buffers with sparse radiance recovers most of the gap **[D]**.
- **Denoisers.**
  - *OIDN 2.x*: CPU, CUDA, HIP, SYCL and Metal; quality modes; latest 2.5.1 (2026-08-18); the docs call the RT filter "not temporally stable" and warn of "small numerical differences" across devices ([docs](https://www.openimagedenoise.org/documentation.html), [releases](https://github.com/RenderKit/oidn/releases)) **[D]**. Its reference app treats a run-to-run output hash mismatch as an error, so same-device determinism appears to be a design goal **[I]**.
  - *OIDN 3*: a new network with temporal denoising and supersampling up to 3×. Its final-quality mode reads **future frames and forward motion vectors**; its real-time mode reads the previous *denoised* frame (Intel at HPG 2025, reported by [CG Channel, 2026-01](https://www.cgchannel.com/2026/01/open-image-denoise-3-will-support-temporal-denoising/) **[S]**; Intel's [Blender Conference 2026 talk](https://conference.blender.org/2026/presentations/4172/) still calls it "upcoming" **[C]**). **Not released as of 2026-12-12** (GitHub releases end at 2.5.1) **[D]**.
  - *OptiX denoiser*: NVIDIA-only; has temporal and AOV modes; RenderMan 28 retired it in favour of its own GPU denoiser on TensorRT **[D]**.
  - *DLSS Ray Reconstruction*: NVIDIA-only, real-time, recurrent; Blender 5.3 added it as a viewport-only denoiser ([5.3 notes](https://developer.blender.org/docs/release_notes/5.3/cycles/)) **[D]**. A third-party Vulkan port (OpenDLSS-RR, Slang shaders on `VK_KHR_cooperative_matrix`) runs on any vendor but reads the weights from NVIDIA's library ([repo](https://github.com/Ka1serM/OpenDLSS-RR)) **[D]**; licensing of that use is unclear. NVIDIA's non-ML NRD claims DLSS-RR-comparable quality in its "SH" mode **[C]**. Nothing open, vendor-neutral and offline-grade matches RR today.
  - *Apple MetalFX Denoising* (WWDC26): a combined neural upscaler and denoiser for real-time path tracing, used by Maxon's Redshift Live; a black box ([WWDC26 session 359](https://developer.apple.com/videos/play/wwdc2026/359/)) **[C]**.
- **Neural building blocks on Vulkan.** NVIDIA's driver of 2026-12-04 added `VK_EXT_cooperative_vector` (cross-vendor small-network inference in shaders) ([NVIDIA Vulkan driver page](https://developer.nvidia.com/vulkan-driver)) **[D]**; Metal 4 has tensors from Apple7 (M1) **[D]**. Neural denoisers and caches can therefore be written in Slang on both backends **[I]**.

### 2.2 What the renderers actually achieve on GPU (2025–2026)

| Renderer | GPU status | Numbers found | Evidence |
|---|---|---|---|
| RenderMan XPU | Final frames at Pixar; ILM evaluating; NVIDIA Turing+ CUDA; **no macOS** | §1.1 numbers | [D] paper; [C] production |
| Karma XPU | OptiX + Embree; "not a replacement for the Karma CPU engine, but a high-performance alternative with limited feature set"; Apple Silicon uses the CPU device only | None published by SideFX | [D] docs |
| MoonRay | XPU mode with "100% output matching" with CPU modes, CPU fallback; Apache-2.0 | None | [C] |
| Cycles | CUDA, OptiX, HIP, oneAPI, Metal | Open Data medians (samples/min, summed over scenes): L40S 9,115; L4 3,623; M1 Max (32-core) 938; M2 Pro (19-core) 890 ([Blender Open Data](https://opendata.blender.org/devices/NVIDIA%20L40S/), read 2026-12-12) | [D] benchmark, not film quality |
| Arnold GPU 7.5 | Toon shader limited to direct light; GPU scene prep for 100k instances 660→214 ms | ([Arnold 7.5.4 notes](https://help.autodesk.com/view/ARNOL/ENU/?guid=arnold_core_7540_html)) | [D] |
| Omniverse RTX | Interactive (path tracing) mode with adaptive sampling to a target error, OptiX denoiser with temporal mode, MDL; motion via subframes | None | [D] docs |
| UE5 path tracer | Shares code with real-time RT; motion blur via Movie Render Queue temporal samples | None | [D] docs |
| Redshift, Octane | Metal and CUDA; Redshift Live real-time path tracing with MetalFX | None gathered | [C] |
| ReSTIR PT Enhanced (research) | Falcor | 15.5 ms at 1080p, RTX 5880 Ada | [D] |

Reading: **no vendor publishes film-quality frame times at 4K**. The only primary numbers are Pixar's (§1.1), NVIDIA's real-time research at 1080p, and the Cycles throughput benchmark. On that benchmark an L4 is about 0.4× an L40S, and an M1 Max about 0.1× **[D]**.

### 2.3 Which techniques fit "a frame is a pure function of (package, time, settings)"

| Technique | Pure as usually built? | Pure form | Evidence |
|---|---|---|---|
| ReSTIR spatial reuse within a frame | Yes, with a counter-based RNG and a fixed neighbour order | As is | GRIS ([Lin et al., SIGGRAPH 2022](https://graphics.cs.utah.edu/research/projects/gris/sig22_GRIS.pdf)) renders offline frames independently with spatial-only reuse because temporal reuse correlates samples and slows progressive convergence **[D, read via search excerpt]** |
| ReSTIR temporal reuse | **No**: each frame's reservoirs depend on all previous frames | (a) reuse across iterations of the *same* frame (no motion between iterations) **[I]**; (b) a bounded warm-up: re-render k declared earlier time points cheaply and discard them, at k× the reservoir cost **[I]**; (c) splatting across time steps *inside* the shutter interval for motion blur (reservoir splatting, 2025) **[D]** | ReSTIR PT Enhanced recommends disabling temporal reuse for converged images **[D]** |
| Path guiding | Yes if trained within the frame and deterministically | Train per frame over iterations; OpenPGL has a deterministic multi-threaded training mode | [D] OpenPGL notes |
| NRC | Yes if retrained per frame with deterministic reductions | Atomics in training would break bit identity **[I]** | Unknown |
| Cross-frame denoiser | Yes when it reads a fixed window of *noisy inputs* | RenderMan 7-frame window; OIDN 3 final mode (future frames) | [D]/[S] |
| Recurrent denoiser (DLSS RR, OIDN 3 real-time, MetalFX) | **No**: reads its own previous output | Only with a warm-up window, and vendor black boxes give no reproducibility guarantee **[I]** | [D] RTXDI doc on RR inputs |
| Adaptive sampling | Yes if decisions use only the frame's own samples and ordered reductions | As is | [I] |

Bit identity in practice: XPU's CPU+GPU mode lets "a few pixels" differ visibly between runs because floating-point differences flip lobe selection or Russian roulette ([XPU paper](https://research.pixar.com/docs/2025.HPG.CFKGRSFJBRNSS.pdf)) **[D]**. Pixar promises "perceptual pixel parity", not bit identity **[D]**. Same-host bit identity is therefore stricter than any film renderer guarantees; it is achievable on one GPU only with ordered reductions (no atomics in film accumulation) and with any denoiser held to the same rule **[I]**.

### 2.4 One integrator with presets, or separate renderers?

- Pixar unified interactive preview and final frames in one path tracer (XPU), with "several different integrators" for shape visualisation, layout and full path tracing, sharing scene, materials and film ([XPU paper](https://research.pixar.com/docs/2025.HPG.CFKGRSFJBRNSS.pdf)) **[D]**. RenderMan as a product has always kept separate integrators (PxrPathTracer, PxrVCM, PxrUnified) inside one renderer **[D]**.
- Everyone else keeps a separate real-time renderer: Disney (Hyperion plus a real-time GPU ray tracer), Weta (Manuka plus Gazebo, [REAC 2023](https://enginearchitecture.org/downloads/reac2023_manuka_web_version.pdf)), Epic (Lumen plus the path tracer), NVIDIA (Real-Time 2.0 plus Interactive path tracing), SideFX (Karma CPU and XPU as distinct engines) **[D]**.
- So the industry pattern is **one scene, material and film infrastructure with several estimators**, and a separate raster/real-time path for preview **[I]**. That matches the existing Tier 1 / 1.5 / 2 split. Within Tier 2, "seconds", "minutes" and "unbounded" can share kernels and differ in the estimator: ReSTIR-class reuse for seconds, unbiased path tracing with guiding and a cross-frame denoiser for minutes, and BDPT/VCM/manifold or spectral variants plus very high sample counts for unbounded **[I]**.

### 2.5 What this implies for the goal

1. The ladder's rungs should be stated as per-4K-frame budgets on named hardware with measured quality, not as technique names. Realistic rungs on one L40S **[I]**: *seconds* is ReSTIR-class reuse plus a cross-frame denoiser, real-time-grade quality with residual correlation; *minutes* is film-grade with a denoiser (Pixar's 64 spp class); *unbounded* is reference-grade (1000+ spp, spectral, caustic estimators).
2. "Film quality in seconds at 4K" is not demonstrated anywhere; a goal that promises it promises research **[I]**.
3. The pure-function rule rules out recurrent denoisers and frame-to-frame ReSTIR as usually built. It costs little at the minutes and unbounded rungs (production denoisers already use fixed windows) and most at the seconds rung, where temporal reuse is the main lever **[I]**.
4. No open, vendor-neutral, offline-grade temporal denoiser exists until OIDN 3 ships. The goal should either depend on OIDN 3 (unreleased) or plan an owned Slang denoiser on cooperative vectors and Metal tensors **[I]**.

### 2.6 Open unknowns needing an experiment

- At equal time per 4K frame on an L40S, compare spatial-only ReSTIR PT with independent iterations against plain path tracing plus OIDN 2.5. Which wins for each target look?
- Whether OIDN (high-quality mode, CUDA) and the planned denoiser are bit-reproducible on one host.
- What a k-frame warm-up costs for temporal ReSTIR, against simply rendering more samples.

---

## 3. Geometry and texture scale under ray tracing

### 3.1 Cluster level of detail with ray tracing

- **NVIDIA Mega Geometry**: cluster acceleration structures (CLAS, up to 256 triangles), cluster templates for animated or tessellated geometry, and partitioned top-level structures ([Blackwell architecture whitepaper](https://images.nvidia.com/aem-dam/Solutions/geforce/blackwell/nvidia-rtx-blackwell-gpu-architecture.pdf)) **[D]**. Supported on **all RTX GPUs from Turing**, so on the L4 and L40S (Ada); Blackwell adds a cluster intersection engine and compression in hardware **[D]**.
- On Vulkan it is `VK_NV_cluster_acceleration_structure` and `VK_NV_partitioned_acceleration_structure`, NVIDIA-only, depending only on `VK_KHR_acceleration_structure` ([Vulkan registry XML, main branch, read 2026-12-12](https://raw.githubusercontent.com/KhronosGroup/Vulkan-Docs/main/xml/vk.xml)), with a ray-query instruction `OpRayQueryGetIntersectionClusterIdNV` ([SPV_NV_cluster_acceleration_structure](https://github.khronos.org/SPIRV-Registry/extensions/NV/SPV_NV_cluster_acceleration_structure.html)) **[D]**. **Cluster structures work with ray query.** No KHR or EXT version exists as of 2026-12-12 **[D]**.
- NVIDIA's samples: streaming continuous LOD with ray tracing over Zorah (about 130 GB on disk with textures) and Junkworld (2.0 M instances) ([vk_lod_clusters](https://github.com/nvpro-samples/vk_lod_clusters)); per-frame tessellation and displacement into clusters, where cluster builds more than halve the frame on an RTX PRO 5000 Blackwell ([vk_tessellated_clusters](https://github.com/nvpro-samples/vk_tessellated_clusters)) **[D]**. Neither sample discusses cracks or self-intersection between LOD levels under ray tracing; the tessellation sample skips non-visible instances, so shadows pop **[D]**.
- **Metal has no cluster acceleration structure** in the October 2026 feature tables or the June 2026 MSL spec **[D]**. M5 (Apple10) adds hardware instance transforms and a 1 KB acceleration-structure alignment instead of 16 KB ([Apple tech talk, 2026-03](https://developer.apple.com/videos/play/tech-talks/111431/)) **[D]**.
- UE5 path-traces Nanite natively only as an experimental mode **[D]** ([UE 5.9 path tracer docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/path-tracer-in-unreal-engine)).

### 3.2 Displacement

- Film practice: tessellate to micropolygons and displace before tracing (XPU, Manuka, Karma) **[D]**.
- NVIDIA's displaced micro-meshes (hardware on Ada) are **deprecated**: OptiX 9.0 removed the API in favour of clusters, and future drivers will disable it ([OptiX 9.0 release, 2025-02-06](https://forums.developer.nvidia.com/t/optix-9-0-release/322842)) **[D]**. Do not build on them.
- Tessellation-free displacement: Thonat et al. (SIGGRAPH Asia 2021) trace displacement through a displacement-specific acceleration structure; *Regression Multi-Mipmaps* (SIGGRAPH Asia 2026) is 1.5–2× faster than prior exact methods, implemented as a Vulkan intersection shader, yet "pre-tessellated displaced triangle meshes remain much faster", and it handles triangle bases only, not subdivision surfaces ([paper](https://acm-prod.literatumonline.com/doi/10.1145/3829340.3842351)) **[D]**. It wins only when tessellated geometry would not fit in memory **[D]**.

### 3.3 Texture streaming and out-of-core under path tracing

Path tracing reads textures in incoherent order. The best documented GPU design is XPU's (fixed-size pages, LRU, lazy page tables, CPU staging, up to 4× faster than its CPU cache; §1.2) **[D]**. Pixar also credits better mip selection with sharper *Toy Story 5* textures **[C]**. Manuka avoids texture reads during transport by shading before hit and storing compressed per-vertex BSDF inputs (12–35% of the original data) **[D]**. Disney's real-time tracer streams Ptex with a capped cache **[D]**.

Purity trap **[I]**: a streaming cache that substitutes a coarser mip level when a page is not yet resident makes the frame depend on load timing. Under the pure-function rule a miss must stall and retry, or the pages a frame needs must be determined by a deterministic pre-pass. This must be designed in, not added.

### 3.4 Hair curves on GPU ray query

- **Vulkan has no cubic-curve primitive.** `VK_NV_ray_tracing_linear_swept_spheres` (spheres and linear swept spheres) is **Blackwell-only** ([NVIDIA Vulkan driver page](https://developer.nvidia.com/vulkan-driver)), NVIDIA-only, linear segments only, and formally depends on the ray-tracing-pipeline extension, though it defines ray-query instructions ([SPV_NV_linear_swept_spheres](https://github.khronos.org/SPIRV-Registry/extensions/NV/SPV_NV_linear_swept_spheres.html)) **[D]**. On the L4 and L40S (Ada), hair under Vulkan ray query means either procedural AABBs with a custom curve intersector, which is what XPU does in CUDA, or tessellated ribbons or tubes **[I]**. OptiX has a faster software curve intersector ("Rocaps") since 9.0 **[D]**.
- **Metal has native curves** (Bézier, Catmull-Rom, B-spline, linear; round or flat) since Metal 3.1, usable from intersection queries **[D]** ([WWDC23](https://developer.apple.com/videos/play/wwdc2023/10128/); [MSL spec](https://developer.apple.com/metal/Metal-Shading-Language-Specification.pdf)).
- Karma XPU renders only round tubes and offers a memory/speed knob for curves on OptiX **[D]**.

### 3.5 Volumes on GPU

NanoVDB for lookups and null-collision tracking against a majorant structure is the production pattern (XPU, Cycles 5.0) **[D]**. GPU efficiency suffers from divergent step counts (XPU: 3.4× over CPU on a cloud) **[D]**. *Adaptive Tetrahedral Grids for Volumetric Path-Tracing* (SIGGRAPH 2025 talk) reports up to 30× over regular grids **[C]**.

### 3.6 What this implies for the goal

1. On NVIDIA, ray query with cluster structures is the path to film-scale and displaced geometry; it is NVIDIA-only, so the Metal backend needs a non-cluster fallback (pre-tessellated BLAS with compression) **[I]**.
2. Curves must be a first-class primitive with two implementations: native on Metal, custom intersection on Vulkan/Ada **[I]**.
3. The texture system must be a page-based GPU cache whose behaviour is a pure function of the frame (no residency-dependent fallbacks) **[I]**.
4. Displacement should be tessellate-then-displace, watertight, with clusters on NVIDIA. Tessellation-free displacement is a memory escape hatch, not the default **[I]**.

### 3.7 Open unknowns needing an experiment

- Custom cubic-curve intersection under Vulkan ray query on an L40S, against tessellated ribbons, for a groom of film density (rays/s and memory).
- Cluster-based displaced subdivision on Ada with deterministic tessellation rates: memory per 4K frame and build time.
- Texture cache: page-miss stall cost with a deterministic pre-pass, on a Manuka-scale texture set.

---

## 4. Stylized non-photoreal rendering at studio level

### 4.1 What the studios build

- **Sony Imageworks, *Spider-Man: Across the Spider-Verse*** (2023). Lines are **geometry**: the in-house Houdini tool Kismet analyses camera-relative meshes to place base curves, adds stylized secondary lines that follow the animation, tapers and offsets them, and outputs curves to Katana for rendering. Hand-drawn lines from Blender or 2D FX tools are interpolated and merged in. A "dual rest" scheme redraws lines at an adaptive "redraw rate" driven by measured screen-space motion, in sync with stepped animation. About 30 artists made lines for more than 1,000 shots ([SIGGRAPH 2023 talk](https://acm-prod.literatumonline.com/doi/10.1145/3587421.3595456)) **[D]**. Other talks covered integrating the Rebelle watercolour app and "non-photorealistic compositing" of painterly effects on 3D renders **[D]** (titles and abstracts only).
- **DreamWorks, *Puss in Boots: The Last Wish*** (2022) and ***The Wild Robot*** (2024), both in MoonRay. Wild Robot fur and feathers use a shader that lights curves like continuous surfaces through baked normals, UVs and derivatives, with artist ramps per lobe written to separate "accent" AOVs; the final look is made in compositing, previewed in MoonRay's built-in display-filter compositor ([SIGGRAPH 2025 talks](https://www.siggraph.org/wp-content/uploads/2025/08/Talks.html)) **[D]**. Environments use semi-opaque brushstroke geometry everywhere, which broke flat AOV compositing and led to Crypto-Deep (§7.3) **[D]**. Effects use "Doodle", painting and sculpting in 3D turned into reusable 3D sprites **[D]**. MoonRay ships toon BSDF lobes (`ToonBsdfLobe` derived from Lambert, toon specular and hair-toon specular, [source](https://github.com/dreamworksanimation/moonray/blob/HEAD/lib/rendering/shading/bsdf/npr/BsdfToon.h)), a `DwaToonMaterial` with ramp diffuse models, `ToonMap` outlines and creases, and display filters (toon, halftone, discretize, ramp, convolution, DOF, over and blend) ([MoonRay docs](https://docs.openmoonray.org/user-reference/scene-objects/display-filters/)) **[D]**.
- **Fortiche, *Arcane*** (2021, 2024). Fortiche describes itself as "a 2D animation studio with live-action cameras and 3D sets": matte paintings are camera-projected onto geometry everywhere (Photoshop and Maya into Mari), smoke and fire are 2D effects, and the 2D department supplies shadow, light and mask passes so compositing can rebuild shadows ([Foundry talk, 2025-07](https://www.youtube.com/watch?v=gCJIJG6Lz84); [VFX Voice, 2025-04](https://vfxvoice.com/riot-games-and-fortiche-get-revolutionary-with-arcane-season-2/)) **[D]/[S]**. The look lives in painted textures and compositing, not in renderer features.
- **Pixar, RenderMan Stylized Looks.** Enabling it creates "all the necessary AOVs and LPEs"; `PxrStylizedControl` on every object writes AOVs; lines, hatching and toon are separate shaders and filters. RenderMan 28 moved toon shading from a display filter to a **sample filter** (`PxrStylizedToonSampleXPU`) that "steps lighting per sample" before the pixel average for cleaner edges, fed from scene lights (diffuse or beauty) or dedicated light-control signals, and added a lighting-angle AOV with traced shadows, an anisotropic Kuwahara smear and hatching flow maps ([RM28 release notes](https://renderman.atlassian.net/wiki/spaces/REN28/pages/1390242048)) **[D]**. Pattern nodes trace rays (`PxrDistance`), as do Karma's new AO, distance and curvature VOPs ([Houdini 22](https://www.sidefx.com/docs/houdini/news/22/karma.html)) **[D]**.
- **Arnold toon**: ramps over the direct diffuse term computed in the shader, edges from a **contour pixel filter** comparing neighbouring samples' IDs, shaders, UVs and normal angles; direct light only on GPU ([Arnold toon docs](https://help.autodesk.com/cloudhelp/ENU/AR-Core/files/ac-shading/ac-surface-shaders/arnold_user_guide_ac_surface_shaders_ac_toon_html.html)) **[D]**.
- **Sony Imageworks, *KPop Demon Hunters*** (2025): only press material ("stylized but grounded", Substance for fabrics, a modular "Chibi Face" rig system); no technical rendering talk found **[S]**.

### 4.2 Renderer outputs these looks depend on

| Output or hook | Used by | Evidence |
|---|---|---|
| Lighting split by light group and by lobe (LPE AOVs) | Pixar Stylized Looks, DWA accent AOVs, MoonRay toon filter (diffuse, glossy inputs) | [D] |
| Geometric AOVs: depth, N, P, UV, Pref/Nref, IDs, curvature | All | [D] |
| Per-sample hook before pixel reconstruction | RenderMan toon sample filter; Arnold contour filter | [D] |
| Cryptomatte and per-ID multi-rank AOVs for transparency | DWA Crypto-Deep | [D] |
| In-renderer compositing (display filters) | MoonRay, RenderMan (Kuwahara smear) | [D] |
| Non-physical lobes inside the path tracer | MoonRay toon lobes | [D] |
| Ray queries from pattern code (AO, distance, curvature) | RenderMan, Karma | [D] |
| Camera-aware curve geometry (lines) with time-coherent redraw | Imageworks Kismet | [D] |
| Camera projection of painted images onto geometry | Fortiche | [D] |

### 4.3 What this implies for the goal

1. Studio NPR is built from four mechanisms: (a) non-physical lobes in the path tracer, (b) decomposed lighting and geometry AOVs, (c) a sample-level and pixel-level filter stage inside the renderer, and (d) geometry-level line and stroke generation. Only (a) and (c) live in the integrator; (b) is film bookkeeping; (d) is a geometry stage before rendering **[I]**.
2. For an engine whose scenes are written by agents, Imageworks-style geometric lines fit better than image-space edge detection: lines become curve primitives generated by code, with the "redraw rate" an explicit, deterministic function of time. The engine's existing 2D vector path could render them as overlays or as 3D curves **[I]**.
3. Painterly looks depend on partial transparency everywhere (Wild Robot), so outputs must stay correct under non-binary coverage (§7.3) **[D]/[I]**.

### 4.4 Open unknowns needing an experiment

- Whether a per-sample toon hook on summed direct light (RenderMan's approach) gives clean edges at the seconds rung's low sample counts.
- Whether agent-written geometric line generation holds temporal coherence across stepped animation without a human tuning redraw rates.

---

## 5. Apple Silicon

### 5.1 What Metal ray tracing offers by GPU family

From Apple's [Metal Feature Set Tables (2026-10-23)](https://developer.apple.com/metal/Metal-Feature-Set-Tables.pdf), the [MSL spec (2026-06-04)](https://developer.apple.com/metal/Metal-Shading-Language-Specification.pdf) and the [M3 announcement](https://www.apple.com/newsroom/2023/10/apple-unveils-m3-m3-pro-and-m3-max-the-most-advanced-chips-for-a-personal-computer/) **[D]**:

| Capability | M1 (Apple7) | M2 (Apple8) | M3/M4 (Apple9) | M5 (Apple10) |
|---|---|---|---|---|
| Ray tracing in compute (intersector and intersection query) | Yes, in shader cores (no RT hardware) | Same | Hardware RT | Third-generation hardware RT |
| Curves (Metal 3.1) | Yes | Yes | Yes | Yes |
| Motion acceleration structures with the **intersector** | Yes | Yes | Yes | Yes |
| Motion with **intersection queries** | **No** (tag set excludes motion) | No | No | No |
| Per-component motion interpolation | No | No | Yes | Yes |
| Intersection function buffers | No | No | Yes | Yes (hardware-indexed) |
| Address-driven AS builds (Metal 4), AS build options | No | No | Yes | Yes |
| Tensors in Metal 4 | Yes | Yes | Yes | Yes (Neural Accelerators on M5 Pro/Max) |
| Cluster acceleration structures | No | No | No | No |

Intersection queries traverse at most 16 instancing levels, the intersector 32 **[D]**.

### 5.2 How the techniques fare there

- Throughput: Cycles Open Data medians put an M1 Max at 938 and an M2 Pro at 890 samples/min, against 9,115 for an L40S, about a tenth **[D]**. Cycles turns MetalRT off by default on M1/M2 because its own BVH2 traversal is faster there ([Blender PR #114296](https://projects.blender.org/blender/blender/pulls/114296)) **[D]/[S]**. Hand-written traversal can therefore beat Metal's ray tracing API on pre-M3 hardware **[I]**.
- Memory: M1 Max up to 64 GB, M2 Pro up to 32 GB of unified memory (Apple specifications, not re-checked this session). Metal publishes `recommendedMaxWorkingSetSize` per device but no fraction; community measurements read 74% on 16–24 GB Macs and 84–91% on 128–512 GB Macs ([Apple docs](https://developer.apple.com/documentation/metal/mtldevice/recommendedmaxworkingsetsize); [measurements](https://www.creativeworksofknowledge.com/en/cwk-quests/apple-silicon-quest/memory/gpu-share/)) **[S]**.
- Production renderers: RenderMan 28 XPU does not run on macOS at all (RIS only) and runs its interactive denoiser on the CPU there; Karma XPU uses only the Embree CPU device on Apple Silicon ([SideFX](https://www.sidefx.com/docs/houdini/solaris/karma_xpu.html)) **[D]**. Cycles, Redshift and Octane run on Metal **[D]/[C]**. OIDN supports Metal **[D]**.
- Techniques: ReSTIR, guiding and denoisers are compute and port anywhere; motion blur needs the intersector, not intersection queries (§7.1); curves are native; cluster LOD does not exist.

### 5.3 What this implies for the goal

M1 Max and M2 Pro can carry Tiers 0–1.5 and correctness work (the second backend catching faults), but at about a tenth of an L40S's path-tracing throughput they cannot carry the minutes or unbounded rungs at 4K in useful time. No film renderer runs its GPU path on macOS. The goal should say which rungs each backend must reach, rather than imply parity **[I]**.

### 5.4 Open unknowns needing an experiment

- Hand-written traversal against Metal's intersector on M1 Max for the engine's own workloads.
- The cost of the intersector-with-motion path against intersection queries on M1/M2.

---

## 6. Foundations that are costly to add later

Each item: what to commit to, why, and the evidence. **[I]** unless noted.

1. **Path-event bookkeeping in the integrator (LPE).** Every path vertex carries an event type, lobe label and light-group identity so that AOVs by light path expression, light groups, denoiser inputs (diffuse, specular, albedo, normal plus variance), holdouts and NPR lighting splits come from one mechanism. Retrofitting touches every kernel's path state and every material. Evidence: RenderMan's denoiser and Stylized Looks are built on LPEs; Karma XPU still limits lobe labels to two, a sign of retrofit cost **[D]**.
2. **A sample-level film stage.** Camera samples are reduced to pixels by a programmable, ordered (non-atomic) stage that can see per-sample records (ID, depth, coverage, lighting by group, geometry). This one stage serves toon sample filters, contour edges, Cryptomatte ranks, Crypto-Deep, optional deep output, variance for adaptive sampling, checkpoint state and same-host bit identity. A film that only accumulates pixel sums cannot add these later without a rewrite. Evidence: RenderMan 28 moved toon shading *into* the sample stage; Arnold edges are a pixel filter **[D]**.
3. **The material return shape: a bounded lobe list (closure record) with labels**, the renderer owning each lobe type's sample, eval and pdf. See §7.2. This is being fixed now.
4. **Time as a first-class dimension of the scene package.** Multi-key transforms, deformation keys, velocities for volumes and points, shutter curves; and an explicit motion-blur strategy, given that neither Vulkan ray query nor Metal intersection queries have motion (§7.1).
5. **Spectral-capable transport.** Write the throughput type as a template parameter (RGB or N wavelengths) from the start, so a spectral build (hero wavelengths) is a recompile, not a rewrite of every BSDF, light, medium and texture fetch. Manuka is the only film renderer that is spectral and shows why (camera matching, dispersion, thin film, Rayleigh) **[D]**. Measure the cost before making it the default.
6. **Primitive set.** Watertight subdivision with displacement (clusters on NVIDIA), cubic curves, points/spheres, NanoVDB volumes with a majorant structure, instancing with nesting, and Gaussian splats (now native in RenderMan 28 and Karma) **[D]**.
7. **Texture cache as a pure function.** Page-based, deterministic residency (pre-pass or stall), ray-footprint mip selection (§3.3).
8. **Counter-based random numbers** keyed by (pixel, sample, dimension, time point). Prerequisite for ReSTIR random replay, deterministic adaptive sampling, guiding replay and bit identity.
9. **Path-history recording in the wavefront.** Hyperion needed a Radiance Recorder to add guiding to a wavefront renderer **[D]**; reserve the buffers and hooks now even if guiding comes later.
10. **Light sampling structure**: a light tree over all emitters including mesh and volume lights; RenderMan lacked it until RM28 and called it XPU's most important gap **[D]**.
11. **Pattern-level ray queries** (AO, curvature, distance) callable from material code: used by studio NPR and lookdev **[D]**.
12. **Multi-GPU by image or sample partition** with deterministic merge: no film renderer pools memory across GPUs; each GPU holds the scene **[D]**.
13. **A fixed-window temporal denoiser interface** reading noisy inputs at declared frame offsets (RenderMan uses ±3) **[D]**.

---

## 7. Checks asked by the design sessions

### 7.1 Motion blur under ray query

**Vulkan.** The only motion-blur acceleration structure in Vulkan is `VK_NV_ray_tracing_motion_blur`. In the registry XML (main branch, read 2026-12-12) it is authored by NV and `depends="VK_KHR_ray_tracing_pipeline"`; there is **no EXT or KHR motion extension** ([vk.xml](https://raw.githubusercontent.com/KhronosGroup/Vulkan-Docs/main/xml/vk.xml)) **[D]**. Its SPIR-V side adds only `OpTraceMotionNV` and `OpTraceRayMotionNV`, "allowed only in RayGenerationKHR, ClosestHitKHR and MissKHR execution models", and the `CurrentRayTimeNV` built-in only in pipeline stages ([SPV_NV_ray_tracing_motion_blur, rev. 3, 2025-09-02](https://github.khronos.org/SPIRV-Registry/extensions/NV/SPV_NV_ray_tracing_motion_blur.html)) **[D]**. Ray queries take no time parameter. **So motion acceleration structures are one-vendor and pipeline-only; Vulkan ray query in compute has no motion blur.** NVIDIA has shipped it since 2021 ([driver page](https://developer.nvidia.com/vulkan-driver)) **[D]**.

**Metal.** Motion structures (`primitive_motion`, `instance_motion`) work with the `intersector` object, whose `intersect(ray, accel, time)` overloads exist from Metal 2.4 **[D]**. The `intersection_query` type supports only the tag combinations "no tags, triangle_data, instancing, instancing+triangle_data", plus `max_levels` and `curve_data`, and its `reset` takes no time ([MSL spec 2026-06-04, §2.17.8 and §6.19.5](https://developer.apple.com/metal/Metal-Shading-Language-Specification.pdf)) **[D]**. **Intersection queries cannot trace motion structures on any Apple GPU.** The intersector runs in compute kernels on Apple6 and later, so on M1 and M2 too (in shader cores, since they have no RT hardware); per-component motion interpolation needs Apple9 (M3) **[D]**.

**What GPU renderers do without hardware motion.**
- RenderMan XPU traverses its own BVH in CUDA with separate kernels for motion and non-motion paths, because RT hardware lacked motion acceleration "in many cases" when XPU began **[D]**.
- Unreal's path tracer (D3D12 and Vulkan pipelines) gets accurate motion blur from Movie Render Queue **temporal samples**: the shutter is sliced into sub-frames, the scene re-evaluated at each, and with "Reference Motion Blur" all temporal samples are accumulated before denoising; Epic recommends 1 spatial sample and many temporal samples for animation ([UE 5.9 docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/path-tracer-in-unreal-engine)) **[D]**. Omniverse renders subframes the same way ([Replicator subframes](https://docs.omniverse.nvidia.com/extensions/latest/ext_replicator/subframes_examples.html)) **[D]**.
- Karma XPU and Arnold GPU use OptiX, which has motion (transform, deformation, camera, light, volume blur in Karma XPU) **[D]**.

**Options under the fixed choice (ray query, Vulkan and Metal)** **[I]**:
- (A) *Sub-frame acceleration structures*: K time points per frame, a refit or rebuild per point, each sample's time stratified into one of K buckets. Exact at K times, stepped between them; cost K builds per frame (small at minutes-per-frame rungs) and memory for deforming geometry unless points are rendered in sequence. This is what Unreal and Omniverse ship.
- (B) *Procedural AABBs over swept bounds* with a time-interpolated triangle or curve test in the candidate loop. Cross-vendor, keeps hardware node traversal, continuous time; slower for fast motion because bounds loosen.
- (C) *Software traversal* for motion-blurred objects only (XPU's route).
- (D) NVIDIA ray-tracing pipelines for motion only: one vendor, a second shader model; contradicts the fixed choice.

Recommendation: keep continuous time in the scene package (§6.4) independent of the acceleration strategy; ship (A) as the baseline on both backends, use the intersector on Metal where it helps, and measure (B) against (A) at equal quality for fast motion before choosing the top rung's method.

### 7.2 Material return shape, and non-photoreal shading of arriving light

**What a material hands the integrator.**

| System | Return shape | Evidence |
|---|---|---|
| RenderMan XPU | OSL closures; built-in material closures for Lama, MaterialX and Pxr materials; closure DAG in a per-device pool; eval accumulates over the DAG, sampling picks a lobe stochastically | [D] XPU paper §4.2–4.3 |
| Cycles (SVM and OSL) | An array of closures, each with type, weight and sample weight; one-sample MIS picks a closure by sample weight; maximum count is a kernel setting | [D] [surface_shader.h](https://github.com/blender/cycles/blob/eadd32bb/src/kernel/integrator/surface_shader.h), [alloc.h](https://github.com/blender/blender/blob/2375ab40/intern/cycles/kernel/closure/alloc.h) |
| Arnold, Karma, MoonRay | Closures or lobe lists from shaders (OSL or native); Karma XPU blends up to 16 Standard Surfaces | [D] |
| Manuka | A fixed record computed before tracing: "a data aggregate containing the bsdf inputs, their weights, and the layering setup", compressed per vertex | [D] TOG 2018 |
| MDL (Omniverse, Iray) | Compiled `init`, `sample`, `evaluate`, `pdf` functions for the whole layered BSDF; outputs include the sampled lobe's handle and separate diffuse and glossy terms | [D] [MDL SDK docs](https://raytracing-docs.nvidia.com/mdl/api/mi_neuray_example_df_vulkan.html) |
| MaterialX hardware generators (GLSL, MSL, Slang) | Evaluation only: a BSDF struct {response, throughput} for one light direction, layering by throughput. 1.39.5 (2026-05-22) added the Slang generator and "GLSL probability density functions, providing a foundation for path-tracer use"; the OSL generator emits standard MaterialX closures | [D] [release](https://github.com/AcademySoftwareFoundation/MaterialX/releases/tag/v1.39.5), [mx_layer_bsdf.glsl](https://github.com/AcademySoftwareFoundation/MaterialX/blob/main/libraries/pbrlib/genglsl/mx_layer_bsdf.glsl) |

So the film renderers and the GPU wavefront path tracers that handle arbitrary layering return **lobes with weights (closures)**, and the renderer owns sampling. A fixed parameter record (Manuka; Karma XPU's Standard Surface blends) is faster and fits a single uber-model. MaterialX's hardware code generation does not yet provide production-grade *sampling* of layered graphs (only evaluation plus, since May 2026, PDFs) **[D]**.

**Non-photoreal shading that is a function of arriving light.** Three industrial patterns:

1. *A non-physical lobe evaluated per light sample.* MoonRay's `ToonBsdfLobe` (derived from Lambert) applies a ramp inside `eval()` per sampled direction; `DwaToonMaterial` adds ramp diffuse models, an "extend ramp" that only works with light culling off and visible shadows off, and optional indirect GGX reflections for toon specular **[D]**. It lives inside the path tracer, but the ramp applies per light sample, not to the summed light, so ramp(sum) is not available this way.
2. *A shader-side light loop, then a ramp.* Arnold toon maps the direct diffuse result through a ramp; on GPU it is direct light only **[D]**. Blender's Shader-to-RGB, the same idea, works **only in EEVEE**, not Cycles ([Blender 5.3 manual](https://docs.blender.org/manual/en/latest/render/shader_nodes/color/shader_to_rgb.html)) **[D]**. This fits badly with Monte Carlo light selection and many lights.
3. *A post-lighting hook at sample level, driven by AOVs.* RenderMan 28 steps the lighting of each camera sample in a sample filter, reading diffuse or beauty lighting or dedicated control signals, before pixel averaging; `PxrStylizedControl` writes the AOVs. MoonRay's toon display filter reads albedo, depth, diffuse, glossy and normal AOVs. DreamWorks' Wild Robot writes per-lobe "accent" AOVs and finishes the look in compositing **[D]**.

**Recommendation for the interface being fixed now** **[I]**: a material is a pattern program that returns a bounded closure record: up to N lobes from a fixed vocabulary (the OpenPBR lobes, plus toon diffuse, toon specular and hair-toon lobes), each with weight, parameters and an LPE label. The renderer owns sample, eval and pdf per lobe type, sorts wavefront work by lobe type, and routes labels to AOVs and light groups. Ramp-over-summed-light looks go to a **sample-level post-lighting hook** that sees per-sample lighting by light group and lobe plus geometric AOVs, before pixel reconstruction (§6.2). Pattern code may issue ray queries. This covers patterns 1 and 3, avoids pattern 2, and lets MaterialX and OpenPBR code generation fill the closure record (evaluation of patterns) without needing MaterialX to provide sampling.

### 7.3 Deep output: needed, or replaceable by AOVs and Cryptomatte?

- **Where deep is needed.** Deep compositing is standard in VFX for combining separately rendered elements (volumes, effects, characters, plates) with correct depth interleaving and no holdout re-renders. MoonRay writes deep for surfaces and volumes (plus OpenDCX); RenderMan RIS writes deep; XPU writes deep without volume segments; Karma XPU writes deep **[D]**.
- **What a stylized animation studio chose instead.** For *The Wild Robot*, DreamWorks rejected a full deep workflow: deep "can be 10-40 times larger in file size", slowing compositing. They built **Crypto-Deep**, Cryptomatte extended to store, per asset per pixel up to the Cryptomatte depth, the commonly used AOVs (P, N, UV, Pref, Nref, beauty), calling it "a must for non-binary transparency, while remaining more lightweight than a fully deep compositing workflow" ([SIGGRAPH 2025 talk](https://acm-prod.literatumonline.com/doi/10.1145/3721239.3734128)) **[D]**. Pixar's Stylized Looks run on AOVs, LPEs and filters, with no deep **[D]**. Fortiche's Arcane works from passes and matte paintings **[D]/[S]**. Disney renders *Zootopia 2* shots as separate passes (volumes, characters, environments) recombined in compositing ([Zootopia 2 appendix](https://www.yiningkarlli.com/projects/pathguidinginzootopia2/pathguidinginzootopia2_appendix.pdf)) **[D]**.
- **For this engine** **[I]**: there are no human compositors, and the engine composites its own 2D overlays and 3D inside one frame function. Deep EXR output can be left out of the first cut. What must be a foundation is the sample-level film stage (§6.2) able to keep per-sample (ID, depth, coverage) records, because Cryptomatte, Crypto-Deep-style per-ID AOVs, correct NPR filtering on partial transparency, overlay/3D depth interleaving and any later deep output all come from it. Build Cryptomatte plus per-ID multi-rank AOVs first; deep EXR becomes a writer on top of that stage when a VFX-style workflow (separately rendered volumes) needs it.

---

## 8. Source coverage note

About 45% of the cited primary sources were found or read through Exa (Karma XPU docs, MaterialX, MDL SDK, Cycles source, Arnold docs, OpenPGL, Zootopia 2 path guiding, Crypto-Deep, Spider-Verse linework, RenderMan denoiser docs, Manuka, ReSTIR PT Enhanced, ReSTIR BDPT, reservoir splatting, adaptive sampling, Moana, Blackwell whitepaper and OptiX 9, Apple M5 and WWDC26, Blender Open Data, UE and Omniverse docs, OIDN docs, tessellation-free displacement). About 55% came through the earlier tools before the switch, including the decisive files for §7.1 (Vulkan registry XML, SPIR-V specs, MSL spec, Metal feature tables, NVIDIA driver page), the RenderMan XPU paper, RenderMan 28 notes and the MoonRay source. Exa returned no errors.
