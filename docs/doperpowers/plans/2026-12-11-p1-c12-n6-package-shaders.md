# C12.N6 — Package Shaders: execution plan (2026-12-23)

> **Cites:** `docs/doperpowers/specs/2026-12-11-below-package-design.md`, child `N6`, with 4.11, 4.12, 4.13's material paragraph, `B6`, `B14`, `B15`, `B19`, `NX6`, `NX9`, on `main` at f00641524. That text is the design and the acceptance; this file is its execution. Its writer is session `C12-package-shaders`. A change to a binding sentence goes to `C12`'s writer (palladion-e4) first; those asked for here are in "Changes asked of the composite".

## Purpose

An agent writes about twenty lines of Slang where the engine's own paints, materials and effects stop, and sees them in its next preview. The shader runs at the engine's speed, looks the same on Vulkan and Metal, names the author's own line when it is wrong, and cannot stall the engine.

Two things decide whether that is true for an author. **The rules they must know are few**: whatever only the engine cares about (byte layouts, block sizes, output forms, which form runs) is generated or chosen by the engine and never refused. **The loop is short**: an edited shader is on screen within the preview's own budget (0.1 s, `docs/doperpowers/specs/2026-12-22-edit-preview-design.md`), so compiling happens in a process that stays, and everything a picture does not wait for happens after it.

## Progress

