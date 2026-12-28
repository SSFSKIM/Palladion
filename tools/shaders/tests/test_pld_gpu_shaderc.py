"""Tests of pld_shaderc.py's gpu mode (pld_gpu_shader_library, C12 N2 request 2), and the proof that its default mode
is unchanged by it, against the pinned slangc and the SDK's SPIR-V tools.

Run through ctest (pld_shader_toolchain_test), inside tools/env, where slangc and spirv-* are on PATH.
"""
from __future__ import annotations

import hashlib
import importlib.util
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("pld_shaderc", HERE.parent / "pld_shaderc.py")
shaderc = importlib.util.module_from_spec(spec)
sys.modules["pld_shaderc"] = shaderc
spec.loader.exec_module(shaderc)

GPU_MODULES = HERE.parents[2] / "shaders" / "gpu"
SLANGC = shutil.which("slangc")
SPIRV_VAL = shutil.which("spirv-val")
SPIRV_DIS = shutil.which("spirv-dis")
SPIRV_CROSS = shutil.which("spirv-cross")
pytestmark = pytest.mark.skipif(not (SLANGC and SPIRV_VAL and SPIRV_DIS and SPIRV_CROSS),
                                reason="needs tools/env (slangc, spirv-*)")

# Two kernels with a pushed block each, pointers (one to a struct with a float3, which both targets lay out alike),
# texture and sampler handles, and float arithmetic for the contraction pin.
KERNELS = """
struct Inner { uint a; float3 b; };
struct MixPush {
    uint* a;
    Inner* inner;
    uint n;
    float scale;
    DescriptorHandle<Texture2D<float4>> tex;
    DescriptorHandle<RWTexture2D<float4>> img;
    DescriptorHandle<SamplerState> smp;
};
[[vk::push_constant]] ConstantBuffer<MixPush> gMix;
struct OtherPush { uint* d; uint k; };
[[vk::push_constant]] ConstantBuffer<OtherPush> gOther;

[shader("compute")]
[numthreads(64, 1, 1)]
void csMix(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gMix.n) return;
    float4 v = gMix.tex.SampleLevel(gMix.smp, float2(0.5, 0.5), 0);
    gMix.img.Store(t.xy, v * gMix.scale + 1.0);
    gMix.a[t.x] = gMix.inner[t.x].a + uint(gMix.inner[t.x].b.y * gMix.scale + 1.0);
}
[shader("compute")]
[numthreads(32, 2, 1)]
void csOther(uint3 t : SV_DispatchThreadID) {
    gOther.d[t.x] = gOther.k;
}
"""

DRAW = """
struct DrawPush { float4* pos; float4 color; };
[[vk::push_constant]] ConstantBuffer<DrawPush> gDraw;
struct VOut { float4 pos : SV_Position; };
[shader("vertex")]
VOut vsMain(uint vid : SV_VulkanVertexID) { VOut o; o.pos = gDraw.pos[vid]; return o; }
[shader("fragment")]
float4 fsMain(VOut i) : SV_Target0 { return gDraw.color; }
"""


def gpu_compile(tmp_path: Path, text: str, name: str = "mod", ns: str = "palladion::gpu::test", no_contract=False,
                as_written=False):
    src = tmp_path / f"{name}.slang"
    src.write_text(text)
    out = tmp_path / "out"
    shaderc.compile_gpu_module(src, out, ns, [str(GPU_MODULES)], SLANGC, SPIRV_VAL, str(tmp_path / f"{name}.d"), no_contract,
                               "cat",  # in place of pld-pack, whose work cpp/gpu/tests/packed_module_test.cpp checks
                               as_written)
    return out, (out / f"{name}.gen.cpp").read_text()


def entries_of(cpp: str) -> list[tuple]:
    return [(m.group(1), m.group(2), tuple(int(x) for x in m.group(3).split(", ")), int(m.group(4)), int(m.group(5), 16),
             int(m.group(6)))
            for m in re.finditer(r'\{"(\w+)", EntryStage::(\w+), \{([\d, ]+)\}, (\d+), 0x([0-9a-f]+)u, (\d+)u, PushPointers\{', cpp)]


def pointers_of(cpp: str) -> dict[str, dict[str, int]]:
    """Entry -> the pointers of its pushed block that must not be null, name -> byte."""
    return {m.group(1): {n: int(at) for at, n in re.findall(r'\{(\d+), "([^"]+)"\}', m.group(2))}
            for m in re.finditer(r'\{"(\w+)", EntryStage::.*?u, \d+u, PushPointers\{(.*?)\}(?:, true)?\},\n', cpp)}


def dis(path: Path) -> str:
    return subprocess.run([SPIRV_DIS, str(path)], capture_output=True, text=True, check=True).stdout


def test_entries_threads_and_the_metal_buffer_of_each_pushed_block(tmp_path):
    out, cpp = gpu_compile(tmp_path, KERNELS)
    # Metal gives each entry function every pushed block of the module, at its place in declaration order: csMix reads
    # buffer 0, csOther buffer 1, and both take 0 and 1.
    # The bytes a caller pushes: gMix's 24 bytes of values and three 8-byte handles; gOther's 12 padded to 16.
    assert entries_of(cpp) == [("csMix", "Compute", (64, 1, 1), 0, 0b11, 48),
                               ("csOther", "Compute", (32, 2, 1), 1, 0b11, 16)]
    assert 'unpackedModule("palladion::gpu::test::mod", kSpirv, kMsl);' in cpp
    assert "m->noContract = false;" in cpp and "m->mutationSafe = false;" in cpp
    assert "bind" not in cpp.lower().replace("binding", "")  # no layout of any kind
    assert '#include "palladion/gpu/packed_module.h"' in cpp and "palladion/rhi" not in cpp
    # The module's SPIR-V declares only Slang's DescriptorHandle heaps.
    sets = re.findall(r"OpDecorate %(\w+) DescriptorSet (\d+)", dis(out / "mod.spv"))
    assert sets and all(n.startswith("__slang_resource_heap") and s == "0" for n, s in sets)


GROUPS = """
%s
struct Push { uint* out; };
[[vk::push_constant]] ConstantBuffer<Push> g;
struct Kept { float3 light; bool on; float2 at[3]; };  // 16, then 1 padded to 8, then 24, in all 48
groupshared float3 gsLight[1000];
groupshared Kept gsKept[%d];
[shader("compute")]
[numthreads(%s)]
void csGroup(uint3 t : SV_GroupThreadID, uint i : SV_GroupIndex) {
    gsLight[i] = float3(t);
    gsKept[i %% %d].light = gsLight[i], gsKept[i %% %d].on = t.x > 1u, gsKept[i %% %d].at[1] = float2(t.xy);
    GroupMemoryBarrierWithGroupSync();
    const Kept k = gsKept[(i + 1u) %% %d];
    g.out[i] = uint(gsLight[(i + 1u) %% 64u].x + k.light.y + k.at[1].x + (k.on ? 1.0 : 0.0));
}
"""


