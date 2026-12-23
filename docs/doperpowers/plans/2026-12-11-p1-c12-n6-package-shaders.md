# C12.N6 — Package Shaders: execution plan (2026-12-23)

> **Cites:** `docs/doperpowers/specs/2026-12-11-below-package-design.md`, child `N6`, with 4.11, 4.12, 4.13's material paragraph, `B6`, `B14`, `B15`, `B19`, `NX6`, `NX9`, on `main` at f00641524. That text is the design and the acceptance; this file is its execution. Its writer is session `C12-package-shaders`. A change to a binding sentence goes to `C12`'s writer (palladion-e4) first; those asked for here are in "Changes asked of the composite".

## Purpose

An agent writes about twenty lines of Slang where the engine's own paints, materials and effects stop, and sees them in its next preview. The shader runs at the engine's speed, looks the same on Vulkan and Metal, names the author's own line when it is wrong, and cannot stall the engine.

Two things decide whether that is true for an author. **The rules they must know are few**: whatever only the engine cares about (byte layouts, block sizes, output forms, which form runs) is generated or chosen by the engine and never refused. **The loop is short**: an edited shader is on screen within the preview's own budget (0.1 s, `docs/doperpowers/specs/2026-12-22-edit-preview-design.md`), so compiling happens in a process that stays, and everything a picture does not wait for happens after it.

## Progress

- [x] (2026-12-23) The 2D paint's signature agreed with the sessions of `C2` and `N5`, and published.
- [x] (2026-12-23) The material's signature agreed with 3d-light, C5-3d-content and gpu-driven-rendering.
- [x] (2026-12-23) `shaders/package/palladion/shader.slang` with the data texel, frame effect, frame filter and surface material, compiled for both targets in compute, the material in a fragment stage too; tests in `tools/shaders/tests/test_shader_module.py`. The engine's wrappers stay in `shaders/graph/palladion/graph/package.slang`, which exports the module on, so `N3`'s kernels are unchanged.
- [ ] This plan read by `C12`'s writer, and once for buildability.
- [ ] M1 rest: schema 45.
- [ ] M2 to M6.

## Measured so far

| What | Number | Where |
|---|---|---|
| The test material of `test_shader_module.py`, edited, in a process that keeps the compiler loaded: front end / SPIR-V / Metal | 55 / 49 / 39 ms, medians of 23 | palladion-eng1, one-minute load 10 of 16 cores |
| The same by running `slangc` once for each target | 0.43 s and 0.41 s | same |
| A global session, once in a process | 163 ms | same |

So one target takes about 0.1 s warm on that machine and both by `slangc` 0.84 s. This is a heavy example (a normal map, three generated blocks); a plain effect and the author's Mac are not timed yet.

## The author's side

`import palladion.shader;`, a type that implements one interface, and a `Params` struct. Nothing else is asked:

- **`Params` has no layout rule and no size limit.** Fields stand in any order: `float3`, `bool`, matrices and handles as is natural. The builder reflects the struct and writes the code that fills it from plain words and handles, so one block has one layout on both targets. Without this the obvious struct is refused: a `float3` in a pushed block takes 12 bytes in SPIR-V and 16 in Metal, and Metal's reflection misplaces what follows a handle. The test's `UNPACK` is that generated code by hand.
- **Values come from the scene** and are animated as every other property is, so a value enters the frame key. **No interface passes the time**: a key covers source, values and textures only (root `I2`), and two frames that differed in time alone would share one.
- **Two marks on a field say what its type cannot.** `[Color]`: the author gives an sRGB-encoded colour as everywhere in the SDK, clips mix it so, and the engine converts it once to what the point works in; without the mark a material would get a washed-out colour and nobody would be told. `[Range(low, high)]`: the scene's values are held to it, and the checker's CPU run samples it; a field without one is tried at the values the scene gives it.
- **A mistake is a message with a place**: in the Slang file for what the compiler or checker finds, in the Python script for a field that is missing, unknown or of the wrong type.

The names Python authors write (`P.Shader(...)` and where it is accepted) are settled with C3-Manim-Advisor before M2 lands.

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
- **A stylised look of the light itself** (toon steps) is another point with another name, which a path tracer cannot serve. Not in this child.

## The resource kind (schema 45)

The number and this form are agreed with palladion-architecture-design, whose the first and third points are.

- **A shader is a node that defines and paints nothing, as a gradient is**: `Shader { point; source; type_name; textures; identity; reach; repeat }`. Its uses name it: the composition's ordered frame effects and filters (`Composition`, id 14) now, a paint, a material or a look as each point is added. `point` is an enum that grows, and a reader refuses one it does not know by name.
- **Each value is a child node, `ShaderValue { field; element }`, with one property of four components**, as a gradient's stop is. Clips reach a (node, property) pair and nothing inside a kind's table, so tweens, springs, `from_current()` and rates work on a shader's values with nothing added. `element` is a matrix's column or an array's entry; a long table is a data texel's job. A tween on an integer field rounds to nearest, and on a `bool` acts as on `Visible`. `identity`, `reach` and `repeat` read a field by the `Read` that exists.
- **Textures are a list on the `Shader`**, since no clip moves them: a field with an image resource, or with another `Shader` node that is a data texel.
- **A data texel's format and extent are on its own node**: one node, one product, one key.
- **`source` is a resource holding every file the shader is made of**: the author's, what those import, the published module as it was, and the compiler's version. Its hash and `type_name` are what the frame key takes. The published module has to be in it: its functions decide pixels, so a package built against another version of it must not share a key. The same goes for one file that holds two types.
- **`Baked.shaders`** holds what the build adds for each distinct (source, type): the reflected fields with their names, types, marks and places, what a material or paint reads, and the code: one resource for each (target, form, output rounding), and with a specialised one the engine build it was compiled against. Code never enters a frame key.
- The builder writes the text of a kernel; the daemon never composes one.

