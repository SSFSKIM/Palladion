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
    shaderc.compile_gpu_module(src, out, ns, [], SLANGC, SPIRV_VAL, str(tmp_path / f"{name}.d"), no_contract,
                               "cat",  # in place of pld-pack, whose work cpp/gpu/tests/packed_module_test.cpp checks
                               as_written)
    return out, (out / f"{name}.gen.cpp").read_text()


def entries_of(cpp: str) -> list[tuple]:
    return [(m.group(1), m.group(2), tuple(int(x) for x in m.group(3).split(", ")), int(m.group(4)), int(m.group(5), 16),
             int(m.group(6)))
            for m in re.finditer(r'\{"(\w+)", EntryStage::(\w+), \{([\d, ]+)\}, (\d+), 0x([0-9a-f]+)u, (\d+)u\}', cpp)]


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
    assert "m->noContract = true;" in cpp and "#pragma METAL fp contract(off)" in cpp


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
    assert '{"fsAdd", EntryStage::Fragment, {1, 1, 1}, 1, 0x2u, 16u, true},' in cpp
    assert '{"tkFold", EntryStage::Tile, {1, 1, 1}, 1, 0x2u, 16u, true},' in cpp
    assert [e[0] for e in entries_of(cpp)] == ["csOther", "vsMain"]  # the others' lines say metalOnly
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
}
""")