def groups_of(threads, kept, targets=""):
    return GROUPS % (targets, kept, threads, *[kept] * 4)


@pytest.mark.parametrize("threads, kept, why", [
    ("8, 8, 4", 349, None),  # 16,000 bytes and 349 times 48: 32,752
    ("8, 8, 4", 350, "csGroup has 32800 bytes of groupshared memory in Metal"),
    ("8, 8, 8", 8, "csGroup has groups of 512 threads, and a Mac may give a kernel no more than 256"),
])
def test_a_kernel_whose_groups_a_mac_would_not_take_is_refused(tmp_path, threads, kept, why):
    if why is None:
        gpu_compile(tmp_path, groups_of(threads, kept))
        return
    with pytest.raises(shaderc.ShaderError, match=why):
        gpu_compile(tmp_path, groups_of(threads, kept))
    gpu_compile(tmp_path, groups_of(threads, kept, "//! targets spirv"))  # a module that no Mac draws with


RAYS = """
struct AskPush { uint* out; DescriptorHandle<RaytracingAccelerationStructure> scene; };
[[vk::push_constant]] ConstantBuffer<AskPush> gAsk;
struct OtherPush { uint* d; uint k; };
[[vk::push_constant]] ConstantBuffer<OtherPush> gOther;
[shader("compute")]
[numthreads(64, 1, 1)]
void csAsk(uint3 t : SV_DispatchThreadID) {
    RayDesc r;
    r.Origin = float3(t);
    r.TMin = 0;
    r.Direction = float3(0, 0, 1);
    r.TMax = 1;
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(gAsk.scene, RAY_FLAG_NONE, 0xFF, r);
    while (q.Proceed()) {}
    gAsk.out[t.x] = q.CommittedStatus();
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csOther(uint3 t : SV_DispatchThreadID) { gOther.d[t.x] = gOther.k; }
"""


def test_a_structures_handle_is_an_address_and_moves_the_metal_buffers_after_it(tmp_path):
    out, cpp = gpu_compile(tmp_path, RAYS)
    assert entries_of(cpp) == [("csAsk", "Compute", (64, 1, 1), 0, 0b101, 16),
                               ("csOther", "Compute", (64, 1, 1), 2, 0b101, 16)]
    spv = dis(out / "mod.spv")
    assert "OpConvertUToAccelerationStructureKHR" in spv and "DescriptorSet" not in spv


def test_a_ray_query_is_whole_in_metal(tmp_path):
    """What Slang's Metal text lacks for one: RayDesc's definition, and the flag that ends a query at its first hit."""
    out, _ = gpu_compile(tmp_path, RAYS)
    text = (out / "mod.metal").read_text()
    kind = re.search(r"thread (RayDesc\w*) ", text).group(1)
    assert f"struct {kind}\n" in text
    helper = text[text.index("_slang_ray_flags_to_intersection_params(uint flags)"):text.index("return params;")]
    assert "if (flags & 0x04)" in helper and "params.accept_any_intersection(true);" in helper
    assert shaderc.patch_ray_flags(text, "mod") == text  # already there: a later Slang's own is left alone


def test_render_entries_have_stages_and_one_pushed_block(tmp_path):
    _, cpp = gpu_compile(tmp_path, DRAW, name="draw")
    assert entries_of(cpp) == [("vsMain", "Vertex", (1, 1, 1), 0, 1, 32), ("fsMain", "Fragment", (1, 1, 1), 0, 1, 32)]


def test_the_mutation_safe_directive_sets_the_mark(tmp_path):
    _, cpp = gpu_compile(tmp_path, "//! mutation-safe\n" + KERNELS)
    assert "m->mutationSafe = true;" in cpp
    # A mention elsewhere in a line is no directive.
    _, cpp = gpu_compile(tmp_path, "// not //! mutation-safe here\n" + KERNELS, name="other")
    assert "m->mutationSafe = false;" in cpp


def test_no_contract_decorates_every_float_arithmetic_result_and_pins_metal(tmp_path):
    out, cpp = gpu_compile(tmp_path, KERNELS, no_contract=True)
    assert "m->noContract = true;" in cpp
    text = dis(out / "mod.spv")
    ops = {}
    for m in re.finditer(r"^\s*%(\w+) = Op(\w+) ", text, re.M):
        ops[m.group(1)] = m.group(2)
    decorated = set(re.findall(r"OpDecorate %(\w+) NoContraction", text))
    covered = {"FNegate", "FAdd", "FSub", "FMul", "FDiv", "FRem", "FMod", "VectorTimesScalar", "MatrixTimesScalar",
               "VectorTimesMatrix", "MatrixTimesVector", "MatrixTimesMatrix", "OuterProduct", "Dot"}
    arith = {r for r, op in ops.items() if op in covered}
    assert arith and arith == decorated
    assert (out / "mod.metal").read_text().startswith("#pragma METAL fp contract(off)\n")
    # Without the flag: no decoration, no pragma.
    (tmp_path / "plain").mkdir()
    out2, cpp2 = gpu_compile(tmp_path / "plain", KERNELS)
    assert "NoContraction" not in dis(out2 / "mod.spv")
    assert "fp contract" not in (out2 / "mod.metal").read_text() and "m->noContract = false;" in cpp2


def test_as_written_keeps_every_operation_of_the_source(tmp_path):
    # What rounding leaves of 1 - x: an optimizer that merges constants makes it 0, before the marks are set.
    src = """
struct P { float* a; };
[[vk::push_constant]] ConstantBuffer<P> g;
[shader("compute")] [numthreads(1, 1, 1)]
void cs(uint3 t : SV_DispatchThreadID) { const float x = g.a[1], w = 1.0f - x; g.a[0] = (1.0f - w) - x; }
"""
    arithmetic = r"%(\w+) = OpF(?:Add|Sub|Mul|Negate) "
    (tmp_path / "marked").mkdir()
    marked, _ = gpu_compile(tmp_path / "marked", src, no_contract=True)
    assert len(re.findall(arithmetic, dis(marked / "mod.spv"))) < 3
    out, cpp = gpu_compile(tmp_path, src, as_written=True)
    text = dis(out / "mod.spv")
    made = re.findall(arithmetic, text)
    assert len(made) == 3 and set(made) == set(re.findall(r"OpDecorate %(\w+) NoContraction", text))
    assert "m->noContract = true;" in cpp and "#pragma METAL fp contract(off)" in (out / "mod.metal").read_text()