## Binding rules of this child

1. **No frame waits for a package's shaders and none is disturbed by them.** Loading goes by the one route `N3` left (a registry over the base snapshot, `add_implementation`, `freeze`, then warming), on an Owner thread. A shader that hangs or fails ends its own job with a message.
2. **The key is never silently wrong.** Everything that can change a package kernel's output is in its node's hash: source as above, values, bound textures, seed. The scan refuses code that could read more: any pointer, binding, group memory or input it was not given, and a texture handle that did not come from `Params`.
3. **The scan reads code that holds only the author's.** Where the engine's wrapper loads values through an address, the scanned build is one whose values are pushed; block size is no limit to a module that is never run.
4. **Two forms, one picture.** A frame effect has a separate form that runs on any engine build and a specialised one inside the engine's pass, contraction off in both. **Which one runs is the engine's choice by time measured on that machine** and enters no key. A specialised form shares its registers with the engine's pass, and on NVIDIA a kernel that spills runs several times slower, so fusing is not assumed to win.
5. **A material has two forms for the same reason** (3d-light): one compiled against the engine's own layouts, for the build it was made with, and one that reads points the engine has written in a published packed layout, for any other. Until the second exists, a package from another engine build is refused by name, with the command that rebuilds it.
6. **Surfaces of one code are shaded by one dispatch, whatever their values** (palladion-architecture-design). Many objects with one shader and different values is the ordinary case (a forest whose leaves differ in tint), so a material's kernel fetches its values by surface and never has them pushed.
7. **Nothing an author cannot see is left for them to choose.** A limit that remains (a texture's size, a repeat's maximum) is refused with the number and the line.

## Milestones

**M1. The interface.** The module, this plan, schema 45. *Done when* the waiting sessions can write against it and a package can hold a shader.

**M2. The compiler and the checker's parts without a GPU.** A compiler process (libslang, the pinned version) that the build job starts, keeps and restarts. It reflects `Params`, writes the unpacking and the wrapper, emits both targets through the shader tool's own rules, and runs parts 1, 2, 3's CPU run and 5's declared reach. *Done when* the acceptance's package builds, each of those faults is refused at the author's line, and a killed or hung compiler costs one failed build and never the daemon.
- For a preview, one target's code is made first and the picture drawn; the other target and the CPU run follow, and a package is written only after them.
- The CPU run uses Slang's CPU target, which the module's tests already use. Where a machine lacks what that needs, the check fails by name and is not skipped.

**M3. Loading and drawing.** The three published points on both backends from a package opened by the daemon; parts 3 (against the GPU) and 4 (the probe on a small target) before its first full frame, remembered by code, driver and device. *Done when* the acceptance's "same pictures" holds and other jobs' frame times do not move while a package opens.

**M4. Specialised forms.** The frame effect inside the encode, the choice of rule 4, and its record. *Done when* both forms give the same bytes on every device class, and the chosen one is the faster of the two on the L4 and the mini for a light effect and for one that needs many registers.

**M5. The repeated kernel**, as the composite states it.

**M6. The loop.** From saving the Slang file to the picture, timed whole on the MacBook and on a Linux host, with what it is made of. *Target:* 0.1 s for a frame effect at the preview's size. Pipeline creation by the driver is not timed yet and may turn out to be the largest part.

Each milestone is a landing. `C2`, `C4` and `C5` add their points from M1 on; what they need drawn waits for M3.

## Decided here

| Question | Decision | Why |
|---|---|---|
| A set of values over 80 bytes, or an animated one (left open in `N6`) | Authors have no limit. The builder pushes what fits, and otherwise the wrapper reads the values from the frame's own memory. M3 times that against a pushed block before it is the only way; a texture packed by the builder is what replaces it if it loses | Both keep the author's type the same, so the author's rule can be fixed now and the mechanism later |
| Compile by running `slangc` | A process that stays, on the same pinned library | 0.1 s against 0.43 s for each run |
| `Texel` conforms to the engine's rounding interface | The wrapper requires it, the published interface does not | Rounding is the engine's; an author should not meet it |

## Changes asked of the composite

1. 4.11, the checker's part 3: at the frame points it refuses NaN, infinity and an alpha outside 0 to 1, and no colour. The working space is about to be unbounded (`C4`, for root `I4`), and "outside 0 to 1" would refuse correct effects.
2. 4.11 and `NX6`, property 2: the 80-byte cap and "handles last" become properties of the block the builder writes, not of `Params`.
3. 4.12, "The key": "the hash of its source" becomes the hash of its source closure and the type's name.
4. 4.11, the checker's part 2: a handle must come from `Params`.
5. Stage 2 of the table of insertion points: fixed, by `ISurfaceMaterial`.
6. 4.11's "two compiled forms of a pointwise extension" and `N6`'s acceptance line "Specialised form": a 2D paint has its separate form alone, so the specialised one is the frame effect's (M4) and no longer `N5`'s to show.

## Open

- How a texture is named, stored and reached: C5-3d-content's proposal. `Tex2D` and `Sampler` stay the author's words.