- [x] (2026-12-23) The 2D paint's signature agreed with the sessions of `C2` and `N5`, and published.
- [x] (2026-12-23) The material's signature agreed with 3d-light, C5-3d-content and gpu-driven-rendering.
- [x] (2026-12-23) `shaders/package/palladion/shader.slang` with the data texel, frame effect, frame filter and surface material, compiled for both targets in compute, the material in a fragment stage too; tests in `tools/shaders/tests/test_shader_module.py`. The engine's wrappers stay in `shaders/graph/palladion/graph/package.slang`, which exports the module on, so `N3`'s kernels are unchanged.
- [x] (2026-12-23) This plan read by `C12`'s writer: accepted with four additions, which are in the text; it writes the changes to the composite.
- [x] (2026-12-23) Read once for buildability: twelve findings, all taken. They moved the frame points to a record, closed five gaps in the key and widened the scan.
- [x] (2026-12-23) The interface landed in the 48th (#846).
- [x] (2026-12-23) M1 rest: schema 45, on `c12/n6-schema`: the tables, their validation, the frame's description and its hashes. It goes into the 49th with M2.
- [x] (2026-12-23) M2, the engine's side, on the same branch: the compiler's process, the scan, the run and the build stage.
- [x] (2026-12-23) M2, the author's side: the Python names (below). Reviewed in two halves; all eighteen findings but one taken (the report when a check runs out of steps is left out: an author can do nothing with it). Its example is `python/palladion/shader/tests/look`, which moves to `examples/` and into `docs/authoring.md` with M3, since nothing draws an effect before that.
- [x] (2026-12-23) No shader that may not end is built (rule 1), the most a pixel can take is counted, and the textures of a shader with many values are pushed. Reviewed; the findings were in the bound of an `A or B`, in arrays read past their end or unset, and in floats that are none or infinite, and are closed.
- [x] (2026-12-23) M3 on `c12/n6-draw`: drawn by the frame loop on an L4, on lavapipe and on an M2 Pro. Each picture equals what the checker reads in the same code, within one step of a half (2/256 where a texture is filtered), and is the same drawn whole and in parts. C5's textures and samplers pass on all three. Example `examples/print`, and "A look of your own" in `docs/authoring.md`. Reviewed: a film whose shots share a shader but not a frame height drew the second shot with the first one's code; that, a remembered plan that held its whole scene, and the resident store's count for sets of meshes and textures are closed, the first and the last with tests.
- [ ] Left of M3: whether a neighbour's frames stall while a package's pipelines are made (below), on a quiet L4. Values read from memory cost next to nothing more than pushed ones, so that way stays.
- [x] (2026-12-24) M4's measurements on `c12/n6-forms`, and the specialised form put off by them (Milestones, M4). What a shader costs is measured (`shader-cost`, `cpp/render/package/tests/shader_cost.cpp`) and stands in the node's cost and the checker's limits. A shader too much for a Mac's GPU at the frame's size is refused by its name. The wrapper calls the rounding by its own name, which takes about 8 ms off a compile.
- [x] (2026-12-24) By the advisor's order and not of this child, on `c12/n6-table`: a surface's formula reads a table along itself (`EXPR_SAMPLED_IN_KERNEL`, which is gone). Below, "A table along a surface". cinematic-rendering did the case where the place in the table is the same for the whole surface (#901).
- [x] (2026-12-24) M5 on `c12/n6-repeat`: shaders of several passes, and the mark for textures that differ between threads. As built: Milestones, M5.
- [x] (2026-12-24) M6 on `c12/n6-loop`: a saved shader is compiled before it is asked for. As built: Milestones, M6.
- [x] (2026-12-24) M7 on `c12/n6-material` (#974), over the 50th's line with the copies, schema 58: a surface's material is drawn, on Vulkan. As built: Milestones, M7. On an L4 and on lavapipe a material that repeats what the engine draws gives its picture within 1 of 255 steps. On an L4 the suites of materials, copies, lit surfaces and the shutter pass on that line (6, 4, 3 and 23 tests), and on schema 57 those of surfaces, images and packages (1, 14 and 9). Without a GPU all 235 tests of CTest pass. The Python suite has six failures of the line's own: `test_bake_entropy` twice, `test_bake_faithful`, `test_idiom_table` (mended on the line since), `test_preview`'s list of loaded modules (`palladion.paint.grain` and `.edge`), and `test_supported_bytes[foundation_seams]`, whose sky says since the copies that it casts no shadow. Reviewed before the last merges; three findings, all fixed.
- [ ] Left of M7: the run on Metal once `c5/lit-metal` is in, and copies of a surface that wears a shader, refused by name today.
- [x] (2026-12-24) M8 on `c12/n6-field` (#981), schema 59, for the 51st: numbers on a grid. The record with its checks and hashes, a shader's reading (`Field1` to `Field3`), the leaf in formulas (`ExprOp.Field`) with bounds of its value and slopes over a box, for the evaluators of one place and of many, and its Python (`column.at(place..., component=, moment=)`). Below, "M8". All CPU suites pass; on an L4 a shader reads the definition's numbers within a rounding, in every form a field has, a grid folded over a texture's side among them. Reviewed in two halves, all eleven findings taken: the two that mattered were a grid of one plane whose long side the shader did not fold, and an alpha below 0, which is refused now.
- [x] (2026-12-25) M9 on `c12/n6-tones` (#1000), schema 61, for the 51st: painted surfaces, `P.PaintedMaterial`, the opacity's record. Reviewed once, three findings, all taken. On an L4 the suites of materials, lit surfaces, surfaces and packages pass; ten scenes looked at, below. **Cost** on an L4 at 1080p with painted surfaces over the whole picture: `engine.materials.lit` 2.9 ms where one lamp is named, 2.4 where none is, from 4.1 and 3.7: a point whose shares are alike all round is taken as it is, and neither tables nor lists stand in the kernel's slowest memory. Without the fit of the lamps' shares it was 1.3 ms less before that, so what is left lies in the edges.
- [ ] Left of M9: Metal; a frame that is blurred asks once, at the shutter's middle, with the shares averaged over the shutter, so a fast shadow's drawn edge becomes a smear (3d-light). The page for the exact renderer stands: `docs/doperpowers/specs/2026-12-25-materials-exactly.md`. For the 52nd, agreed with 3d-light and C5-3d-content: light asked at a mark's own place (`ILitAtPlace`), which splits the materials' node in two with the light's own between them.
- [x] (2026-12-25) M10 on `c12/n6-space`, schema 62 until the 52nd gives its number, over `c12/n6-tones` and C12-densities' `c12/bodies`: what a shader draws in space, `P.ShaderVolume`, on Vulkan. As built: Milestones, M10.
- [x] (2026-12-26) M11 on `c12/n6-one-walk`: one walk through a body for a blurred frame, clouds and gases alike.
- [ ] Left of M10: `through` by colour behind it (one share by brightness today; a planet's air reddens itself and not yet the moon behind it); the lens; the light it throws and takes (`casts_shadows`, the lamps asked at a place); mirrors; Metal; `P.ShaderSolid`.
- [x] (2026-12-25) From a film's author, on `c12/n6-tables`. Compile and trial of an effect that loops over `float4 rows[N]`, both targets, on a busy 16-core machine: 24 rows 0.18 s, 240 rows 0.18 s (41 s before, so out of its time), 1000 rows 0.34 s (out of its time before). The trial meets what a value is while it is animated. A `Tex2D` takes an array of floats, exact: a constant column of a `SampledField` with two axes, so no change of the schema's records.
- [ ] Left of the tables: a timed row on an NVIDIA GPU and a run on Metal.
- [ ] Left of M8: Metal (in the mini's queue), and the leaf in a surface's kernel (Fetch, below).

## Measured so far

| What | Number | Where |
|---|---|---|
| The test material of `test_shader_module.py`, edited, in a process that keeps the compiler loaded: front end / SPIR-V / Metal | 55 / 49 / 39 ms, medians of 23 | palladion-eng1, one-minute load 10 of 16 cores |
| The same by running `slangc` once for each target | 0.43 s and 0.41 s | same |
| A global session, once in a process | 163 ms | same |

| A light effect (a vignette with grain) through `pld-shaderc`, edited each time: SPIR-V / with Metal beside it | 102 / 124 ms, medians of 15 | palladion-eng1, load 17 |
| The same, tried at 424 pixels of the scene's values and its ranges | 11 ms, 135,000 steps | same |
| The heavy example's two targets: a fork of a warm session / a fresh session in a warm process | 159 / 295 ms | same |

| The driver's pipeline from new SPIR-V: the vignette / a blur / 18 octaves of noise with a grade | 18 / 19 / 130 ms, medians of 14 | palladion-l4, driver 615.71.10, its disk cache off |
| Metal's front end from new text, as the layer had it / as Metal 3.0 | 600 to 770 / 60 to 80 ms | mini, M2 Pro, busy |
| Metal's pipeline from that library | 18 / 25 / 38 ms | same |

| The 8 s film of `examples/print` at 1080p and 30 a second, encoded, whole job: without / with its shaders | 0.19 / 0.47 s, so about 1.2 ms a frame | an L4 beside palladion-l4, load 30, not quiet |
| The film without shaders, 12 times, while another request draws with shaders the daemon knows / with six it has never seen, one after another | at most 0.22 / 0.33 s; alone at most 0.19 | same |

| A picture's operations, 17 shaders: each operation as the builder counts it, L4 / M2 Pro | 45 to 90 / 240 to 580 fs | an L4 beside palladion-l4 (load 27, the GPU to itself, at its power limit) and the mini |
| A texel read beside the last one / far from it | 2 to 5 / 60 to 70 ps, on both | same |
| Values read from memory against pushed ones, two light effects | 2 us at 1080p on the L4, nothing on the M2 Pro | same |

| A pattern of 448 x 252 grown in 1 / 64 / 1024 / 4096 passes, on the GPU | 1.5 / 2.5 / 13 / 47 ms | mini, M2 Pro |
| The same | 0.6 / 0.9 / 14 / 48 ms | palladion-l4-spot2, load 18, the GPU to itself |
| The processor's part of it: plan, make and record | 0.14 / 0.26 / 2.2 / 8.2 ms | mini; 7.0 ms for the 4096 on palladion-eng1 |

| `palladion preview --at 3` of `examples/print` at 960 x 540 with `print.slang` just edited, whole command: asked 0.6 s after the save / at once | 70 / 195 ms | mini, load 5 to 8 |
| The same at once, its parts: Python, the compiler, the checker, Metal's library and pipeline, the drawing | 25, 60, 21, 80, 7 ms | same |
| The same before M6, at once | 265 ms | mini, load 16 |

A video beside new shaders took up to 0.1 s longer, which is about what the driver takes for their pipelines. The compile runs on the request's own thread, so what is shared is the driver or the processor; the machine was busy, so which one is still open.

One target takes about 0.1 s warm on that machine and both by `slangc` 0.84 s. For a light effect, from an edited file to a pipeline, that makes 0.12 s where Vulkan draws and 0.2 s on a Mac; what is left is mostly Slang's front end.

**Metal's texture classes were most of a Mac's loop.** `texture2d` and its kin in Metal's headers cost 170 ms for each access a module names, at the newest language version, and 13 at 3.0. The layer now names 3.0 for every module (#871), which takes the engine's own 175 from 57.6 s to 12.5 s; the code is the same operation for operation.

| A 1080p picture that lit spheres of one material fill, GPU, medians of 3 runs of 24 frames: `engine.materials` with a constant material / with one that repeats the engine's look (`cost.sh`, `pld-first-3d`) | 0.96 / 1.08 ms | palladion-l4, `tools/measure --quiet-gpu`, schema 56 |
| The light with those records / with the engine's own material; `engine.surfaces` in all of them | 0.60, 0.62 / 0.55; 0.67 to 0.73 ms | same |

## The author's side

`import palladion.shader;`, a type that implements one interface, and a `Params` struct. Nothing else is asked:

- **`Params` has no layout rule and no size limit.** Fields stand in any order: `float3`, `bool`, matrices and handles as is natural. The builder reflects the struct and writes the code that fills it from plain words and handles, so one block has one layout on both targets. Without this the obvious struct is refused: a `float3` in a pushed block takes 12 bytes in SPIR-V and 16 in Metal, and Metal's reflection misplaces what follows a handle. The test's `UNPACK` is that generated code by hand.
- **The same film is drawn at many sizes.** The frame points say where a pixel is in the frame's units and how large it is in them (`FramePoint`), so a vignette or a blur looks alike in a preview and a 4K master. A filter's reach may be measured in either.
- **A shader has one seed**, whatever its values are. If values moved it, a paper texture would boil while only its ink colour faded. What should flicker takes a value that moves. Two uses of one shader would have the same grain, so the module's `random` asks for a number of the author's own.
- **Values come from the scene** and are animated as every other property is, so a value enters the frame key. **No interface passes the time**: a key covers source, values and textures only (root `I2`), and two frames that differed in time alone would share one.
- **Two marks on a field say what its type cannot.** `[Color]`, on a value or a texture: the author gives an sRGB-encoded colour as everywhere in the SDK, clips mix it so, and the engine converts it once to what the point works in; without the mark a material would get a washed-out colour and nobody would be told. `[Range(low, high)]`: the scene's values are held to it, and the checker's CPU run samples it; a field without one is tried at the values the scene gives it.
- **A mistake is a message with a place**: in the Slang file for what the compiler or checker finds, in the Python script for a field that is missing, unknown or of the wrong type.

**In Python**, settled with C3-Manim-Advisor (2026-12-23):

```python
paper = P.ShaderTexture("look.slang", "Paper", size=(1024, 1024), cell=.02)
grade = P.ShaderEffect("look.slang", "Grade", amount=0, ink=P.RED, paper=paper, photo="wall.png")
smear = P.ShaderEffect("look.slang", "Smear", reach=.3, radius=.1)
scene.camera.add_effects(grade, smear)          # the whole picture, in this order
night = P.Layer(hills, trees, effects=[smear])  # one layer's picture, when layer filters are there
scene.play(grade.animate.set(amount=.8))
scene.camera.remove_effects(smear)
```

- Names begin with `Shader`; later `ShaderPaint` (a colour, wherever a colour goes) and `ShaderMaterial`. One class for effects: the type says whether it is a filter, and one that is has a reach, or is refused at its line.
- An effect is an object without a place, as `ValueTracker` is: `.animate.set(name=value)`, updaters, and `grade.amount` to read a value. A field named as something an object has goes through `values={...}` and `grade.value("size")`, refused by name otherwise.
- They are done to a picture, the camera's or a layer's, and not added to the scene. A call after a `play` acts at that moment, and is built so that a play can record it.
- **What only the type knows is the build's to decide**, so Python never reads Slang: whether an effect is a filter, how many components a texture's texels have, a sampler that is not given (smooth, held at the edge). A colour comes with its alpha, which a `[Color] float3` leaves.
- **Where they stand** (settled with C4-frame-output, 2026-12-23): the composed picture, the camera's bloom and halation, its grade, the author's effects in their order, its grain, what is fixed to the frame (captions), the conversion for the output. So an effect is written once for every output, in linear light over sRGB's primaries with white at 1, clamped neither before nor after it. Until the picture is split for what is fixed to the frame, effects cover that too. Paper and ink multiply the encoded colour, so the module has the pair (`encoded`, `linear`).
- **As built** (`python/palladion/shader`, `core/shaders.py`): a field of numbers is a tracker over its ShaderValue node, one for each row, so whatever moves or reads a tracker does so here; coming and going after a play is a play of no length. An effect used as an object that draws (added, faded, moved, grouped) is refused by name. `ShaderSampler` says how a texture is read. A picture's file is decoded by the toolchain's ffmpeg with fixed flags.

### The points

| Point | Interface | State |
|---|---|---|
| Data texel, frame effect, frame filter | `IDataTexel`, `IFrameEffect`, `IFrameFilter` | published; signatures as `N3` built them |
| Surface material | `ISurfaceMaterial` | published; below |
| 2D paint | `IPaint` | published; below. `C2` draws it |
| Layer filter | — | light-transport's to add, over a layer's kept picture (render-research), with a declared reach |
| Look | — | `C4`'s to add once its HDR work has a picture the owner chose. A function of the colour and the screen's peak, no position and no seed. Compiled into the composite and not made a table: `K6.b` measured a 65³ one up to 39 codes off |

### The 2D paint, as agreed

With light-transport, render-research and C2-shapes-svg:

- **A paint has a kernel of its own that writes a picture, and the draw reads it one to one.** No package code runs in the 2D compose kernels: a driver gives a kernel the registers of its worst path at every pixel, and splitting rare paints out of them took one scene from 3.94 to 2.64 ms (light-transport). So a paint has no specialised form.
- **It works the same wherever the coverage is computed.** The CPU's 2D member finds coverage only; colours are always the GPU's, on a Mac too. The exception is content that is blurred, painted on the CPU today: a package's paint inside it is refused by name until blurs are made on the GPU.
- **It is not told where on the screen it is**, so every paint can be kept in its shape's space and read again as the shape moves. One fixed to the screen is a paint on a shape as large as the frame.
- **It must answer outside the shape too,** and fade detail finer than the step it is given (`resolved`).
- **On a stroke it can be told where along the stroke it is** (`kReadsStroke`), for hand-drawn lines. Refused by name until the renderer supplies it.

### The surface material (`B14`), as agreed

- **It returns a `Material`: how the surface scatters light and what it emits.** Only the module's functions make or change one (`metalRough`, `.emitting`, `.withNormal`, `.occluded`); its fields are `internal`, which the pinned compiler enforces. So a later clear coat or glass breaks no package. The engine makes its own `Scattering` (`shaders/light/lamps.slang`) from it, and adds position, eye, exposure and the widening of the highlight inside a pixel.
- **It is told a `MaterialPoint`**: position in the scene and in the surface's own space, normals, the eye's direction, two sets of (u, v), a colour and a value per vertex, and the change of each that a pattern needs filtering by. No lamp, shadow, sky, time, seed or pixel number. The record is not a memory format: its `float3`s have no common layout.
- **It declares what it reads of the mesh** (`reads`), because the engine fetches only that, and a mesh without it is refused by name.
- **It is handed on in 16 bytes** (`Material::packed`), pre-exposed. Bits that later kinds of material use are 0 today, and more parts go to a second block, so old records stay valid. The engine's own materials are never packed.
- **`spread` travels with a normal**: how much the normals it stands for differ inside the pixel. `tangentNormal` finds it from how much shorter an averaged normal is, and leaves out what the rounding of 8 bits alone does. The engine adds it to the square of the highlight's width, after the clamp of what the footprint gives (3d-light).
- **Holes are no function.** A surface that cuts takes a texture over (u, v) and a threshold, which shadow rays and the raster of triangle numbers sample themselves (3d-light). A package's material on a transparent surface is refused by name until glass is shaded where its lists are folded.
- **It runs between `engine.surfaces` and the lighting** (gpu-driven-rendering), over the tiles that hold its surfaces. A frame without such a material has no such pass.
- **Its record is found as the engine's surface is** (settled with gpu-driven-rendering, 2026-12-24): indexed as `surfaces.slang` indexes a surface, with a flag of the draw that says it has one. One dispatch for each material goes over the lists that `find_surfaces.slang` writes.
- **On a see-through surface, once that is allowed, it is evaluated in the fragment stage** and never goes through `packed`. How much is seen through it would be one more function (`.seenThrough(share)`); 8 of the record's 12 spare bits are kept for that, and gpu-driven-rendering is asked before it is added.
- **A stylised look of the light itself** (toon steps, painted shade) is another point with another name: M9, `ISurfaceTone`. A path tracer serves it too: it asks once where a path meets the surface, from the light that comes there straight from the lamps.

## The resource kind (schema 45)

The number and the form are agreed with palladion-architecture-design, whose the first and third points are. `cpp/ir/schema/package.fbs` states each table; here is why they are so.

- **A shader is a node that defines and paints nothing, as a gradient is** (`Shader`). Its uses name it: the scene's ordered frame effects and filters (`Composition.effects`) now, a paint, a material or a look as each point is added. `point` is an enum that grows, and a reader refuses one it does not know by name.
- **Each value is a child node, `ShaderValue { field; element; size }`, with one property of four components**, as a gradient's stop is. Clips reach a (node, property) pair and nothing inside a kind's table, so tweens, springs, `from_current()` and rates work on a shader's values with nothing added. `element` is what Slang writes `m[element]`: a matrix's row or an array's entry; a long table is a data texel's job. `size` is how many numbers the scene gave, so that three given to a `float4` is an error and no guess.
- **Reach and identity are properties of the `Shader` too, and no expressions of their own kind.** `ShaderReach` holds the reach, in the frame's units or in pixels (`reach_unit`), and the node's own `Visible` is the identity: at 0 the effect is left out of the frame. An expression that reads the values reads them as any other does. So both are evaluated, enclosed and checked for cycles by what exists, and the frame key takes the reach's value and no expression.
- **Textures and samplers are lists on the `Shader`**, since no clip moves them: a texture field with an image resource, or with another `Shader` node that is a data texel; a sampler field with its filter and its wrap for u and v. Whether an image holds colours or numbers is the field's `[Color]`, so it is in the source: an image resource is sRGB-encoded, and a normal map decoded as colour bends every normal.
- **A data texel's format and extent are on its own node**: one node, one product, one key.
- **`source` holds what the author wrote alone**: the file with the type and every file it imports. What compiled it is one for the package (`Baked.shader_build`): the published module's text, the compiler's version, and `generator`, the identity of the builder's text round each shader, `rounding.slang`, the options and the rewrite that pins contraction. The frame key takes the source with the module and the compiler (`shader_program_hash`), the seed the source alone, and the render key the generator. See rule 2.
- **`Baked.shaders`** holds what the build adds for each distinct (source, type): the reflected fields with their names, types and marks, what a material or paint reads, and the code: one resource for each (kernel, target), and with a specialised one the engine build it was compiled against. Code never enters a frame key.
- **A frame's description lists what is done to the whole frame** (`FrameDescription::effects`, `ShaderCall`): each with the words of its fields in the order of `Params`, integers rounded and ranges applied, so that two frames whose values land on the same bits are one picture. Its values are those at the frame's first instant, whatever the shutter.
- The builder writes the text of a kernel; the daemon never composes one.
- **A repeated kernel needs nothing of `Shader`.** `BakedShader.passes` (schema 50) holds the author's own rule for how often it runs; the scene gives values and says nothing of passes.

## Binding rules of this child

1. **No frame waits for a package's shaders and none is disturbed by them.** Loading goes by the one route `N3` left (a registry over the base snapshot, `add_implementation`, `freeze`, then warming), on an Owner thread. A shader that fails ends its own job with a message.
   **None can hang, by its form.** Every loop has a counter that moves one way by a step of a known least size, tested each round against a limit with a greatest value whatever the shader is given and reads; what a value of `Params` limits says that value too, by a `clamp` or a `[Range]`, to which the engine holds the scene's values in each frame. Anything else is refused at its line, with how to write it (`for (int i = 0; i < 200 && more; ++i)`). A lost device ends the daemon, so a watchdog in it would not keep a hang from other jobs, and a probe in a process of its own would hold a second device and make each preview wait for it. The engine's own kernels keep the same rule (4.6).
   **And how much a pixel can take is known before any runs**: the build multiplies the limits. A loop of 2^20 rounds is refused, a pixel of over 1e9 operations too (a texel read counts 50), and above 1.3e6 the author is told at the heaviest line, which is up to a second a frame at 1080p on an M2 Pro and a fifth of one on an L4 (`Work`, `cpp/shaderc/include/palladion/shaderc/spirv.h`). A frame's dispatches are cut by the same number, as every node's are by its cost.
2. **No key is silently wrong.** What can change a package kernel's output, and where it enters:
   - *The frame key, through the node's hash:* `point`; the source closure and the type's name; every value; every bound texture and sampler; a data texel's format and extent; and a filter's reach with its unit, since its loads are clamped to it. A repeat count that reads the output's extent (M5) enters as its expression and not as its value, or the preset would enter the frame key.
   - *The render key:* `Baked.generator`, for a frame whose graph holds a package kernel. The render epoch covers the daemon's build, and this code was made by whatever build made the package; without it, a rebuilt package would be answered with the frames of a wrapper since repaired. It is not in the frame key, which names the picture and not the tool.
   - *The seed* is taken from the author's own files and the type's name alone. With the published module and the compiler in it, each point added to that module would change the grain of every existing film.
   - *Nothing else can be read.* The scan refuses, in the SPIR-V: any pointer, binding, group memory or input the shader was not given; a texture or sampler whose handle does not come from `Params` or, for a filter, from the frame it was handed; any other use of a handle's bits, which are a table's index on one backend and a resource id on the other; and an undefined value. In the author's source it refuses what makes code differ by target or bypasses the compiler (`__target_switch`, `__intrinsic_asm`, `spirv_asm` and their kin), since only the SPIR-V is scanned.
3. **The scan reads code that holds only the author's.** Where the engine's wrapper loads values through an address, the scanned build is one whose values are pushed; block size is no limit to a module that is never run. **No picture is drawn from code that was not scanned**, a Mac's preview included, so SPIR-V is made on every host.
4. **Two forms, one picture.** A frame effect has a separate form that runs on any engine build and a specialised one inside the engine's pass, contraction off in both. **Which one runs is the engine's choice by time measured on that machine** and enters no key. A specialised form shares its registers with the engine's pass, and on NVIDIA a kernel that spills runs several times slower, so fusing is not assumed to win. The answer is fixed for a shader when its package's registry snapshot is made (the form is registered or it is not), so the lowering stays a function of its snapshot and no frame can change it.
   **Each shader earns its specialised form** (palladion-e4): the probe draws both forms on its small target, and the specialised one is allowed only where the bytes are equal, remembered by code, driver and device. No test of ours holds an author's code to its separate form, and a form that differed would put two pictures under one key. A shader that fails this runs separately from then on; the probe's record says so and the author is not troubled.
5. **A material has two forms for the same reason** (3d-light; since 2026-12-24 M7 begins with the second and makes the first only if a measurement asks for it): one compiled against the engine's own layouts, for the build it was made with, and one that reads points the engine has written in a published packed layout, for any other. Until the second exists, a daemon that opens a package from another engine build compiles its source again off every frame's path and keeps the code by (source, type, engine build), as it does for a specialised effect. It does so only with the compiler version and the published module that the source closure holds, since the key names those.
   Where it cannot (a render machine without the compiler, or an engine whose module differs), an effect runs separately and a material is refused by name, with the command that rebuilds the package. `B14` promises more than that refusal, so **the second form lands before the first film with a package's material is published**; it is also the oracle of the first. A look has no separate form, because nothing runs between the composite's classes of steps, and is compiled again or refused.
6. **Surfaces of one code are shaded by one dispatch, whatever their values** (palladion-architecture-design). Many objects with one shader and different values is the ordinary case (a forest whose leaves differ in tint), so a material's kernel fetches its values by surface and never has them pushed. Their textures then differ between a dispatch's threads, which Vulkan must be told (`NonUniform`). The module's `sample` says it. For an author's own `SampleGrad` or `Load` nothing outside their code can say it in Slang, so the builder writes the mark into a material's SPIR-V, as it writes the one that pins contraction.
7. **Nothing an author cannot see is left for them to choose.** A limit that remains (a texture's size, a repeat's maximum) is refused with the number and the line.

## Milestones

**M1. The interface.** The module, this plan, schema 45. *Done when* the waiting sessions can write against it and a package can hold a shader.

**M2. The compiler and the checker's parts without a GPU.** A compiler process (libslang, the pinned version): a tool the build job owns and no fourth process of the architecture, one for each daemon, started when first asked, given up when idle, waited for by nothing on a frame's path. A source that ends it twice is named. It reflects `Params`, writes the unpacking and the wrapper, emits both targets by the shader tool's rules, and runs parts 1, 2, 3's CPU run and 5's declared reach. *Done when* the acceptance's package builds, each of those faults is refused at the author's line, and a killed or hung compiler costs one failed build and never the daemon.
- For a preview (M6), the SPIR-V is made and scanned, then the Metal text where the host needs it, and the picture is drawn; what is left of the other target and the CPU run follow, and a package is written only after them. Today a build waits for all of it.

*How it is built*, `cpp/shaderc` (its CMakeLists names the parts) and `cpp/daemon/jobs/src/shader_stage.h`:
- **The process forks itself for each request.** It loads the compiler and the engine's modules once; the child begins with all of that, so a request costs half of what a fresh session does. What a shader does to the compiler ends the child: a limit on its processor time, not on the clock, tells an endless loop from a busy machine. Metal's text is made in a second fork beside the SPIR-V.
- **The CPU run interprets the SPIR-V that ships** (`spirv.h`, `Runner`), in place of Slang's CPU target. That target needs a C++ compiler on every Linux machine that builds, and a 107 MB library on a Mac; it compiles other code than the GPU runs; and it can only say that a result is no number. The interpreter knows the line, what made the number, a read past an array, a value never set, and steps without end, and needs no sandbox. The code is compiled with its lines, which changes nothing else of it, and they are taken out of what ships; so what was scanned and run is what is drawn.
- **A result the standard leaves open is a fault**, since two devices may answer it differently (ask `isnan` first): a NaN compared or clamped, a negative number made a `uint`, a whole number divided by 0. It is refused where the scene's values or a field's range reach it.
- **A value never set is refused where something hangs on it**: what the shader returns, a branch, an element's number, a place in a texture. Until then it is carried, by the scan and by the run, and what is made of it counts as never set too; the message has the line that first computed with it. It is no fault by itself: where a shader uses two parts of a colour, the optimiser drops what set the third and leaves every operation on all three (a film's `linear(cubic(...))`, of which red and green were used, was refused for the `bool3` inside `linear`). Such an operation has no effect beyond its own result on either backend.
- **The stage compiles beside the others**, writes the rows after the bakes, and tries each shader on the calls the finished scene makes (`scene::shader_calls`): it looks at every clip a number of the shader follows, at its ends and at seven places inside, and takes up to 48 calls, each the one least like those before it. The tries are as many as with eight frames, spread over more moments. Clips in a layer of its own time are looked for where that time comes to them. A table is tried with its own numbers: up to 2^20 of them whole, of a longer one four bands of whole rows, and a try that reads another row says nothing. Each moment is tried with its own textures, whose steps count with the shader's; a shader that takes all the steps a check has is tried at fewer places and on less of its ranges. Answers are kept by the hash of all that went in, so an edit of the Python script compiles nothing.
- **One kernel for each shader**: a frame effect and a filter write binary16 (the frame's product), a data texel its own format, so the rounding follows from the node. The scene's frame height is a constant in the kernel's text: the pushed block has no room for it, and the frame's view is in the key with it.
- **A long array of Params is read where it lies** (`shaders/graph/palladion/graph/tables.slang`). Filling Params entry by entry took the optimiser 20 s for 240 rows, and a local array read by a variable index is slow on NVIDIA. In the code that ships each array field is a small type that reads its entry from memory, with its index held inside: `Job::in_place` puts that type in the place of the array in the text of Params. An array that the text ever names but to read an entry or its count is copied: a function that takes it whole may be another than the one that would take such a type. So are all where the text does not compile with those types, as where an entry is written to. Something in space and the place of a mark's light have the same. The code that is examined has arrays, given at once, so a read outside one is told as before.
- **The generated block is flat**: plain words, then the handles. Past 80 bytes the words and the samplers' handles are in memory, and their address and the textures' handles are pushed: a frame knows the handle of a texture it makes only as it is recorded. The code that is read is the pushed one (rule 3). Beside an address there is room for nine textures, and a shader with more is refused.
- **Loops are read in code compiled without optimisation** (`cpp/shaderc/src/loops.cpp`), a third output beside the two: the optimiser drops a loop that never ends and all that follows it, while in Metal's text it stands. Three things are let pass on purpose: the least int's negation, the last digit of a float's range, and what `min`, `max` and `clamp` make of a number and none, for which devices give the number.

**M3. Loading and drawing.** The three published points on both backends from a package opened by the daemon. *Done when* the acceptance's "same pictures" holds, against the checker's own run too, and other jobs' frame times do not move while a package opens.

*How it is built* (`cpp/render/package`, named beside `exprnodes`, which used the route first):
- **A node for each call, whose one parameter is the call's hash** (`ShaderCall::hash`: program, values, textures, reach). What it holds comes from the frame's data. Its inputs are the picture and, in the order of its fields, the textures that other shaders make; a data texel's product is shared between frames, so one that holds still is made once.
- **The kinds are the engine's, and hold in every registry**: `package.effect`, `package.filter`, and a data texel for each of its nine formats, since a form belongs to an implementation. A scene's registry adds one implementation to each, with a pipeline for each of its shaders. So the preset's key is the same for every package.
- **The picture they write is binary16** (`package.picture.v1`), rounded by the form's own function; the output kinds read it beside the composite's own.
- **Pictures of files are resident textures** in the loop's one store, asked for with the frame's meshes since a frame reads one set. The smaller copies are made by one library (`cpp/render/pictures`) for surfaces and shaders alike. The samplers are the layer's fixed eighteen; `squares` is nearest where enlarged.
- **`Baked.generator` enters the render epoch of a package's jobs** where it has shaders, all of them: finer than that saves nothing, since another generator comes with another engine build, which changes the epoch anyway.
- **A lost GPU names the author's shaders**: the daemon writes into its log what it draws with, and a client whose daemon went away reads there whether the GPU was lost and with which shaders.
- **The checker's comparison with the GPU, and the cost on that machine, wait for M4**, whose probe needs the same small target. No picture waits for them. That a backend draws what the checker's run gives is a test of the engine's, on every host.

**M4. What a shader costs, and where it runs.** *Done:* the node's cost and the checker's limits are measured. *Put off by measurement:* the specialised form. In us a frame, for the 2D composite of one step, the effect and the encode:

| | own pass, as built | inside the encode | inside the composite |
|---|---|---|---|
| a vignette with grain, L4, 1080p / 4K | 239 / 1268 | 155 / 957 | 129 / 589 |
| the same, M2 Pro | 785 / 3043 | 628 / 2435 | 607 / 2390 |
| 24 fields held at once (many registers), L4 | 706 / 3401 | 781 / 3791 | 668 / 2917 |
| the same, M2 Pro | 3082 / 12301 | 3279 / 11625 | 3155 / 11216 |

- The composite is the place for it, and not the encode: about as fast or faster in every row, and one kernel for a shader where the encode needs one for each output kind.
- It is worth 0.11 ms a frame at 1080p on the L4 at most, and 0.18 on the M2 Pro. The composite is one of several passes (one step, several, several views, formula surfaces), each to be compiled again over the author's type. It enters no key and no schema and changes nothing an author writes, so it can come at any time. Rule 4 holds for it then.
- **First, when this is taken up:** a composite that stores its picture in binary16 where an effect reads it. That alone brings 1268 to 835 us at 4K on the L4 and 239 to 175 at 1080p, and changes little on the M2 Pro (4% less to 7% more). It takes a second kind beside `engine.composite`, since a kind's form is one for a preset.

**M5. The repeated kernel.** *As built*, with the changes asked of the composite below (14 to 17):
- **Two interfaces of their own**, `IFramePasses` and `IDataPasses`. `eval` is told its pass and given what the pass before wrote, and a frame's pass the frame as it was too. The type says how often it runs (`passes`) and, as an `IPassSize`, how large each pass's picture is. In Python nothing changes.
- **The rule is the author's Slang, run by the engine.** It is compiled to a small SPIR-V module of its own, scanned and held to the loop rule like any shader, and stored with the package (`BakedShader.passes`). The checker's interpreter runs it (`cpp/shaderc` `passes.h`) when a frame is made, on the values and the size of what is made, and remembers its answers. So the frame key holds the count through the source and the values, and one film has one key at every size.
- **The count reaches the plan as a derived shape parameter** (`ParamDecl::derived`, new in `N3`'s contract): it follows from the node's other parameters and the preset, enters the plan's memo and never the node's hash.
- **One node of k passes.** They hand on their work in two textures of the node's own that take turns, or one for each pass where the author gives sizes. No key and no store knows of them.
- **A texture's passes are in 32 bits, a frame's in 16.** What adds up over thousands of steps must not be rounded at each. A frame's passes are read through a sampler, which an M2 cannot do in 32 bits, and are large.
- **At most 4096 passes, 64 with sizes of their own.** A count past that is refused with the number: at the build for the heights 360 to 4320, and for the frame when it is drawn.
- **The checker tries each pass on what the one before it really wrote**, texel by texel as they are read, on a frame of 36 rows, or the next larger one for which the rule gives passes, for as many passes as its steps last. It never guesses a late pass's input, which could refuse a correct shader. What all passes together take is held to the limits a single one has.
- **A small pass costs about 12 us, on an L4 as on an M2 Pro**, and 2 to 4 us of the processor. Both GPUs wait for one pass before the next, so a pattern of thousands of steps gains nothing from the larger one until its picture is large. What would lift that is under Open.
- **The mark for textures that differ between a dispatch's threads** is written by `shipped(module, true)`. Its first user is a material's kernel.

**M6. The loop.** From saving the Slang file to the picture, timed whole. *Target:* 0.1 s for a frame effect at the preview's size. *As built*, on `examples/print` (two shaders of one file, 960 x 540, `palladion preview --at`):
- **A saved shader is compiled before it is asked for** (`cpp/daemon/jobs/src/saved_shaders.h`). A build tells the daemon which files its shaders came from. The daemon looks at them twenty times a second, and builds the scene again with a text that was saved: compiled, tried, and its pipelines made. An author who saves and then asks, an agent always, waits for none of that, however heavy the shader is. Everything is found by content, so a build that comes sooner shares what is under way, and one that finds nothing does its own work. It stops half an hour after the last build.
- **The source's bytes are the SDK's own** (`cpp/ir` `shader_source.h`): a shader's seed and keys come from their hash. One sum stands in a test on each side.
- **What two builds ask at once is answered once.** `--at` builds a frame and the scene side by side, and each had every shader compiled for itself. An answer that failed is asked for again by whoever joined it. The frame waits for the checker's word too (21 ms on a first look): some shaders that would hold a GPU for seconds are refused there alone.
- **The rounding is one function of four numbers, in a module by itself** (`rounding.slang`), and the wrapper imports nothing else of the engine's. Each of Slang's own functions a kernel calls is time in every target's emission: `clamp` alone is 4 ms.

**What is left of a first look** is the compiler's and Metal's own time. Metal's front end takes 3 ms for a kernel without textures and 12 more for each kind of texture type that it names, whatever is done with it; a frame effect names two. Neither the order of the includes, nor the optimisation level, nor calling the functions beneath the texture's methods changes that.

### M7: a surface's material (design, 2026-12-24)

*What an author gets:* `P.ShaderMaterial("look.slang", "Marble", grain=.4, vein=P.RED)` on any solid, mesh or formula surface, lit, shadowed and blurred as the engine's own.

**One published layout from the start, and no form compiled against the engine.** This replaces the order of rule 5. An engine kernel finds the points of the surfaces that wear an author's material and writes each in a packed record of a published layout; the author's kernel reads points and writes `Material::packed`; the light reads that. So:
- a package's code holds nothing of the engine's 3D, runs in every engine build, and `B14`'s "renders the same pixels" is true from the first day;
- the compiler's process stays as small as it is, and an edit costs what an effect's does;
- the author's kernel is small, which on NVIDIA is what decides (a kernel is 1.4 to 1.9 times slower for code that it merely contains, advisor 2026-12-24);
- a dispatch is one thread a surface, packed tightly, not one a pixel of a tile.
*(Since 2026-12-26 the author's kernel finds its points itself: "The points are found once", below.)* The price is writing and reading about 50 to 70 bytes for a surface that wears one, estimated at 0.3 to 0.7 ms for a full 1080p picture on an L4 and measured at 1.0 (Measured so far), while fetching the triangle inside the author's kernel would cost a second fetch instead. **To measure:** both ways on the L4, before anything is made of the second.

**Kinds of their own** (as built): `engine.materials`, and `engine.lit3d.materials`, the light that reads it, each with its `.wide` for the views a moving frame is made from. A preset names one implementation group a kind, so a light with one more input is a kind rather than a parameter of `engine.lit3d`; and both are registered only for a package that has such a shader (`materials::add_materials`, `view3d::register_material_lit`), so any other package's graph, pipelines and keys are what they were. The product is `materials.v1`: `first`, 16 bytes a pixel for its first surface, and `rest`, 16 bytes by `Surface::index`, defined where the surface's draw says that it has a record (`kWearsShader`, the first bit after the images'). Passes:
1. *addresses*, *initialize* and, where a shader makes a texture, *handles*: what the CPU knows goes into one slot, Work.
2. *find* (the engine's, `shaders/view3d/find_materials.slang`), 8 x 8 pixels a group, cut by rows. For each surface whose draw wears a material it writes the point into a pool taken from by a counter, and a run `{first point, count to 64}` into the list of its shader. Points, runs and `rest` are capacities: a frame that needs more is drawn again and the room is remembered.
3. *materials*: one pass for all shaders, as none waits for another. A shader's runs lie in slabs of a power of two, each with an indirect dispatch, a run a group of 64 threads whatever draws they are of (rule 6). The pass is cut by slabs, at most 128, and a slab is as small as the bound on one dispatch asks. A frame's surfaces wear at most 64 shaders. One that is too dear even so is refused by its name and its counts of operations and texel reads.
4. *report*, which the capacities are judged by.

**The point** (`shaders/graph/palladion/graph/material_points.slang`, its version in the kernel's name): 13 words, 5 more where `reads` asks for u and v and 4 for the second pair. It holds where its record goes, its look, which side, its position, flat and shading normal, and the normal's change to the next pixel; positions' changes follow from the view and the flat normal, own ones by the look's matrix, worked out in the wrapper round the author's code. *Looks*: for each draw that wears one, the matrix to its own space, its values as an effect's in memory, its handles. Draws are relative to the frame's origin, which `View.scene` gives back, so `position` is the scene's.

**The light** reads the record in a build of its kernels of their own. It fills `Scattering`, `open` and `leans` before `litLight` and touches nothing behind it (3d-light): the record's spread goes into `widthInPixel`'s third argument, a bent normal passes `towardsViewer`, lamps are still cut by the flat normal. Shadows and sky are asked before and never see it, so a material neither cuts holes nor displaces. Later: only in the tiles that show one, a class of gpu-driven-rendering's general tiles.

**Decided while building:**
- *An author's values reach a surface through its gradient step*, which every surface already has for a formula of its look; so a value that moves needs nothing new in the scene.
- *What a ray, the fill and the default lamps see of it is one plain colour*, the surface's own `BaseColor`: `color=` where the author states it, else the linear mean of the colours given to the material, else grey 0.5. This replaces the mean of the checker's samples: it is known when the scene is written, it follows the author's colours from the first frame, and the author can state it.
- *`own` is the mesh's own coordinates, before the object's scale*, so a pattern keeps its place in a thing that grows. `docs/authoring.md` says so.
- *Emitted light is given in cd/m2* and pre-exposed in the wrapper, by the view's exposure.
- *Beside a material*, `color_by`, a palette, images, metalness, roughness and a normal map are refused in Python, as is `set_color`: two owners of one look.

**Metal:** `engine.materials` is Vulkan's, as `engine.surfaces` is. There the frame maker refuses such a frame by name. (Not at the build: a package is built on either host, and Linux draws it.) It takes the same nodes once `c5/lit-metal` joins.

**Refused by name at first:** on a see-through or fading surface (only in the frames where it lets light through; an entrance by `FadeIn` needs the fragment form next, a materials node for `engine.surfaces.front`'s classes), on a copy, on display-referred content, on a mesh without what `reads` asks for, and for `kReadsColor` and `kReadsValue`, which no surface brings yet.

**Schema:** `ShaderPoint.SurfaceMaterial`, `Surface.shader`, and in a frame's description `Draw3::shader`, a `ShaderCall`, whose hash enters the draw's.

**Accepted by:** a material of constants gives the bytes of the draw's own material, within the record's 10 and 8 bits; a pattern equals the checker's run of the same code at the same points; two surfaces of one code with different values and textures; a moving frame; an error names the author's line; an edit is on screen as fast as an effect's; a scene without one has the same graph, pipelines and time as before.

**The points are found once (2026-12-26, `c12/n6-found-once`).** In films full of authors' materials `find materials` took 0.7 to 1.3 ms, mostly to write points of 52 to 72 bytes and read them again. Now that pass only says where each material shows, and the kernel round the author's code finds the point itself, from the view's surfaces and the triangle (`shaders/view3d/found_points.slang`, which holds the same function that the old pass ran). Where one material shows at every pixel of a tile of 8 x 8, a run says so and nothing is listed. What is left goes on one list for each material, a word a point, which all tiles fill together, so its runs are full. The lists have two points a pixel of room between them, equal shares, since nobody knows beforehand whose material needs more; what one has too many goes into the pool, in runs of the tile that found them. Points of see-through fragments are 5 words each, and painted surfaces' are written as before, since the kernels that gather their light read them.

| ms a frame, means of 208 to 288 frames, 1080p with blur, palladion-l4: before / after | down_landscape | container_port | after_rain | saddle |
|---|---|---|---|---|
| `find materials` | 1.34 / 0.23 | 1.10 / 0.20 | 1.23 / 0.20 | 0.81 / 0.18 |
| `materials`, the authors' code | 1.03 / 0.52 | 1.01 / 0.62 | 0.96 / 0.60 | 1.86 / 1.76 |
| `engine.materials` + `engine.surfaces`, all views | 4.61 / 3.01 | 3.02 / 1.75 | 3.71 / 2.28 | 3.60 / 2.94 |
| the same, the first view alone | 3.80 / 2.27 | 2.41 / 1.28 | 2.93 / 1.57 | 3.12 / 2.44 |

What was weighed: 
- *The surfaces' pass hands on the corners' weights* (a trial whose kernel got weights, their changes and the side for nothing, so a bound): 0.00 to 0.08 ms less in `materials`, before anything is paid for writing them. Not built.
- *No points written*: nearly all of the gain. The author's kernel did not get slower for the code in front of it; it got faster in every film, by what it no longer reads.
- *One list for each material* against runs of each tile's own: about 0.1 ms in `container_port` and `after_rain`, whose tiles are the most mixed (28 and 44 of 100 runs were 30 and 55 % full), nothing in the other two.

**A package's kernel now knows the engine's records** (how a chunk, a place, a mesh and a step lie). So its name ends in a digest of that code, of `material_points.slang` and of what the engine pushes (`palladion/shaderc/kernels.h`), written by the build: an engine whose records differ refuses the package by name ("build it again") and never draws it wrong. That takes back the first sentence of M7, that a package's code holds nothing of the engine's 3D, and with it that an older package is drawn by a newer engine whatever changed there.

**The bits of a point.** Written points were rounded: normals to 14 bits a side, changes to halves. `heldPoint` rounds the found ones the same, so pictures are byte-equal to those before; it costs 0.02 ms at the most. A driver leaves out a pair of packHalf and unpackHalf that it sees undo one another, hence the word of zeros between them (`MaterialView.none`). And a kernel that went back from a pointer by an unsigned number drew right on lavapipe and wrong on NVIDIA: go forward, or by a signed one.

### M8: numbers on a grid (2026-12-24)

What it is and how it reads: `docs/doperpowers/specs/2026-12-24-sampled-field.md`. What was decided here:

- **The leaf's operands are the place, one number for each axis, and then the moment along the samples**, as a rule a read of the field's own `SampleTime`. So it is a pure function of its operands: binding times, what a formula reads and a reader's own time come from the read by themselves, and another moment can be read on purpose.
- **One rule for the value** (`cpp/eval/src/field_rule.h`), over plain numbers, numbers with tangents and series of ranges. `GridField::over` bounds the value and its slopes over a box, with the least and the greatest of blocks of 4 places kept for the last 16 samples.
- **In a surface's kernel** (not built; refused by name, a mesh does it today): `lower()` replaces the leaf by ordinary operations and one new one, *Fetch*, which reads word `at + (i + n0 (j + n1 k)) * stride` of the auxiliary data for whole numbers i, j, k and has no slope. Slopes, the tape, the CPU's model and both backends then follow from the operations that exist, and sizes, first places and steps are hoisted constants, so that fields of any size share a kernel. The kernel's graph names what it reads by content, as a table's does: a resource of its own that holds the `SampledField` with its references as hashes. The moment becomes two leaves of the step worked out in doubles, the sample before it, as a count from the first one brought, and the share of the way; the sample's number is folded into the last axis. A frame brings the samples between its steps' moments. First through the stream, as tables are (1 MB for 512 x 512 numbers, about 0.1 ms), then as residents.

### M9: painted surfaces, which answer the light with colours of their own (agreed with 3d-light, 2026-12-24)

Asked for by C5-cinematic-3d's painted bay and put first by the advisor: a shader that reads how much light arrives, lamp by lamp and with the shadows in it, and answers with a colour. The light's side: 3d-light's design page, "Light that a material turns into a colour of its own". On `c12/n6-tones`.

**What an author writes.** `IPaintedSurface { Params; reads; lamps; static Answer eval(Params, MaterialPoint, Arriving) }`, `lamps` being how many it names, 0 to 4. In Python `material=P.ShaderMaterial(file, type, lamps=[sun])`; and `P.PaintedMaterial` for who needs no shader: one colour from which shade, seam, light and hot light follow as in a drawing under a lamp, or two to eight chosen ones with their edges (names: C3-Manim-Advisor).

**The answer is a shown colour** (Palladion-advisor, agreed by 3d-light, 2026-12-24): `shown(colour)` is what the picture shows, in the engine's display-referred part `O` as a drawing's colours are, so all of sRGB comes out exactly, brighter than white blooms, and neither the look nor the exposure changes it. `asLight(amount)` is scene light instead, for a thing that is to glow. (An inverse of the three looks was written and tested first, `lightShownAs` in edc8278c39: film can show 73% of the sRGB cube. It fell away with this decision.)

**What it is told** (`Arriving`, beside the `MaterialPoint`):
- An `Amount` is a value and its slope, the change to the next pixel to the right and below.
- For each named lamp: `Amount arrives`, the shadow alone, 0 to 1; `Amount facing`, the cosine of the angle alone, **with its sign**, the normal turned to the eye; `light`, what a white matte surface square to the lamp sends; `toLamp`; `lit`, the two shares' product. A lamp that is off in a frame arrives with 0.
- `Amount together`, all lamps' light, 1 being what the strongest alone gives a surface square to it; `rest`, the coloured light of the lamps not named, and `unshaded`, the same with nothing between and square to each, whose colour no shadow changes; `Amount open`, `around`, the light from all round on a white surface; `highlight` of all lamps apart. All light in cd/m2, whatever the exposure, so a camera that opens moves no edge.
- Of the point: `pixel`, the metres a pixel covers along the way it covers most; `frame`, the metres that the picture's height covers at that distance, for a pattern that keeps its width in the picture, in a preview as in a 4K master; and `base`, the surface's own `color=`, so that one shader serves things of many colours. A surface whose material's text reads `base` keeps `color=` and `set_color` in Python.

**Helpers:** `step(Amount, edge, width)`, whose width is at least the slope's; `tones(...)`, which mixes five colours by their sRGB codes; `Material.lightOnly(float3)` for an `ISurfaceMaterial` that only shines (science-animation: a plain emitting surface keeps a grey veil from the default lamps).

**How it runs:**
- A kind of node beside `engine.materials`, `engine.materials.lit`, with `engine.lit3d.materials`' ports for the lamps' shares and the light from all round (and those of transparent surfaces and of materials, always empty, so that `lit_step`'s head serves all). Neither product reads the materials, so nothing goes in a circle. A frame without such a shader has today's node and pays nothing.
- The first pass (`find_materials.slang` built as `find_painted`) writes, after a point's words, what arrives there: 9 words, and 4 for each lamp. How much arrives is `arriving.slang`'s, 3d-light's, which fits each lamp's share to its neighbours', so that a step over it is clean; `painted_points.slang` puts the parts together. No package's code knows their products, so what is compiled into a package stays valid when these change. A point then has up to 47 words, and the pool's blocks are of 64 for this kind (256 points of one request over blocks of 32 would be past what a guarded pool may be asked for).
- What the author's code never looks at is not worked out: the build reads that off the compiled code (`BakedShader.reads` from bit 16 on).
- The record has two bits: this much light goes out and nothing else, or this much is shown. The three parts are floats in the words of the base, the metal and the normal, since the shared exponent's 9 bits show as steps in a dark channel beside a bright one. `engine.lit3d.materials` returns it as it is.
- The step whose lamps light a wide view is its last parameter, as `engine.lit3d.wide` has it. In a blurred frame it is asked once, at the shutter's middle, and its colour moves with the surface.
- Schema: `ShaderPoint.PaintedSurface`, `Shader.lamps` (the nodes, each a sun or a rectangle), `BakedShader.lamps`. A frame's call holds each lamp's number among the scene's (`Lamp.named`), which its scene's hash has too, where one is named.
- The checker tries it on `surface_point`s with every end of what may arrive.

**First test**, the bay's formula: `own` = max(N.L, 0) times the shadow, `ao`, `up` = max(N.z, 0), `rim` = (1 - N.V)^2.5 times the shadow, and noise fixed to the thing, `g = .085 n(P, 11 m) + .05 n(P, 4 m)` with m the metres a pixel covers. Wall: `s = .20 + .80 own + .10 up - .28 (1 - ao) + g`; hull: `s = .16 + .85 own + .60 rim + .22 up - .26 (1 - ao) + .10 noise + g`. Then c0, mixed to c1 to c4 by smoothstep(e - .035, e + .035, s) at e = .10, .36, .62, .93, in sRGB codes: wall 6a5c90 8f7cab c79db4 ffd9a6 ffeec4; hull 33203e 5c3448 8c4f42 d28444 ffc670; sail 8a74aa b793b8 e6b8a8 ffe2a6 fff6d8. The edge in motion, over a share found by few rays, is looked at before anything else.

**Seen first on an L4 (2026-12-25), 960 by 540 and in motion:** a town by a hill in the bay's colours, a cell cut open, a saddle with an arrow, a benzene ring, a machine, a figure, a house at night with a moon and a lamp, a landscape, a star. The edges of light and shadow are clean and stand still under a moving camera, and a flat picture's colours come out as written. What the first look changed: the grain was as wide as so many pixels, so a master would have had another texture than its preview, and it followed a solid's own unit, so a floor of 20 m had it 20 times as wide as a ball; the shade of one colour was flat, and now deepens where things close it in.

### After M9: what the painted bay asks for next (2026-12-25)

C5-cinematic-3d drew the bay in the engine with `P.ShaderMaterial` alone (`worktree-cinematic-3d`, notes/shot5-engine.md). By what it met there, in this order:
1. **A material with an opacity** (mine): `Material.withOpacity(share)` and the same on an `Answer`, a number beside the colour in the record, and a bit in `BakedShader.reads`, found by compiling, where the code can return less than 1, so that opaque materials cost nothing.
2. **A material on `P.Copies` that reads its row** (C5-3d-content, on this branch's head): `P.row("tone")` as the value of a Params field; each copy has a whole record of Params at a fixed stride, the call's own with the row's columns written over it, so the compiled code is the same and a stride of 0 is today's case. With it the values at each vertex (`kReadsColor`, `kReadsValue`).
3. Many soft copies in order of depth, and a mirror's picture for a material to read, are others' (Palladion-advisor, 3d-light).

### After M9: a shader that draws in space

The page is `docs/doperpowers/specs/2026-12-25-shader-in-space.md` (palladion-architecture-design; agreed with C12-densities, C4, C9, science-animation and the advisor). Taken up beside what it says: the number that differs by ray is inside `Ray` and read by the marching helper alone; `width`, `spread` and the lens' `opening` may be 0; the function is also compiled for processors, for the exact renderer; one evaluation at the shutter's middle unless `moments` says more; `detail` from the first step on; the form with several ends in the first step, for the pixels of a solid's edge; the author's words are C3's: `P.ShaderVolume(file, size=, unlit=, moments=, detail=, casts_shadows=)`, and later `P.ShaderSolid`.

**What a gas asks of its numbers** (science-animation's exploding star in motion, 2026-12-25; `notes/s1.md` of its work):
- 256 cells a side at 36 moments, all in 8 bits, heat and flow too, is 2.3 GB and in motion can't be told from 512 cells, **if a cell holds the mean of the light and not of the density**: the rule from one to the other is steep there. So a helper that halves a field can be given the author's rule and applies it first. Reading between places and moments keeps numbers first and light after.
- A body reads two fields, a fine one inside a coarse one with a soft change between them, and beyond them a formula. Two `Field3` in one Params are that; the first volume is tried with it.
- Moments are even in the film's time and not in the simulation's: with 12 of them the brightness swings by 15%, with 36 it is steady. The guide says to take them by the film's clock.
- **Moments first, flow second.** With 12 moments two people who knew nothing of it, shown both without names, found the star carried by its flow worse than the one mixed in place ("the web of threads crumbles into speckle and re-forms"): each place goes in a straight line at its own speed over the whole step, and where threads curl within one step neighbours part. The flow helps while a step is short against the time in which the gas turns. So: the build compares the step times the flow's change from cell to cell with 1 where the field is bright, and says so above it; and `Field3.at` is tried with two or three short ways in place of one, before more moments are stored.

### M10: what a shader draws in space (2026-12-25)

*What an author gets:* `P.ShaderVolume("space.slang", "Nebula", size=2, density=7)`, about fifteen lines of Slang that say what a line of sight meets, and an object that moves, turns, fades and is copied as any other, with solids, panes and cards before it, in it and behind it. The guide's "Something in space of your own".

- **The record is a `Density` of kind Shader** (`Density.shader`, `low`, `high`, `detail`), in place of the page's `ShaderBody`: a thing in space already had its place, fade, domain, order among other air, and its words. `moments` and `shades` are not in it yet.
- **The module `palladion.space`:** a `Ray` in the thing's own space with what a pixel covers, `Along` (light, and the share by colour that comes through), `March`. A march tells the engine of its steps as it goes (a variable of the module, which no author sees), so that what lies before a solid comes from the one walk. What is a formula is asked again for halves of the ray, where the most is that is seen, up to eight pieces: 15 askings, and 6 more where the ray has no end, to find where nearly all has been met.
- **Its product is C12-densities' form for a body** (`bodies.v1`, `shaders/package/palladion/body.slang`): light and cover at the end, and how they have grown at eight places on the way. Whatever stands in it, is seen through a pane or lies behind reads that, and the air's layers mix with it in order. So `At` and the form of several ends of the page weren't needed.
- The kernel is the author's own (`along_ray.v1`), one node for each thing and step of the shutter (`engine.space`), over the tiles of 8 by 8 that its box touches.
- A march begins at another place within its first step in each of a few pixels, the same in every frame: planes of the steps don't show, and nothing flickers.
- `noise(seed, place, width, octaves)` is new in `palladion.shader`, for all points: gradient noise whose octaves fade, and stop being worked out, where they are finer than a pixel or a step.
- **How near the record comes** (a model of a dense fire, 96 steps against 2000; a cut in its middle): cover off by .034 rms, and by .020 between neighbours whose steps begin elsewhere. It shows as a faint grain on a solid inside a bright flame. Fourteen places would make it .011 and .008.
- **Looked at** (960 by 540, an L4 and Mesa's processor driver): a puff of fire with a pole through it and a ball before it; one wall put through a gas by the engine and by the gas's own shader, equal but for that grain; the 3d orbital of hydrogen with axes through it; a planet's air; a flame behind a bar; northern light behind trees; mist without a size; three panes before, in and behind; a camera inside; one that passes behind a pole, blurred. They are my own. Then in scenes made by others for other things (an L4, 1280 by 720, and moving): incense in the church window's beams, the evening street, sparks between the gears behind the gearbox's glass, dust in the classroom, smoke before the diorama's mountain, an orbital in the ripple.
- **What it costs** (palladion-l4, quiet, 1920 by 1080, GPU time of `engine.space` alone in a frame without blur; the picture is full of it in all but the last two): a puff of 96 steps with three octaves of noise 21.4 ms, the same at `detail=.5` 5.4; a flame 13.8; mist before, in and behind three panes 25.8; an orbital worked out as a formula 5.6; mist everywhere, a formula without noise, 1.2. So it is the author's own steps that are paid for, 10 to 100 times what the engine adds round them, and `detail` is the first thing to reach for. A frame of eight steps paid for eight walks where something moved (panes 212 ms, orbital 47, mist 13): M11.
- **The review found** (all mended, with tests): a march whose result the author changed afterwards was drawn as it was before; a glow that covers nothing was placed at its far end when mist lay in the same tile; what is asked 21 times was priced as if once, unless it was short; a box of a million kilometres with the camera in it; Metal's refusal by name. And by drawing it before flat drawings: a card's fragments had no table to read a body from where nothing else let light through.

### M11: one walk for a blurred frame (2026-12-25, `c12/n6-one-walk`)

*What is wanted:* a cloud or a shader's gas costs a blurred frame what it costs a sharp one. Today each of the shutter's eight steps walks it anew. It holds for every body, clouds included (agreed with `C12-densities`, whose conditions are: `BodyWalk` stays the only thing a walk writes with; a cloud's form is the middle's, only its place moves; the error at silhouettes against a near solid is stated beside the time).

- **A step reads the walk of the middle.** Its view of a body and the walk's differ by a map: from (a line's place in the picture, distance) of the step, through the thing's own space at both moments, to the same of the walk. It is one 3 by 4 matrix in the homogeneous form, and the layer's `AirRow`, empty for a body today, has room for it.
- **By which distance a line's place is mapped:** where its light is. First by the body's middle, then once more by the distance at which the walk says that half of what is seen has been met. What the camera or the thing turns is then exact at every depth, and what goes sideways is exact there and off by the parallax of the rest. The distance up to which something is asked is mapped as a point of its own.
- **Slabs.** A map by one middle is wrong by the parallax of what lies before and behind it, and a camera that goes round a thing, or stands in it, has much of that. So where one map would miss, a step reads the walk by up to eight slabs, equally thick in 1/s (as parallax grows), each by its own middle's place, one after another: what a slab adds is what the walk says of its two ends, over what the slabs before it let through (`BodySeen`, `air.slang`). A slab costs a read of four texels and no walk. This took a scene of panes round a turning gas from 3.1 walks a frame to one, an orbital from 4.5.
- **How many walks:** one where nothing is misplaced within its slab by more than two fifths of the way that it goes in the picture and 3% of the picture's height, or by a pixel; else 2, 4 or 8, each for its share of the steps. Counted on the processor from the box's corners, and along nine lines of sight for a body that goes past the picture's edges, as shares of the picture's height, so that the graph knows it before the size is known. Clouds that go different ways within one body are found so too, and walked as often as they need.
- **Where one walk can't tell** (each found by the review or by looking, each has a test): the two views' lines cross at more than 14 degrees, as a walk knows what lies along its own line; the slabs' places lie farther apart than 1.5% of the height, as then a dense part before hides from the walk what a step sees beside it; the thing has no thickness at a step; an eye in it goes by more than a tenth of its size.
- **What is out of the picture in the middle and in it at the opening:** the walk sees a field wider by so much, with as many texels. Wider by a quarter at the most, and beyond that more walks.
- **Where:** `walk_of` (`air.cpp`) says which step's walk serves a step, for the graph's builder and the air; a `BodyArea` holds what the walk is, which tiles of the reading step ask it and the way from one to the other; `air.slang`'s `bodySeenFrom` maps.
- **What one walk is off by,** against the mean of eight frames with a walk each (`AirGpu.ABlurredCloudIsTheMeanOfItsInstants`, codes of 255, rms and most): a cloud that goes by a seventh of the picture .19 and 2.4; the camera turned by 7 degrees within the shutter .17 and 1.0; the camera past it .17 and 1.5; a dense one that turns by 9 degrees .13 and 3.2, with two walks; one dense part before another .27 and 7.3, with four; a bank wider than the picture .38 and 1.8, with four; a camera that flies into a cloud .35 and .9, with five.
- And between pictures with eight walks and with one, of scenes made for other things (480 by 270): a fire that flies behind a pole 66 dB apart, panes round a gas 67, the camera inside one 56, an orbital that the camera goes round 63, the church's incense 78, the dust of the classroom 66, sparks between gears 80, mist everywhere 60. None of them is seen. Fog in banks over the ground with a camera that goes 4 units a second is 43 to 44 apart: there it is the march's own grain that differs, and one walk has less of it.
- **The time** (palladion-l4, quiet, 1920 by 1080, a frame of eight steps, ms of the GPU for the whole frame; the picture is full of it in all but the orbital): panes round a turning gas 227.6 with eight walks, 101.4 with one place a walk, **46.2** with slabs; an orbital that the camera goes round 52.1, 30.2, **17.2**; a flame at rest, for comparison, 14.3. `engine.space` is then within a twentieth of a sharp frame's (27.4 ms against 25.9, 5.4 against 5.3). What is left of the difference is `engine.lit3d`, which reads the air at each of the eight steps.
- **Mist everywhere** took a walk a step whenever the camera went faster than about a unit a second, since at the picture's edges the first slab asks for what the walk didn't see. Within half the thing's size of an eye in it the walk's last texels go on to the edge now, and a thing without a size has its first slab from one of its units on.
- **Reading by slabs was the dearer half** (found 2026-12-26 by timing it; palladion-l4, quiet, 1920 by 1080, eight steps, a picture full of mist): a pixel at the far end reads eight slabs of four texels, each unpacked twice, about 4.8 ms a step against 1.2 for a walk of the step's own. So a formula's mist was dearer with one walk (40 ms) than with eight (24). Now a shutter of eight steps or more reads one texel a slab, another of the four in each step by a pattern that the steps spread evenly, and unpacks it once. In ms of the GPU for the frame, mean of 24:

  | | four texels | one |
  |---|---|---|
  | mist everywhere, a formula (1 to 8 walks, as the camera speeds up) | 38 | 21 |
  | banks of fog, marched, the camera goes sideways (1 walk) | 51 | 27 |
  | the same, the camera turns round (1 to 8 walks) | 81 | 64 |

  Against a walk for each step it is off by .26 rms where it was .13 (a dense cloud that turns, 320 by 180), .40 for .38 (one wider than the picture), at the most 12.3 codes for 7.3 beside the edge of one dense part before another; nothing of it shows as grain.
- **A march along a ray without an end** (mist everywhere with noise, before the sky) was refused by the checker as no number: a step of even length has none there. Its steps grow with the distance from the eye now, 1000 units far (`March`, `space.slang`).

### M12: light at a mark's own place (planned 2026-12-25, `c12/n6-light-at-place` on 3d-light's cut `c5/placed-light`)

*What is wanted* (`C5-cinematic-3d`'s painted film, shot 5; the form was settled with `3d-light` and `C5-3d-content`): a brush mark is told the light at its own middle, the same at every pixel of it. So no grain within a mark, none between frames, and a mark changes as a whole as the sun moves.

*What an author writes:* `struct Stroke : ILitAtPlace`, a painted surface with one more function, `static LightPlace place(Params p, PlacePoint at)`. `PlacePoint` has only what does not hang on who looks: `own`, `normal` (of the front, in the surface's own space), `uv`, `uv2`, `color`, `value`. `LightPlace { float3 own, normal; float clear; }` is in the surface's own space, `clear` in metres of the scene along the normal: what is nearer shades nothing. The engine turns the normal to the side that is seen. `eval` stays as it is; the amounts it is told are the place's, without a slope, and `open` and `around` the pixel's own.

- **One node, not three.** The first plan cut `engine.materials` in points, `engine.placed_light` and shading. Then the later two would need the sizes that the first had learned, which the graph gives to no other node. So the rays of `engine.placed_light` become passes inside `engine.materials` where a shader states a place, as `lit_step` and `id_step` are: find, *place*, *merge*, *rays*, gather, fitted, shade. `cpp/render/shadows` gives its passes as functions and keeps its node for its own tests. The node gets one more list of inputs, what casts shadows; empty in every other frame, which keeps its passes and its bytes.
- **place:** the authors' function, one kernel a shader, over the runs of its points. It writes what the author said, raw, in the room where `Arriving` will lie (7 words of at least 9).
- **merge:** the engine's. Its key is the look or the copy, the side that is seen, and what was said, held to a grid: `own` in steps of 2^-18 of its largest coordinate, the normal at 14 bits a side, `clear` without its last 6 bits. A table of slots, each taken by one point (compare and swap of the point's number); a point that finds a slot taken compares the two points' keys. Who took the slot makes the entry, from the key, so that whoever it was writes the same words. After 16 slots an entry is not merged: it costs its rays and changes nothing. A point keeps its slot's number, and the gathering looks up the entry's there.
- **Room:** capacity "places", at first a 64th of the pixels; a frame with more is drawn again.
- **The compiler:** a second kernel a type, `light_place.v1` in `BakedShader.codes`, so no field of the schema. The checker tries it where it tries `eval`: what it says is finite, its normal has a length, `clear` is 0 or more; it may read nothing that `PlacePoint` has not.
- **Settled when:** in a test a mark of many pixels in a soft shadow is one colour to the byte while a mark beside it is another; two runs are the same bytes; a copy's and a moving thing's marks go with them; a shader without a place draws the same bytes as before the change; the checker's three refusals name the author's line. Tried on scenes of others: the painted test film's bay, and two of the examples' surfaces in brush marks.

**As built** (2026-12-26, on `c5/placed-light`, M11 and the 52nd's joined head):

- **Nodes of lamps.** Lamps may have different things in their way (`view3d::share_nodes`, up to eight nodes of three lamps). The port `casts` holds each scene once, and two words of the node's shape say which of them is in the way of which node's lamps (`view3d::scene_of`). The shares of all nodes lie in one buffer, one behind the other.
- **`facing` of a named lamp is the place's**, a word that was free in `ArrivingLamp`'s record. Its direction is the place's too.
- **A second record** (`3d-light`): where a shadow goes past within the shutter, what arrives is told twice, at the lamp's least share and at its greatest, with how long it gives which. The wrapper asks the author's code once more there and mixes the two answers (`mixedAnswers`): a drawn edge of light and shade that sweeps over a surface is then the mean of two colours of the author's, and no third one that was never there. Everywhere else a word of zero is read and nothing more. A mark with a place of its own is told its mean.
- **Words by use:** a point has room for what its shader looks at of `Arriving` and for no more; the compiler tells (bits 16 to 22 of `reads`), and links the kernel that is shipped after it knows (`arrivingWords(told)`, `painted_surface.v3`). A mark with one lamp and a place of its own takes 9 words beside its point and not 14.
- **What a place of its own costs** (palladion-l4, quiet, 1920 by 1080, ms of `engine.materials.lit`, the same marks lit by their pixels and by their own place; the picture is full of marks): a ball, a post, a wall and a floor under one sun 3.2 and 6.8 for a sharp frame, 26 and 55 for one of eight steps; the church window 2.6 and 5.3, 21 and 43; the street under its row of area lamps 4.4 and 37, 36 and 300. So it is the rays that are paid for, by the lamps that reach a mark, and **each step of the shutter asks them anew**. A mark has one light, and it may be that of the frame's middle: asked once a frame a blurred one would cost about what the pixels' own light costs (26 + 4 for the ball, 36 + 33 for the street). That is the next thing to build here, after the 52nd.
- **The review found** (mended, with tests): copies that rest beside something that moves were looked up in a table which was not there; a mark that another see-through surface lies over was lit as if nothing stood in its way; a place for each pixel at 4K was more than the 4 million there could be, and the frame ended without a reason (16 million now, and past them it says so); a place that is no number in one coordinate alone.

### M16: a painted shutter (2026-12-26, `c12/n6-marks-once`)

**Where the memory goes.** Set `PALLADION_GRAPH_INSTANCE=1` for the frame loop to print each instance to standard error before admission, retries too. The reservation is per unit; each physical slot says which nodes use it, its size and whether it is kept. Don't sum several attempts. `pld-first-3d` now takes the package's frame rate and attaches its tables of rows.

On the painted bay (frames 48–50, 1920 by 1080, L4 with shadows, one frame at a time) the eight-step frame was refused at 19,123,788,800 bytes. Of 15.72 GB scratch in the largest unit, the shader workspaces alone were 8 × 1,099 MB for see-through, 8 × 388 MB for opaque. The fragments and their finished answers were 8 × (132 + 132) MB, about 8.24 million fragments per view. The copies took 306 MB once and the row tables and their scratch 215 MB once. The final list in the view's lighting already shared its 137 MB of nodes across all eight steps.

- **The counts live longer than what they count.** The graph identifies guarded bump pools by slot and offset throughout the recording. It also isolates Vulkan slots that are sources of a transfer (#343). So two headers and a report copied at the end held the whole workspace apart. `Reported` has those and the count words now. `Work` is lifetime-local: initialized afresh, read only where this view wrote, and never a bump header or a copy source. Same-sized workspaces share across the steps in a unit, including on a retry where the graph grants that reuse. On the bay at 480 by 270 on lavapipe, cold scratch went from 2.86 GB to 864 MB with that split alone. A raster having no copied draws wearing a shader now takes no copy-look storage at all.

- **One mark, one light in the step-by-step renderer.** A step owns the answers to marks first seen in it. Its `earlier` port keeps the preceding tables of the same raster alive, not their points. These are two new components after the old ones in `materials.v2` and `materials.through.v2`, leaving the 16-byte entries and looks and their numbering alone. A winning point hashes the held place in the object's space (the compact copy number is stable even when point pool offsets differ). It compares the actual inputs to the rays, including whose surface and the normal, before using an earlier answer. A match names that step and its index directly; on a miss it goes to this step's own rays. The hash table is sized by *all* marks, the indirect dispatch by *new* marks. The bounded-probe fallback may trace the same rays, never change their values.

- The marks' geometry, lamps and scene for shadows agree at step `steps/2`. A copy comes from that step's matrix; for a child that the row shows only sometimes, from the nearest step at which that child exists. The position and UV of each sample, the view-dependent highlights and the pixel's own openness and light from all round still belong to the view. A wide pair with whole-shutter shadow integration keeps it. Above 128 views, outside the seven-bit reference to an earlier table, each view traces its own rays.

- **For soft copies** the raster can instead ask once per frame, on a texel grid per copy that it sizes: `engine.materials.tiles` takes `crowd_tiles.v1` and row products, and returns `tile_answers.v1`, a buffer of the authors' `uint4 Answer::packed` including opacity in `CrowdTile::first` order. This is a different point finder for the same place, merge, shadow, gather and shader passes. The mesh's corner and two sides give the local point and affine UV sets. The tile gives the world point. For a light place off the plane one needs all three axes: the middle of a row's two transforms uses the same turn as the crowd's, with the model above and the placement below it. Flat painted parallelograms only, without per-vertex colour or value. The crowd decides what moves little enough, how many texels to give each copy and how the picture is filtered. Ordinary non-planar or unchosen see-through fragments still belong to individual views.

- **The footprint of a tile texel** follows its two sides. In a flat tile, the three words that usually hold changes of the normal hold the two world vectors instead. One of the four free bits in the plane normal says so. The wrapper takes the vectors back to the copy's own coordinates too and reports zero change in normal. `painted_surface.<digest>` comes from `shaderc::painted_kernel()` on both sides: `cpp/shaderc/embed.py` takes the written-point module, shader interface, tables, and wrapper. A package with another layout is refused and must be built again.

**As measured** (quiet L4, PLD_RAYS=1; 1920 × 1080, `pld-first-3d`, lit, ms of `engine.materials.lit`, means of frames 10–21, each row both ways within one measurement lock). Before → after (packages rebuilt for the new kernel name); the control in the last two columns uses the same paint with the pixel's own lamp, no mark table.

| sample | own places, sharp | own places, eight steps | control, sharp | control, eight steps |
|---|---:|---:|---:|---:|
| ball | 6.70 → 6.65 | 54.47 → 52.46 | 3.17 → 3.17 | 25.48 → 25.46 |
| street | 37.09 → 10.18 | 296.63 → 60.33 | 4.42 → 4.49 | 36.20 → 36.82 |
| church | 5.27 → 5.23 | 42.69 → 41.59 | 2.55 → 2.55 | 20.62 → 20.59 |

The controls’ whole frames were within 0.1 ms in every pair. Their 12-frame RGBA digests also agreed byte for byte, as did every sharp picture with marks. The street was 127 ms at eight steps before asking only the lamps the shader can see. It names one of eight. Unless the compiler reports reading an aggregate that takes the other lamps' shadows (`together`, `rest`, `highlight` or `shine`), each place skips their rays. A short list of places under partial shade dispatches as many workgroups as it has, not a row of 1,024.

**What did not get near the first estimate, and why.** On a separate run with a timestamp around each pass, a step saw about 3,050 marks on the ball and 2,130 in the church. After the first step only 2–8 and 1–7 were new. But the first step's rays took only 0.37 and 0.23 ms. The author's search of 27 cells for the nearest mark still took 1.58 and 1.25 ms *per step*, and merging points another 0.99 and 0.80. The earlier estimate counted these costs as rays. This now needs fewer visits to the author's code in the first place: use one view for what rests across the shutter, as the flat copies' tile does. In the street about 21–26 thousand marks out of 108 thousand were new at each step, and rays really were the dear part.

**Bay (before the lamp pruning, one named lamp).** The eight-step frame fits: largest unit 4.99 GB scratch + 2.14 GB textures + 413 MB stream + 8 MB readback. The two workspaces each occur once, 1,102 and 257 MB. The old see-through path still costs 205 ms of a 376 ms frame, against 23.5 of 42.6 sharp. These are not timings of the new crowd raster. Most of what is left for the bay is to ask for each stroke's tile once and sample it across the shutter, not to reduce the size of a through entry.

**Checked.** The motion tests include moving copies against individual draws; a lamp turning across a hard colour threshold (a mark is one colour, not the mean of two); a card sweeping over resting marks, hiding and revealing them; cuts and repeats. In the last, the fast card's own blurred edge shows the eight samples at this scale; the marks underneath keep their own boundaries. The tile tests use two draws, a reordered list, texels of a mark under a soft panel shadow and in full light, and a turned card with row values and opacity. They also check the colour of a polished row’s reflection, a mark just outside a lamp’s cone, a row of zero thickness and a near half turn. A spinning plane keeps the normal of its own space: the finder saves it for the author’s `place` in the room where that answer will go, before rounding the normal in the world’s axes. With a counter at insertion, twelve spinning copies asked for twelve lights across the eight views; in the next frame eleven were there at first and one more entered in the third view.

### M13: a material's edges without steps (planned 2026-12-26, for the 53rd)

*What is wanted* (`C9-reference-hardening`, from the exact picture of a board with rings): an author writes a hard edge in a material, `step`, `frac`, a drawn line, and the picture shows it as it would be seen: smooth along the edge, and still when the camera moves. Today a surface's shader is asked once a pixel. Single pixels are then off by up to 155 codes and such edges crawl, which nobody sees in the stills by which an author judges. `at.pixel` softens an edge by hand; most won't know it. So this is the default for every material and painted surface, and once a pixel is the option, which says what it gives up.

- **Where:** after the answers of a view are there, a pass compares each with its neighbours on the same surface that wear the same look. It lists those where the answer *bends*: left + right - 2 here, over both axes, by more than a few codes in colour, light, roughness or normal. An even slope lists nothing, an edge and what is finer than the pixels do. What only one of a pixel's neighbours could tell (the end of a surface) counts too.
- **What is asked again:** those alone, at up to 16 places that lie the same in every pixel, within what the surface covers of it, each with a footprint so much smaller; as further points of the same material, through the same kernels, so the author's code is compiled once and any shader works.
- **What becomes of the answers:** a painted surface's is their mean, in the colour that is shown, which is the exact pixel. A lit one's are split in two groups, those that lie nearest to each other in brightness, and where the two differ enough to show, **they become two surfaces of the pixel, each with its group's mean and its share of the pixel** (settled with `C4`, whose list for the look's order takes them as it takes a silhouette: a pixel is a few pieces, each with an area and one light, whatever divides it). Else their one mean is the answer. The spread of a group's normals and of its roughness widens its highlight, or a fine bump would glitter where it was averaged away.
- **A light place** (`ILitAtPlace`) is stated anew by each further point: the marks on either side of a border each keep their one light.
- **Budget:** the list has a room learned from frame to frame as the points have. A shader's price counts the most that can be asked, and the first refusal by price is of the further places, never of the surface.
- **Settled when:** `C11`'s viewer model gives 9.75 or more at the worst place of the frame, against the exact frames, for the board on a still and over 48 frames of a slow camera move, with a line .3 of a pixel wide in the same scene (`C9`; 4 codes rms on the still's board is the first aim); a smooth material lists under a hundredth of its pixels; two runs and any split of the picture give the same bytes. Tried on materials that others wrote: the painted test film's marks, the arches' stone, the snow, a brick wall seen from far.
- **What no neighbour meets:** a line much thinner than a pixel can lie between all their middles, and one that comes and goes as the camera moves is the worst there is. So a type whose code has a hard step in it (the compiler knows: a comparison, `floor`, `frac`, that hangs on the point) is asked a second time everywhere, at a place that differs from pixel to pixel by a pattern of 4 by 4, which only tells whether to list; and what is listed lists its neighbours. Along a line .3 of a pixel wide one pixel in three then meets it, and the rest are their neighbours. That doubles the price of such a shader where nothing bends: to be measured, and the pattern thinned if it is dear.
- **Why two pieces and not one mean** (worked out for this page over 20,000 pixels a row, with a film's curve, in codes of 255 against the mean of 16 looks, rms and most; the board at 8 pixels a cell, then a line .3 of a pixel wide that glows):

  | | asked once | the materials' mean, one light | two pieces with their shares |
  |---|---|---|---|
  | the board, nothing glows | 34.4, 168 | 3.9, 14 | 0.0, 0 |
  | its rings glow, 3 times white | 36.2, 196 | 6.9, 31 | 1.4, 9 |
  | 12 times white | 42.2, 212 | 15.1, 70 | 2.4, 16 |
  | the same at 3 pixels a cell, 3 times white | 61.1, 206 | 16.2, 52 | 4.1, 13 |
  | the line, 3 times white | 40.0, 154 | 31.0, 90 | 0.0, 0 |

  So where something glows a mean of materials is hardly better than nothing, and two pieces are enough. Open: a pixel with a silhouette and a material's edge in it (three pieces), with whoever weighs a pixel's pieces by their areas.
- **What it opens:** pictures, lettering and maps as materials, at any distance, by code that knows nothing of pixels.

## A table along a surface

`expr.sampled(table, x)` in a `ParametricSurface`'s position, with `x` depending on `u` or `v`, is worked out on the GPU by both evaluators (`cpp/render/expr`, `columns.h`). What was decided:

- **The kernel's resource names its tables by hash** (`ExprGraph.tables`, schema 46). A frame's key has the kernel's hash and so what the tables hold, and no number that counts within one package.
- **A table is data, as a constant is.** What it holds, how long it is, its domain and the component read are words of the auxiliary block, so surfaces that differ only in these share one compiled kernel. The samples of a node's tables lie once in its stream, behind the tapes or constants, whoever reads them.
- **The place is the operation table's rule in f32, the lighting is not.** That rule's derivative has a step at every sample, and a vase turned from 14 samples would be lit as 14 bands. The GPU's tangent mixes the slopes at the two samples, each the mean of the segments beside it. A table that means its corners says so (`SampledTable(..., corners=True)`), and each segment then has its own slope. At a table's two ends the slope is the end segment's from inside, so a surface that ends with its table is lit there as beside it.
- **The f32 bound of the operation table now covers it**, so S5's comparison judges a table as it does every other operation.

What it costs, as GPU time of the evaluate pass for 2^20 points, one step (`pld-expr-bench --only table`; the L4 is palladion-l4-spot2, quiet, its clocks asked for but not held; the M2 Pro is the mini, load 7):

| The sheet's height | L4, compiled / interpreted | M2 Pro, compiled / interpreted |
|---|---|---|
| A sine | 0.073 / 0.147 ms | 0.17 / 1.17 ms |
| The sine from a table of 400 samples | 0.072 / 0.130 ms | 0.18 / 0.93 ms |
| From one of 100,000 | 0.088 / 0.152 ms | 0.19 / 0.95 ms |
| Three sines | 0.072 / 0.300 ms | 0.19 / 2.09 ms |
| Three reads of the 400 / of the 100,000, compiled | 0.071 / 0.122 ms | 0.23 / 0.70 ms |

Beside that the samples are copied into the frame's stream whenever the node is worked out again: 4 bytes a sample.

Each milestone is a landing. `C2`, `C4` and `C5` add their points from M1 on; what they need drawn waits for M3.

## Decided here

| Question | Decision | Why |
|---|---|---|
| A set of values over 80 bytes, or an animated one (left open in `N6`) | Authors have no limit. The builder pushes what fits, and otherwise the wrapper reads the values from the frame's own memory. Timed: at most 2 us a 1080p frame dearer | Both keep the author's type the same, so the author's rule can be fixed now and the mechanism later |
| Compile by running `slangc` | A process that stays, on the same pinned library | 0.1 s against 0.43 s for each run |
| Identity, reach and repeat as expressions carried on the shader (4.11) | Reach is a property, identity is `Visible`; the repeat's count alone needs an expression of its own | They read the shader's values, which are properties already: evaluation, intervals, cycles and keys are then the ones that exist |
| The CPU run by Slang's CPU target (4.11, part 3) | The engine interprets the SPIR-V that ships | M2, "How it is built" |
| The probe on a small target under a watchdog before a package's first full frame (4.11, part 4) | No shader that could hang is built; the probe measures, after the first picture | Rule 1 |
| `Texel` conforms to the engine's rounding interface | The wrapper requires it, the published interface does not | Rounding is the engine's; an author should not meet it |

## Changes asked of the composite

Accepted by `C12`'s writer on 2026-12-23 (palladion-e4 writes them in):

1. 4.11, the checker's part 3: at the frame points it refuses NaN, infinity and an alpha outside 0 to 1, and no colour. The working space is about to be unbounded (`C4`, for root `I4`), and "outside 0 to 1" would refuse correct effects.
2. 4.11 and `NX6`, property 2: the 80-byte cap and "handles last" become properties of the block the builder writes, not of `Params`.
3. 4.12, "The key": "the hash of its source" becomes the hash of its source closure and the type's name.
4. 4.11, the checker's part 2: a handle must come from `Params`.
5. Stage 2 of the table of insertion points: fixed, by `ISurfaceMaterial`.
6. 4.11's "two compiled forms of a pointwise extension" and `N6`'s acceptance line "Specialised form": a 2D paint has its separate form alone, so the specialised one is the frame effect's (M4) and no longer `N5`'s to show.

Asked after the buildability read, and accepted the same day:

7. `NX6`'s table of signatures: the frame effect and the frame filter receive a `FramePoint` in place of `float2 pos`.
8. `NX6`, property 4: identity and reach are the `Shader` node's, and the node's hash takes them there and not through the kernel's resource.
9. `NX6`, property 5: "nothing chooses between the two at run time but the match", and 4.11's "uses the specialised blob when it matches the engine build", as rule 4 has it. Also, a pass whose values are read through an address is not flagged `kPassNoAddress` and declares that read; the scan alone then shows `B6` for it.
10. `B19`, for package kernels: the seed as rule 2 has it, in place of the first bytes of the node's hash.
11. The render key takes `Baked.generator` (rule 2).
12. `B14` and 4.11, "renders the same pixels, slower": for a material, true from its second form on (rule 5).

Told to `C12`'s writer on 2026-12-23, with M3:

13. 4.11, the checker's part 4: a loop that may not end is an error at the build and no warning; the probe is for cost and comparison and no picture waits for it (rule 1).

Told to `C12`'s writer on 2026-12-24, with M5:

14. 4.11, "`k` is an `ExprIR` expression … evaluated by the daemon": it is the author's own function in Slang, which the engine interprets. The count and the kernel have to agree, so they belong in one file.
15. 4.11, "one of its texture fields is bound to the previous pass": it is an argument of `eval`, so a binding outside a repeated kernel cannot be written.
16. 4.11, "a stated maximum": the engine's, one for all.
17. 4.11, "a kernel may declare that it is done": put off. Nobody has a shader that ends early. It would be one more interface, and worth what an indirect dispatch saves of the passes after the last that changed anything.

## Open

- **`ExprOp.Column` with a row in a surface's formula**, refused by name. A script's `rows[...]` already writes constants and formulas of a table into a surface (`python/palladion/rows.py`), so what is missing is samples (a simulation) by a row that is an expression, and speed for sums over many rows. The way, worked out and set aside for M7: `engine.rows`' product without places as an input of `engine.expr_surface`, read through the kernel's unused `uv` address; `RowPlan` and `Layout::kept` keep their shape for it (C5-3d-content).
- **A pattern that grows is made from its first step in every frame.** `examples/growth` takes up to 3600 passes for a frame that differs from the one before by 15. Starting from the frame before is a baked recurrence (4.12), which is Phase 2's, as a frame would then depend on another.
- **A build made ahead runs to its end** though its text has been replaced, before the author's in the compiler's queue where that is full. It takes heavy shaders in many scenes, saved twice within a second. The cure is a second, later queue in `pld-shaderc`.
- **Several of the author's passes in one dispatch.** Thousands of small passes are bound by the wait between them, 12 us each, on every GPU. A group of threads that loads a tile with a border into its shared memory and runs n of the author's steps on it waits once for n of them; for steps that read only the next texels, as a grown pattern's do, that could be several times faster. The author's text need not change: `Picture` and `Texels` would read the tile, and a stated or found reach gives the border. Worth it when a film uses such a pattern large or often.
- `examples/print` is not in `examples/SUPPORTED`: that list is also what today's 2D function (`engine.overlay2d`) is compared over, and it draws no gradient. It goes in when that function goes.
- **A texture's staging refused three times ends the job** (`cpp/render/loop/src/residents.cpp`, load), though the device might have room later. Before textures no device we draw on came there. It takes memory pressure from another job at the very moment, and the job says why, so it is left.
- A paint's place in its shape's undeformed space, beside the place on the shape: cinematic-2d asks for it for every paint. Additive to `PaintPoint`, once a deformed shape keeps it.
- One store of kept pictures for a paint's picture, a layer that only moves and a layer filter's input: with render-research and light-transport when they come to it.
- How a texture is named, stored and reached: C5-3d-content's proposal. `Tex2D` and `Sampler` stay the author's words.
- **What finding a material's points still costs**, after "The points are found once" (M7): 0.10 to 0.15 ms of `find materials` in a view that is full of them, and 0.03 in each of a blurred frame's other two views, which mostly show none (`c12/one-view` takes those away in most tiles). Listing the tiles in `engine.surfaces`' own kernel would save at most that and would tie the surfaces to the package's shaders; not built.
- **An author's own air** (C4-frame-output, C12-densities, C5-cinematic-3d; agreed 2026-12-24): one more `ShaderPoint`, a function `Range air(Ray ray, float from, float to)` that says how much light a range of a ray adds and how much it lets through, called in C12-densities' kernel for the tiles that hold it. Two ranges in turn are the whole one; no state, no screen position, nothing outside its bound; an optional form answers up to four ends in one walk. C12-densities builds it after its clouds; N6 gives the point, the module and the build step. First test: the Earth's air, 45 lines (`src/shot4_engine.py`).
- **What science-animation's first author missed** (2026-12-24, `~/.local/share/palladion-science-animation/engine/s2/report.md`): the scene's camera inside a shader; a field's `mean(from, to)`, for a page of measured data; motion blur of what a shader draws, or a word in the guide that it has none; a clear message where a shader is given as a colour.
- **A package's kernels and the layer's check of pushed pointers** (N3, with the 51st): `shaders/gpu/palladion/gpu/push.slang` defines `[MayBeNull]`; the prelude imports it and does not declare its own, and `ShaderEntry::pointers` is filled where the module is made.
- **A material on what lets light through**, so that a surface that wears one can come by `FadeIn`: a materials node for the classes of `engine.surfaces.front`. Then the light's kernels with a material only in the tiles that show one.
- **What paths of light ask of a material** (C12-film-light, 2026-12-24). The record and the point carry them as they are: `eval` gives no light, and the footprint may be a bounced ray's cone. To add when something draws it, each without a change to an author's text, and a package is built again by every version in any case: `transmitting(share, ior, thin)` by glTF's names, in a fifth word that a flag announces, with what a solid takes along the way as a constant of the material; and two facts that the build reads off the compiled code and does not ask of the author, that a material reads `toEye` (else what it sends back can be kept) and that it emits (its triangles are lamps). Its opacity stays a texture with a threshold ("Holes are no function"): a shadow ray, the raster and a path sample that alike.