def test_no_contract_covers_remainder_and_modulo(tmp_path):
    src = """
struct P { float* a; float b; };
[[vk::push_constant]] ConstantBuffer<P> g;
[shader("compute")] [numthreads(1, 1, 1)]
void cs(uint3 t : SV_DispatchThreadID) { g.a[0] = fmod(g.a[1], g.b) + g.a[2] % g.b; }
"""
    out, _ = gpu_compile(tmp_path, src, no_contract=True)
    text = dis(out / "mod.spv")
    rem = re.findall(r"%(\w+) = OpF(?:Rem|Mod) ", text)
    assert rem and set(rem) <= set(re.findall(r"OpDecorate %(\w+) NoContraction", text))


def test_the_guarded_bump_reads_its_use_counter_by_an_atomic_load(tmp_path):
    # Other threads add to the word atomically while the guarded form reads it: a plain read is a data race (gpu.h,
    # the bump helper). The read is OpAtomicLoad at device scope, relaxed, and in MSL atomic_load_explicit, relaxed.
    src = """
import palladion.gpu.bump;
struct P { BumpCounter* c; uint* out; };
[[vk::push_constant]] ConstantBuffer<P> g;
[shader("compute")] [numthreads(64, 1, 1)]
void cs(uint3 t : SV_DispatchThreadID) { g.out[t.x] = bumpTakeGuarded(g.c, 3u); }
"""
    (tmp_path / "src").mkdir()
    s = tmp_path / "src" / "guarded.slang"
    s.write_text(src)
    out = tmp_path / "out"
    shaderc.compile_gpu_module(s, out, "palladion::gpu::test", [str(HERE.parents[2] / "shaders" / "gpu")], SLANGC,
                               SPIRV_VAL, str(tmp_path / "guarded.d"), False, "cat")
    text = dis(out / "guarded.spv")
    consts = dict(re.findall(r"%(\w+) = OpConstant %uint (\d+)", text))
    loads = re.findall(r"= OpAtomicLoad %uint %\w+ %(\w+) %(\w+)", text)
    assert loads and all(consts.get(scope) == "1" and consts.get(sem) == "0" for scope, sem in loads), loads
    assert re.search(r"atomic_load_explicit\([^;]*memory_order_relaxed\)", (out / "guarded.metal").read_text())


@pytest.mark.parametrize("decl, message", [
    ("struct S { RWStructuredBuffer<uint> b; }; ParameterBlock<S> gBlock;", "is not a pushed block"),
    ("RWStructuredBuffer<uint> gBuf;", "is not a pushed block"),
    ("Texture2D<float4> gTex;", "is not a pushed block"),
])
def test_bindings_are_refused(tmp_path, decl, message):
    src = decl + """
struct P { uint* a; };
[[vk::push_constant]] ConstantBuffer<P> g;
[shader("compute")] [numthreads(1, 1, 1)] void cs(uint3 t : SV_DispatchThreadID) { g.a[0] = 1; }
"""
    with pytest.raises(shaderc.ShaderError, match=message):
        gpu_compile(tmp_path, src)


def test_entry_uniform_parameters_are_refused(tmp_path):
    src = """
[shader("compute")] [numthreads(1, 1, 1)]
void cs(uint3 t : SV_DispatchThreadID, uniform uint* a) { a[0] = 1; }
"""
    with pytest.raises(shaderc.ShaderError, match="uniform parameter"):
        gpu_compile(tmp_path, src)


def test_a_pushed_block_over_128_bytes_is_refused(tmp_path):
    src = """
struct P { uint* a; uint4 x[8]; };
[[vk::push_constant]] ConstantBuffer<P> g;
[shader("compute")] [numthreads(1, 1, 1)] void cs(uint3 t : SV_DispatchThreadID) { g.a[0] = g.x[t.x].x; }
"""
    with pytest.raises(shaderc.ShaderError, match="at most 128"):
        gpu_compile(tmp_path, src)


def test_a_layout_that_differs_between_targets_is_refused_naming_the_field(tmp_path):
    # A float3 in a pushed block: 12 bytes in SPIR-V, 16 in Metal's constant address space, so `after` moves.
    src = """
struct P { uint* a; float3 v; float after; };
[[vk::push_constant]] ConstantBuffer<P> g;
[shader("compute")] [numthreads(1, 1, 1)] void cs(uint3 t : SV_DispatchThreadID) { g.a[0] = uint(g.v.x + g.after); }
"""
    with pytest.raises(shaderc.ShaderError, match=r"g\.v: size 12 in SPIR-V but 16 in MSL"):
        gpu_compile(tmp_path, src)


def test_a_field_after_a_handle_is_refused(tmp_path):
    # Metal's reflection lays a struct out without its resource ids: the offset it gives `n` (24) is not where `n` is
    # (40), so a field after a handle could not be checked, and is refused.
    src = """
struct P { uint* a; DescriptorHandle<RWTexture2D<uint>> img; uint n; };
[[vk::push_constant]] ConstantBuffer<P> g;
[shader("compute")] [numthreads(1, 1, 1)] void cs(uint3 t : SV_DispatchThreadID) { g.img[t.xy] = g.n; g.a[0] = 1; }
"""
    with pytest.raises(shaderc.ShaderError, match=r"g\.n follows the handle g\.img"):
        gpu_compile(tmp_path, src)


def test_structs_reached_through_pointers_are_compared(tmp_path, monkeypatch):
    # Slang lays a pointed-to struct out alike on both targets; the check must still walk it. A reflection in which the
    # Metal side moved a field behind a pointer is refused, naming the path through the pointer.
    real = shaderc.gpu_struct_layout

    def moved(t, path, out, seen, handles):
        real(t, path, out, seen, handles)
        if path == "gMix":
            for i, x in enumerate(out):
                if x[0] == "gMix.inner->.b" and x[1] == "offset" and moved.metal:
                    out[i] = (x[0], x[1], 8)
            moved.metal = not moved.metal

    moved.metal = False
    monkeypatch.setattr(shaderc, "gpu_struct_layout", moved)
    with pytest.raises(shaderc.ShaderError, match=r"gMix\.inner->\.b: offset 4 in SPIR-V but 8 in MSL"):
        gpu_compile(tmp_path, KERNELS)


def test_entry_patches_are_carried_and_binding_patches_refused(tmp_path):
    src = """
//! patch fsMain post_depth_coverage
struct P { uint* a; };
[[vk::push_constant]] ConstantBuffer<P> g;
struct VOut { float4 pos : SV_Position; };
[shader("vertex")] VOut vsMain(uint vid : SV_VulkanVertexID) { VOut o; o.pos = float4(0, 0, 0, 1); return o; }
[shader("fragment")] float4 fsMain(VOut i, uint mask : SV_Coverage) : SV_Target0 { return float4(float(mask), 0, 0, 1); }
"""
    out, _ = gpu_compile(tmp_path, src)
    assert "[[sample_mask, post_depth_coverage]]" in (out / "mod.metal").read_text()
    assert "PostDepthCoverage" in dis(out / "mod.spv")
    with pytest.raises(shaderc.ShaderError, match="a binding"):
        gpu_compile(tmp_path, "//! patch gBlock.field coherent\n" + KERNELS, name="bad")


