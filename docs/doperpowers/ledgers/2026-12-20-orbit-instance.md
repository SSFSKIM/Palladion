# One instanced command for all retained grid rows

**Keep the unmodified-shader 4K comparison first.** If triangle
submission or recording matters, use this private second comparison:
Strips' original index stream with Rows' command count. No compacted
indices, indirect list, grid reconstruction or scene upload. This is
a structural work bound and test fixture, **not** a successful
compile, native comparison or measured gain.

For one accepted 3840×2160 U8 frame 51, mesh-only, no retry:

| Build VS / submission | Calls incl. opaque | Mesh triangles | Vertex pulls |
|---|---:|---:|---:|
| Stock or row-aware Full / Scissor | 104 | 7,947,552 | 23,842,656 |
| Stock or row-aware Rows | 40 | 3,228,160 | 9,684,480 |
| Stock or row-aware Strips | 2,080 | 1,655,296 | 4,965,888 |
| Row-aware Stack | 40 | 1,655,296 | 4,965,888 |
| Row-aware FirstOnly (deliberately wrong) | 40 | 1,133,056 | 3,399,168 |

## Why an instance is sufficient

The [original subset proof](2026-12-20-orbit4.md) leaves a rectangular
submatrix of **stored index words**, not a new mesh. In the transparent
build vertex entry only, read `indices[vid + 3072u * row]`, where
`row : SV_VulkanInstanceID`. Keep the existing `gScene.draw` as
the draw index: an instance here is **not** an entity. Raw instance ID
is already the semantic used by the source being rebound
(`60a36a37b:shaders/tier1/tier1_geometry.slang:21–33`). All other
mesh calls take one instance. Only draw 5 in Stack takes 256, each
with 768 vertices. The CPU advances its index pointer **once** by
786,432 words, not bytes. Hence the index word is

    256×3072 + row×3072 + vid   (row=0…255, vid=0…767).

This is the same ordered enumeration as all 256 Strips calls.
Each row boundary falls between complete triangles. Largest word
1,570,559 < 1,572,864. Every vertex and normal is still fetched
from the ordinary pinned mesh. No primitive ID enters the key.
A compile-time check in the [selector](2026-12-20-orbit-instance.h)
compares all retained intervals in order, including the other draws.
It cannot prove generated shader behavior, derivative values or sample
identity. The new integer expression can also affect register use
and compilation of unrelated mesh invocations.

**Which order and identity survive?** Local primitive j (0…255)
in instance r maps to original draw 5, face (256+r)×1024+j.
That is strictly increasing lexicographically in (r,j), including
at the inter-row gaps. Each face has its original three words in
order. Neither the stock nor experimental shader exposes that face
number as an ID. A future primitive-ID reader would have to use
this map, not the hardware-local number. The current `vsMesh` passes
`gScene.draw` through `VSOut.draw`, never the row; `tier1_build.slang`
uses that value in the opaque-depth tie test and writes draw<<16.
The instance cannot take over the material, tie or entity slot.

Atomic append order is **not** preserved or required. On successful
fits with identical finite fragment multisets, the shallow insertion
and tail network use the same descending depth, key, BA, RG order.
Equal depth and key fold once per covered sample, selecting the
largest colour pair. Equal tuples are indistinguishable. Thus the
first positive-alpha key (else opaque end) for sample zero and
the mapping through `entitySlot(front)` are unchanged. See
`shaders/tier1/tier1_{list,resolve}.slang` and
`shaders/view3d/{tail_order,resolve_store}.slang`. On a failed
attempt different partial lists are possible; never compare or
publish those as accepted pixels.

The direct draw interface takes an instance count. Both graph
wrappers pass it through (`cpp/graph/src/instance.cpp:3556,3625`),
as does `cpp/gpu/src/core.cpp:3265`. Vulkan uses first vertex and
instance zero and Metal uses vertex start zero and the direct
instance-count overload (`cpp/gpu/vulkan/device_vk.cpp:2094`,
`cpp/gpu/metal/device_mtl.mm:1755`). Trace drops both counts
(`cpp/gpu/trace/trace.cpp:453`); do not accept trace or the CPU
counters as evidence that all rows were processed.

## Isolated discriminator at 60a36a37b

Use the [CMake fragment](2026-12-20-orbit-instance.cmake) only in
a private comparison after declaring `pld-view3d-pixels`. It calls
the pinned shader generator into a separate binary directory,
changes two unique tokens in that copy and builds only the four
transparent mesh variants with the normal contraction policy and
a distinct module namespace. The header needs the accompanying
`2026-12-20-orbit4.h` **from this same commit**, which factors out
the single-instance emitter. No existing target here includes either
fixture. Production shaders and the old 36d58b7ab control are untouched.

Use the same `orbit::Fixture`, fresh registry per arm, source, guard
and readback rules as [before](2026-12-20-orbit4.md#use-in-the-private-comparison).
Include `2026-12-20-orbit-instance.h` at file scope. Inside view3d:

```cpp
namespace ri = orbit::instanced;
const ri::Trial t{orbit::Arm::Strips, ri::Mode::Stack};
ri::install(r, storage, counts, t, source);
const auto impl = ri::id(d.deviceClass(), counts, t);
```

For the test harness at **e4960e866**, replace the old `"orbit4.h"`
include with the new instance header; don't include two copies of
the adapter. Keep `Cycle::revision` and add an optional instance
mode (absence means the stock path; present `Single` means the new
shader). Use the same trial in the registration, capacity ID and
`ri::bill(t)` branches at pixels.cpp:746,800,1542. Keep the stock
seed and full edit as references. Full controls don't need the
splice. For FirstOnly compare the result after the **correct**
splice against stock fresh, before any stale-exterior negative.

* Use `Mode::Single` on each ordinary arm to separate the cost and
  correctness of the new VS from instancing. Full with this VS must
  match the ordinary full edit before interpreting any clipped
  result. Require the same shader's Single Strips and Stack to
  match, and compare each merged output to stock fresh linear,
  RGBA and opening picks. Keep separate capacity keys and matched
  first-touch and fitted comparisons. Match refusal and retry scope.
* `{Arm::Strips, Mode::FirstOnly}` drops rows 257…511 but issues the
  **same number of commands** as Stack. Check actual accepted links
  and final results against the complete control. If it cannot be
  distinguished, the trial has not demonstrated row sensitivity.
* Compare Stock Rows vs Stack end to end, and Single Strips vs
  Stack for instance overhead vs extra submissions. Charge shader
  warm-up, CPU recording, frame admission/retries, and successful
  delivery. Stop here if scissoring with stock geometry already
  makes this portion immaterial. No change to full resolve, exterior
  handling or producer admission follows from fewer vertices.

The [labelled 1080p comparison](2026-12-20-orbit-label.md) is
separate. If its prepared supports pass, the same grid stride
permits 320 instances from word 589,824, 768 vertices each, plus
the other four mesh calls and the unchanged glyph call per pose.
This selector refuses that workload. It does not select a delivery
supplier: either old decoder needs exactly the same fresh geometry.