def test_each_pushed_block_is_recorded_as_a_caller_pushes_it(tmp_path):
    # N3's case: a block of 4-float vectors behind a pointer is 80 bytes aligned to 16, the vectors at 16; its last 8
    # bytes of an 8-aligned C++ struct (72) would be short. An entry that reads no block records 0.
    src = """
struct P { uint* a; float4 v[4]; };
[[vk::push_constant]] ConstantBuffer<P> g;
[shader("compute")] [numthreads(1, 1, 1)] void cs(uint3 t : SV_DispatchThreadID) { g.a[0] = uint(g.v[t.x].x); }
[shader("compute")] [numthreads(1, 1, 1)] void csNone(uint3 t : SV_DispatchThreadID) {}
"""
    out, cpp = gpu_compile(tmp_path, src)
    layout = json.loads((out / "mod.push.json").read_text())
    assert layout["blocks"] == [{"name": "g", "size": 80, "alignment": 16, "fields": [["a", 0], ["v", 16]],
                                 "entries": ["cs"]}]
    assert layout["entries"] == {"cs": 80, "csNone": 0}
    assert [e[5] for e in entries_of(cpp)] == [80, 0]
    # The record is the SPIR-V's: its member offsets, as the disassembly gives them.
    struct = re.search(r"OpMemberName %(\w+) 0 \"a\"", dis(out / "mod.spv")).group(1)
    offsets = [int(o) for o in re.findall(rf"OpMemberDecorate %{struct} \d+ Offset (\d+)", dis(out / "mod.spv"))]
    assert offsets == [0, 16]
    header = shaderc.emit_gpu_header("palladion::gpu::test", ["mod"], {"mod": layout})
    assert "namespace push::mod {" in header and "struct g {  // read by cs" in header
    assert "static constexpr uint32_t size = 80, alignment = 16;" in header
    assert "struct offset { static constexpr uint32_t a = 0, v = 16; };" in header


def test_handles_count_in_a_blocks_size_on_both_targets(tmp_path):
    # Metal's reflection leaves gMix's three handles out of its size (24); as pushed it is 48 on both targets.
    out, _ = gpu_compile(tmp_path, KERNELS)
    msl = json.loads((out / "mod.metal.json").read_text())
    assert shaderc.uniform_size(msl["parameters"][0]["type"]["elementType"])[0] == 24
    layout = json.loads((out / "mod.push.json").read_text())
    assert layout["blocks"][0]["size"] == 48 and layout["blocks"][0]["alignment"] == 8
    assert layout["blocks"][0]["fields"][-3:] == [["tex", 24], ["img", 32], ["smp", 40]]


def block_reflection(fields: list[tuple], size: int, align: int) -> dict:
    return {"parameters": [{"name": "g", "binding": {"kind": "pushConstantBuffer"}, "type": {
        "kind": "constantBuffer", "elementType": {"kind": "struct", "name": "P", "sizes": [
            {"kind": "uniform", "value": size, "alignment": align}],
            "fields": [{"name": n, "type": {"kind": "scalar"}, "binding": {"kind": "uniform", "offset": o, "size": z}}
                       for n, o, z in fields]}}}]}


def test_a_block_whose_targets_differ_is_refused_naming_the_block_and_the_field():
    spv = block_reflection([("a", 0, 8), ("b", 8, 4)], 16, 8)
    with pytest.raises(shaderc.ShaderError, match=r"pushed block g, field b: offset 8 in SPIR-V but 12 in Metal"):
        shaderc.gpu_block_layouts("mod", spv, block_reflection([("a", 0, 8), ("b", 12, 4)], 16, 8))
    with pytest.raises(shaderc.ShaderError, match=r"pushed block g: 16 bytes aligned to 8 in SPIR-V but 24 aligned to 8"):
        shaderc.gpu_block_layouts("mod", spv, block_reflection([("a", 0, 8), ("b", 8, 4)], 24, 8))
    assert shaderc.gpu_block_layouts("mod", spv, spv)[0]["size"] == 16


# A module with a hand-written Metal file: a fragment and a tile kernel, each with the module's second block.
TILED = """
//! metal mod_tile.metal
//! metal-entry fragment fsAdd gDraw
//! metal-entry tile tkFold gDraw
struct Other { uint* other; };
[[vk::push_constant]] ConstantBuffer<Other> gOther;
struct DrawPush { uint* d; float z; uint n; };
[[vk::push_constant]] ConstantBuffer<DrawPush> gDraw;
export uint mixed(uint a, uint b) { return a * 31u + b; }
[shader("compute")] [numthreads(1, 1, 1)] void csOther(uint3 t : SV_DispatchThreadID) { gOther.other[0] = 1; }
[shader("vertex")] float4 vsMain(uint vid : SV_VertexID) : SV_Position { return float4(0, 0, gDraw.z, 1); }
"""
TILED_METAL = """
#include <metal_imageblocks>
struct At { uint4 a [[color(0), raster_order_group(0)]]; };
struct Block { uint4 a [[color(0)]]; };
// kernel void notThis(uint x [[buffer(7)]])
fragment Block fsAdd(At at, DrawPush_0 constant* gDraw [[buffer(1)]]) {
    Block o; o.a = uint4(mixed_0(at.a.x, gDraw->n_0)); return o;
}
kernel void tkFold(imageblock<Block, imageblock_layout_implicit> b, ushort2 at [[thread_position_in_threadgroup]],
                   DrawPush_0 constant* gDraw [[buffer(1)]]) {
    gDraw->d_0[0] = b.read(at, 0, imageblock_data_rate::sample).a.x;
}
"""


def tiled(tmp_path, module=TILED, metal=TILED_METAL, **kw):
    (tmp_path / "mod_tile.metal").write_text(metal)
    return gpu_compile(tmp_path, module, **kw)


def test_a_metal_file_is_appended_and_its_entries_declared(tmp_path):
    out, cpp = tiled(tmp_path, no_contract=True)
    assert '{"fsAdd", EntryStage::Fragment, {1, 1, 1}, 1, 0x2u, 16u, PushPointers{}, true},' in cpp
    assert '{"tkFold", EntryStage::Tile, {1, 1, 1}, 1, 0x2u, 16u, PushPointers{{0, "d"}}, true},' in cpp
    assert [e[0] for e in entries_of(cpp)] == ["csOther", "vsMain", "fsAdd", "tkFold"]
    text = (out / "mod.metal").read_text()
    assert text.startswith("#pragma METAL fp contract(off)") and text.index("mixed_0") < text.index("tkFold")
    assert "tkFold" not in dis(out / "mod.spv")
    assert "mod_tile.metal" in (tmp_path / "mod.d").read_text()
    if shutil.which("xcrun"):
        subprocess.run(["xcrun", "-sdk", "macosx", "metal", "-std=metal3.0", "-c", str(out / "mod.metal"), "-o",
                        str(tmp_path / "mod.air")], check=True)


@pytest.mark.parametrize("module, metal, message", [
    (lambda s: s.replace("tkFold gDraw", "tkFold gOther"), lambda s: s, "takes buffers"),
    (lambda s: s.replace("tkFold gDraw", "tkFold gNone"), lambda s: s, "no pushed block"),
    (lambda s: s.replace("//! metal-entry tile tkFold gDraw\n", ""), lambda s: s, "declared by no"),
    (lambda s: s.replace("tile tkFold", "tile tkGone"), lambda s: s, "has no kernel function"),
    (lambda s: s.replace("fragment fsAdd", "tile fsAdd"), lambda s: s, "has no kernel function"),
    (lambda s: s.replace("//! metal mod_tile.metal\n", ""), lambda s: s, "no `//! metal"),
    (lambda s: s.replace("mod_tile.metal", "gone.metal"), lambda s: s, "no Metal file"),
    (lambda s: "//! targets spirv\n" + s, lambda s: s, "without a Metal target"),
    (lambda s: s, lambda s: s.replace("ushort2 at [[", "threadgroup uint* t [[threadgroup(0)]], ushort2 at [["), "threadgroup"),
    (lambda s: s, lambda s: s.replace("ushort2 at [[", "texture2d<float> t [[texture(0)]], ushort2 at [["), "texture argument"),
])
def test_a_metal_file_that_breaks_the_layers_rules_is_refused(tmp_path, module, metal, message):
    with pytest.raises(shaderc.ShaderError, match=message):
        tiled(tmp_path, module(TILED), metal(TILED_METAL))


# What a Metal entry reads of its block lies behind a function of the module's own, behind one of the file's that names the
# block otherwise, and in the entry itself.
READING = """
//! metal mod_tile.metal
//! metal-entry fragment fsCalls gDraw
//! metal-entry fragment fsNone gDraw
//! metal-entry tile tkOwn gDraw
//! metal-entry tile tkWhole gDraw
import palladion.gpu.push;
struct Pair { uint* near; uint n; uint* far; };
struct DrawPush { uint* d; Pair pair; uint* deep; uint* own; };
[[vk::push_constant]] ConstantBuffer<DrawPush> gDraw;
uint deeper(uint i) { return gDraw.deep[i]; }
export uint within(uint i) { return deeper(i) + gDraw.pair.near[i]; }
[shader("vertex")] float4 vsMain(uint vid : SV_VertexID) : SV_Position { return float4(gDraw.d[vid]); }
"""
READING_METAL = """
#include <metal_imageblocks>
struct Block { uint4 a [[color(0)]]; };
static uint named(DrawPush_0 constant* its) { return its->own_0[1]; }
static uint all(DrawPush_0 constant* its) { const DrawPush_0 copy = *its; return copy.own_0[1]; }
fragment float4 fsCalls(float4 pos [[position]], DrawPush_0 constant* gDraw [[buffer(0)]]) {
    KernelContext_0 kernelContext;
    kernelContext.gDraw_0 = gDraw;
    return float4(within_0(uint(pos.x), &kernelContext));  // and not gDraw->d_0
}
fragment float4 fsNone(float4 pos [[position]], DrawPush_0 constant* gDraw [[buffer(0)]]) { return pos * float(gDraw->pair_0.n_0); }
kernel void tkOwn(imageblock<Block, imageblock_layout_implicit> b, DrawPush_0 constant* gDraw [[buffer(0)]]) {
    if (gDraw->d_0) gDraw->d_0[0] = named(gDraw);
}
kernel void tkWhole(imageblock<Block, imageblock_layout_implicit> b, DrawPush_0 constant* gDraw [[buffer(0)]]) { gDraw->d_0[0] = all(gDraw); }
"""


def test_the_pointers_that_a_metal_entrys_functions_read_are_recorded(tmp_path):
    _, cpp = tiled(tmp_path, READING, READING_METAL)
    # A field that is a struct counts whole, as does a block that is taken so.
    assert pointers_of(cpp) == {"vsMain": {"d": 0}, "fsCalls": {"pair.near": 8, "pair.far": 24, "deep": 32},
                                "fsNone": {"pair.near": 8, "pair.far": 24}, "tkOwn": {"d": 0, "own": 40},
                                "tkWhole": {"d": 0, "pair.near": 8, "pair.far": 24, "deep": 32, "own": 40}}
    _, cpp = tiled(tmp_path, READING.replace("uint* d;", '[MayBeNullIn("tkOwn")] uint* d;'), READING_METAL)
    assert pointers_of(cpp)["tkOwn"] == {"own": 40}
    assert "d" in pointers_of(cpp)["tkWhole"]


def test_header_declares_every_module(tmp_path):
    text = shaderc.emit_gpu_header("palladion::gpu::battery", ["one", "two"])
    assert "std::shared_ptr<const palladion::gpu::ShaderModule> one();" in text
    assert "std::shared_ptr<const palladion::gpu::ShaderModule> two();" in text
    assert "palladion/rhi" not in text


def test_generated_code_names_no_local_directory(tmp_path):
    _, cpp = gpu_compile(tmp_path, KERNELS)
    assert str(tmp_path) not in cpp and str(Path.home()) not in cpp


def test_the_default_mode_is_byte_for_byte_what_it_was(tmp_path):
    """Request 2's first term: the existing functions and the default mode keep their outputs. The golden hashes were
    taken with the tool as it stood before the gpu mode was added, over the default mode's own test fixtures (the
    generated C++ embeds the SPIR-V, the Metal text and the SPIRV-Cross route's text), and the header."""
    golden = json.loads((HERE / "default_mode_golden.json").read_text())
    tests = (HERE / "test_pld_shaderc.py").read_text()
    for name, digest in golden.items():
        if name == "header":
            got = hashlib.sha256(shaderc.emit_header("golden::ns", ["a", "b"]).encode()).hexdigest()
        else:
            text = re.search(r"^" + name + r' = """(.*?)"""', tests, re.S | re.M).group(1)
            d = tmp_path / name.lower()
            d.mkdir()
            src = d / f"{name.lower()}.slang"
            src.write_text(text)
            shaderc.compile_module(src, d / "out", "golden::ns", [], SLANGC, SPIRV_VAL, None, SPIRV_CROSS)
            got = hashlib.sha256((d / "out" / f"{name.lower()}.gen.cpp").read_bytes()).hexdigest()
        assert got == digest, name


@pytest.mark.parametrize("target, by", [("*(p - 4)", 4), ("p[-4]", 4), ("*(p + g.n - 8)", 8)])
def test_a_constant_negative_step_from_a_pointer_is_refused(tmp_path, target, by):
    kernel = """
struct Push { uint* p; uint n; };
[[vk::push_constant]] ConstantBuffer<Push> g;
[shader("compute")]
[numthreads(1, 1, 1)]
void csBack() { uint* p = g.p; %s = g.n; }
"""
    message = rf"mod: csBack steps a pointer by -{by} elements.*uint64_t\(p\) - 16ull"
    with pytest.raises(shaderc.ShaderError, match=message):
        gpu_compile(tmp_path, kernel % target)
    with pytest.raises(shaderc.ShaderError, match=message):  # the default mode
        shaderc.compile_module(tmp_path / "mod.slang", tmp_path / "out", "test", [], SLANGC, SPIRV_VAL, None, SPIRV_CROSS)


@pytest.mark.parametrize("target", ["*(p - g.n)", "*(p + g.n - 2u * (g.n - i))", "p[-int(i)]", "*(p + g.n + -4 * int(i))",
                                    "*(p - (g.n + 1))", "p[-1 - int(i)]", "*(p - g.n - 1)", "*(p - int(i) / 2)"])
def test_a_step_back_from_a_pointer_by_a_value_is_refused(tmp_path, target):
    kernel = """
struct Push { uint* p; uint n; };
[[vk::push_constant]] ConstantBuffer<Push> g;
[shader("compute")]
[numthreads(8, 1, 1)]
void csBack(uint i : SV_GroupIndex) { uint* p = g.p; %s = g.n; }
"""
    with pytest.raises(shaderc.ShaderError, match=r"mod: csBack steps a pointer back by a value.*p\[m - n\]"):
        gpu_compile(tmp_path, kernel % target)


@pytest.mark.parametrize("target", ["*(p + int64_t(int(g.n)))", "p[16 * int64_t(int(g.n))]", "*(p + (4 + int64_t(int(g.n)) * 64))",
                                    "*(p + (int64_t(int(g.n)) << 6))"])
def test_a_step_by_a_signed_64_bit_value_is_refused(tmp_path, target):
    # Whoever widens a signed number to step by it means it to go both ways.
    kernel = """
struct Push { uint* p; uint n; };
[[vk::push_constant]] ConstantBuffer<Push> g;
[shader("compute")]
[numthreads(1, 1, 1)]
void csEither() { uint* p = g.p; %s = g.n; }
"""
    with pytest.raises(shaderc.ShaderError, match=r"mod: csEither steps a pointer by a signed value.*uint64_t\(p\)"):
        gpu_compile(tmp_path, kernel % target)


@pytest.mark.parametrize("address", ["uint64_t(p) - 8ul * uint64_t(g.n)", "uint64_t(p) - 8ul * uint64_t(g.n + 1u)", "uint64_t(p) - 16ull - uint64_t(g.n)",
                                     "uint64_t(p + 4) + 8ul * uint64_t(p[0]) - uint64_t(g.n) * sizeof(uint)", "uint64_t(p) + uint64_t(-int64_t(g.n)) * 4ul"])
def test_an_address_worked_out_back_from_a_pointer_by_a_value_is_refused(tmp_path, address):
    kernel = """
struct Push { uint* p; uint n; };
[[vk::push_constant]] ConstantBuffer<Push> g;
[shader("compute")]
[numthreads(1, 1, 1)]
void csBack() { uint* p = g.p; *(uint*)(%s) = g.n; }
"""
    with pytest.raises(shaderc.ShaderError, match=r"mod: csBack works out an address back from a pointer by a value.*\[kMost - n\]"):
        gpu_compile(tmp_path, kernel % address)


def test_steps_forward_and_by_a_64_bit_address_are_kept(tmp_path):
    gpu_compile(tmp_path, """
struct Push { uint* p; uint n; };
[[vk::push_constant]] ConstantBuffer<Push> g;
[shader("compute")]
[numthreads(1, 1, 1)]
void csFine() {
    uint* p = g.p;
    p[4] = g.n;
    p[g.n] = g.n;
    p[g.n - 2u * (g.n - p[1])] = g.n;
    *(uint*)(uint64_t(p) - 16ull) = g.n;
    ((uint*)(uint64_t(p) - uint64_t(1u << 20) * sizeof(uint)))[(1u << 20) - g.n] = g.n;  // back by a constant, forward by an index
    p[uint(uint64_t(p + g.n) - uint64_t(p))] = g.n;                                      // how far one pointer is from another
    *(uint*)(uint64_t(p) + uint64_t(int64_t(int(g.n)) * 256)) = g.n;
    p[int(g.n)] = g.n;
    p[uint64_t(g.n)] = g.n;
}
""")


POINTERS = """
import palladion.gpu.push;
struct Ref { uint* own; [MayBeNull] uint* over; };
struct Far { uint* deep; };
struct Push {
    uint* out;
    Ref ref;
    uint* list[3];
    [MayBeNull] Ref either;
    [MayBeNull] uint* some[2];
    Far* far;
    uint n;
    uint64_t raw;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
struct Other { uint n; uint* only; [MayBeNullIn("csNone csOther")] uint* shared; };
[[vk::push_constant]] ConstantBuffer<Other> gOther;
uint of(Ref r, uint i) { return r.own[i] + (r.over != nullptr ? r.over[i] : 0u); }
[noinline] uint third(uint i) { return g.list[2][i]; }
[shader("compute")] [numthreads(8, 1, 1)]
void csOne(uint3 t : SV_DispatchThreadID) { g.out[t.x] = g.ref.own[t.x]; }
[shader("compute")] [numthreads(8, 1, 1)]
void csOver(uint3 t : SV_DispatchThreadID) { g.out[t.x] = of(g.ref, t.x) + of(g.either, t.x) + g.some[t.y % 2][t.x]; }
[shader("compute")] [numthreads(8, 1, 1)]
void csSecond(uint3 t : SV_DispatchThreadID) { g.list[1][t.x] = g.n; }
[shader("compute")] [numthreads(8, 1, 1)]
void csAny(uint3 t : SV_DispatchThreadID) { g.out[t.x] = g.list[min(g.n, 2)][t.x]; }
[shader("compute")] [numthreads(8, 1, 1)]
void csCall(uint3 t : SV_DispatchThreadID) { g.out[t.x] = third(t.x); }
[shader("compute")] [numthreads(8, 1, 1)]
void csFar(uint3 t : SV_DispatchThreadID) { g.out[t.x] = g.far.deep[t.x] + ((uint*)g.raw)[t.x]; }
[shader("compute")] [numthreads(8, 1, 1)]
void csOther(uint3 t : SV_DispatchThreadID) { gOther.only[t.x] = gOther.n + (gOther.shared != nullptr ? gOther.shared[t.x] : 0u); }
[shader("compute")] [numthreads(8, 1, 1)]
void csShared(uint3 t : SV_DispatchThreadID) { gOther.shared[t.x] = gOther.n; }
[shader("compute")] [numthreads(8, 1, 1)]
void csNone(uint3 t : SV_DispatchThreadID) {}
"""


def test_an_entry_records_the_pointers_its_code_reads_and_that_may_not_be_null(tmp_path):
    src = tmp_path / "mod.slang"
    src.write_text(POINTERS)
    out = tmp_path / "out"
    shaderc.compile_gpu_module(src, out, "ns", [str(GPU_MODULES)], SLANGC, SPIRV_VAL, None, False, "cat")
    assert pointers_of((out / "mod.gen.cpp").read_text()) == {
        "csOne": {"out": 0, "ref.own": 8},
        "csOver": {"out": 0, "ref.own": 8},
        "csSecond": {"list[1]": 32},
        "csAny": {"out": 0, "list[0]": 24, "list[1]": 32, "list[2]": 40},
        "csCall": {"out": 0, "list[2]": 40},
        "csFar": {"out": 0, "far": 80},
        "csOther": {"only": 8},
        "csShared": {"shared": 16},
        "csNone": {},
    }


def spirv_of(tmp_path: Path, body: str) -> list[int]:
    """A kernel over a pushed block {uint* a; {uint* b; uint* c;} s; uint* d[2]}, whose body is SPIR-V as text: what Slang does
    not write today."""
    text = tmp_path / "k.spvasm"
    text.write_text(f"""
        OpCapability Shader
        OpCapability PhysicalStorageBufferAddresses
        OpMemoryModel PhysicalStorageBuffer64 GLSL450
        OpEntryPoint GLCompute %main "main" %g
        OpExecutionMode %main LocalSize 1 1 1
        OpDecorate %P Block
        OpMemberDecorate %P 0 Offset 0
        OpMemberDecorate %P 1 Offset 8
        OpMemberDecorate %P 2 Offset 24
        OpMemberDecorate %S 0 Offset 0
        OpMemberDecorate %S 1 Offset 8
        OpDecorate %two ArrayStride 8
        %void = OpTypeVoid
        %fn = OpTypeFunction %void
        %uint = OpTypeInt 32 0
        %0 = OpConstant %uint 0
        %1 = OpConstant %uint 1
        %2 = OpConstant %uint 2
        %p = OpTypePointer PhysicalStorageBuffer %uint
        %S = OpTypeStruct %p %p
        %two = OpTypeArray %p %2
        %P = OpTypeStruct %p %S %two
        %toP = OpTypePointer PushConstant %P
        %toS = OpTypePointer PushConstant %S
        %top = OpTypePointer PushConstant %p
        %fnS = OpTypeFunction %void %toS
        %inS = OpTypePointer Function %S
        %g = OpVariable %toP PushConstant
        {body}
        """)
    subprocess.run([shutil.which("spirv-as"), "--target-env", "spv1.5", "--preserve-numeric-ids", str(text), "-o",
                    str(tmp_path / "k.spv")], check=True)
    return shaderc.spirv_words((tmp_path / "k.spv").read_bytes())


@pytest.mark.parametrize("body, read", [
    # The whole block, and one pointer of it.
    ("%main = OpFunction %void None %fn\n%l = OpLabel\n%v = OpLoad %P %g\n%b = OpCompositeExtract %p %v 1 0\nOpReturn\nOpFunctionEnd", {8}),
    # A nested struct out of it, and one of that.
    ("%main = OpFunction %void None %fn\n%l = OpLabel\n%v = OpLoad %P %g\n%s = OpCompositeExtract %S %v 1\n"
     "%c = OpCompositeExtract %p %s 1\nOpReturn\nOpFunctionEnd", {16}),
    # A nested struct kept in a variable, where what is read of it is not followed.
    ("%main = OpFunction %void None %fn\n%l = OpLabel\n%x = OpVariable %inS Function\n%a = OpAccessChain %toS %g %1\n"
     "%s = OpLoad %S %a\nOpStore %x %s\nOpReturn\nOpFunctionEnd", {8, 16}),
    # Its place handed to a function, which reads one.
    ("%f = OpFunction %void None %fnS\n%at = OpFunctionParameter %toS\n%m = OpLabel\n%q = OpAccessChain %top %at %1\n"
     "%c = OpLoad %p %q\nOpReturn\nOpFunctionEnd\n%main = OpFunction %void None %fn\n%l = OpLabel\n"
     "%a = OpAccessChain %toS %g %1\n%r = OpFunctionCall %void %f %a\nOpReturn\nOpFunctionEnd", {16}),
    # A function that no entry reaches.
    ("%f = OpFunction %void None %fn\n%m = OpLabel\n%v = OpLoad %P %g\n%d = OpCompositeExtract %p %v 2 1\nOpReturn\n"
     "OpFunctionEnd\n%main = OpFunction %void None %fn\n%l = OpLabel\nOpReturn\nOpFunctionEnd", set()),
    # A nested struct carried round a loop, whose head names it before it is loaded.
    ("%no = OpUndef %S\n%bool = OpTypeBool\n%yes = OpConstantTrue %bool\n%main = OpFunction %void None %fn\n%l = OpLabel\n"
     "OpBranch %head\n%head = OpLabel\n%s = OpPhi %S %no %l %next %more\nOpLoopMerge %end %more None\n"
     "OpBranchConditional %yes %more %end\n%more = OpLabel\n%a = OpAccessChain %toS %g %1\n%next = OpLoad %S %a\n"
     "OpBranch %head\n%end = OpLabel\n%c = OpCompositeExtract %p %s 0\nOpReturn\nOpFunctionEnd", {8, 16}),
    # Loaded whole and never looked into.
    ("%main = OpFunction %void None %fn\n%l = OpLabel\n%v = OpLoad %P %g\nOpReturn\nOpFunctionEnd", set()),
])
def test_what_a_loaded_struct_of_the_block_is_read_for(tmp_path, body, read):
    assert shaderc.spirv_read_pointers(spirv_of(tmp_path, body)) == {"main": read}


def test_a_pointer_that_the_code_reads_where_the_reflection_has_none_is_refused(tmp_path, monkeypatch):
    src = tmp_path / "mod.slang"
    src.write_text(POINTERS)
    held = shaderc.gpu_block_pointers
    monkeypatch.setattr(shaderc, "gpu_block_pointers", lambda *a: [p for p in held(*a) if p["name"] != "far"])
    with pytest.raises(shaderc.ShaderError, match=r"csFar reads pointers at bytes \[80\]"):
        shaderc.compile_gpu_module(src, tmp_path / "out", "ns", [str(GPU_MODULES)], SLANGC, SPIRV_VAL, None, False, "cat")


# Relaxed math on Metal: two entries that share `both`, `carried` and `inlined` exact by their `precise`, `far` reached from the
# marked one alone, and a marked entry's own division.
MODES = """
import palladion.gpu.push;
struct P { float* data; uint n; };
[[vk::push_constant]] ConstantBuffer<P> gP;
float both(float a, float b) { return a / b; }
float under(float a, float b) { return a / b; }
struct Two { float high, low; float carried(float x) { precise float q = high / x; return q + under(low, x); } };
[ForceInline] float inlined(float a, float b) { precise float q = a / b; return q; }
float holds(float a, float b) { return inlined(a, b) + b / a; }
float far(float a, float b) { return a / b; }
%s
[shader("compute")] [numthreads(8, 1, 1)] void csMarked(uint3 i : SV_DispatchThreadID) {
    const float a = gP.data[i.x], b = gP.data[i.x + 1];
    Two t; t.high = a; t.low = b;
    gP.data[i.x] = both(a, b) + t.carried(b) + holds(a, b) + far(a, b) + a / b;
}
[shader("compute")] [numthreads(8, 1, 1)] void csBare(uint3 i : SV_DispatchThreadID) { gP.data[i.x] = both(gP.data[i.x], 3); }
"""


def modes_of(metal: str) -> dict[str, bool]:
    """Each function of a Metal text, and whether it stands in relaxed math, by the pragmas before it."""
    out, relaxed, off = {}, False, metal.startswith(shaderc.METAL_CONTRACT_OFF)
    first_off = off
    at = 0
    for name, _, begin, end in shaderc.slang_functions(metal):
        for line in re.findall(r"^#pragma .*$", metal[at:begin], re.M):
            if "math_mode" in line:
                relaxed, off, ordered = "relaxed" in line, False, "relaxed" not in line
            off = off or line == "#pragma METAL fp contract(off)"
            if line == "#pragma clang fp reassociate(off)":
                ordered = True
        assert not relaxed or (off and ordered), f"{name}: relaxed, and sums may be reordered or fused"
        assert relaxed or off == first_off, f"{name}: safe, with another contraction than its module's"
        out[re.sub(r"_\d+$", "", name)] = relaxed
        at = end
    assert "math_mode" not in metal[at:] or metal[at:].count("math_mode(safe)") == 1
    return out


@pytest.mark.parametrize("no_contract", [False, True])
def test_only_what_marked_entries_alone_reach_is_relaxed(tmp_path, no_contract):
    out, cpp = gpu_compile(tmp_path, MODES % "[RelaxedMath]", no_contract=no_contract)
    text = (out / "mod.metal").read_text()
    assert modes_of(text) == {"both": False, "under": False, "Two_carried": False, "holds": False, "far": True,
                              "csMarked": True, "csBare": False}
    assert re.search(r'"csMarked", .*\}, false, true\},', cpp) and re.search(r'"csBare", .*\}\}?\},\n', cpp)
    assert not re.search(r'"csBare", .*true\},', cpp)
    marked_spirv = (out / "mod.spv").read_bytes()
    out, cpp = gpu_compile(tmp_path, MODES % "", name="bare", no_contract=no_contract)
    assert "math_mode" not in (out / "bare.metal").read_text() and ", true}," not in cpp
    assert (out / "bare.spv").read_bytes() == marked_spirv, "the mark reached the SPIR-V"


def test_a_precise_is_relaxed_only_where_the_mark_names_its_function(tmp_path):
    out, _ = gpu_compile(tmp_path, MODES % '[RelaxedMathWhere("holds", "far")]')
    modes = modes_of((out / "mod.metal").read_text())
    assert not modes["far"], "the mark keeps it safe"
    assert modes["holds"] and modes["csMarked"] and not modes["Two_carried"] and not modes["under"]


@pytest.mark.parametrize("text, told", [
    (MODES % '[RelaxedMathWhere("far", "")]', "names 'far', and no function of that name has a `precise`"),
    (MODES % '[RelaxedMathWhere("", "hold")]', "keeps 'hold' safe, and the module's MSL has no function"),
    ((MODES % "[RelaxedMath]").replace("far(a, b) + a / b", "far(a, b) + inlined(a, b)"), "'csMarked' .* `precise` in its own code"),
])
def test_a_mark_that_does_not_do_what_it_says_is_refused(tmp_path, text, told):
    with pytest.raises(shaderc.ShaderError, match=told):
        gpu_compile(tmp_path, text)


def test_a_mode_does_not_part_a_template_from_its_function():
    fence = "template<typename T>\nvoid fence_0(T t)\n{\n    t.fence();\n}\n\n"
    text = fence + "[[kernel]] void csMain(texture2d<float> t [[texture(0)]])\n{\n    fence_0(t);\n}\n"
    made = shaderc.relax_msl("mod", text, {"csMain": (set(), set())}, set(), "", False)
    assert made == shaderc.METAL_RELAXED + text + shaderc.METAL_SAFE


def test_a_library_built_as_written_has_no_relaxed_entry(tmp_path):
    with pytest.raises(shaderc.ShaderError, match="AS_WRITTEN"):
        gpu_compile(tmp_path, MODES % "[RelaxedMath]", as_written=True)


@pytest.mark.skipif(sys.platform != "darwin" or not shutil.which("xcrun"), reason="needs Apple's Metal compiler")
@pytest.mark.parametrize("no_contract", [False, True])
def test_apples_compiler_takes_each_function_by_its_mode(tmp_path, no_contract):
    """The flags on each function's arithmetic, compiled as the device compiles a module (device_mtl.mm)."""
    ir = {}
    for name, mark in (("mod", "[RelaxedMath]"), ("bare", "")):
        out, _ = gpu_compile(tmp_path, MODES % mark, name=name, no_contract=no_contract)
        cmd = ["xcrun", "metal", "-std=metal3.0", "-fmetal-math-mode=safe", "-S", "-emit-llvm", "-o", str(tmp_path / f"{name}.ll"),
               str(out / f"{name}.metal")]  # without -fpreserve-invariance, which would keep the order of sums by itself
        done = subprocess.run(cmd, capture_output=True, text=True)
        if "unable to find utility" in done.stderr or "missing Metal Toolchain" in done.stderr:
            pytest.skip("no Metal toolchain")
        assert done.returncode == 0, done.stderr
        ir[name] = {re.sub(r"_\d+\w*$", "", re.sub(r"^_Z\d+", "", m[1])): re.findall(r"= f(?:add|sub|mul|div)(.*?) float", m[2])
                    for m in re.finditer(r'^define .*?@(\w+)\((.*?)^\}', (tmp_path / f"{name}.ll").read_text(), re.M | re.S)}
    assert ir["mod"]["far"] == [" nsz arcp afn"]
    assert " nsz arcp afn" in ir["mod"]["csMarked"] and set(ir["mod"]["csMarked"]) <= {"", " nsz arcp afn"}
    for safe in ("both", "under", "Two_carried", "holds", "csBare"):
        assert ir["mod"][safe] == ir["bare"][safe] and not any(ir["mod"][safe]), safe
