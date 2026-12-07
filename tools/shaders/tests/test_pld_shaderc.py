"""Tests of the shader toolchain (tools/shaders/pld_shaderc.py) against the pinned slangc and the SDK's SPIR-V tools.

Run through ctest (pld_shader_toolchain_test), inside tools/env, where slangc and spirv-* are on PATH.
"""
from __future__ import annotations

import importlib.util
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
pytestmark = pytest.mark.skipif(not (SLANGC and SPIRV_VAL and SPIRV_DIS), reason="needs tools/env (slangc, spirv-*)")

TWO_BLOCKS = """
struct Frame { float4x4 viewProj; uint4 size; };
struct FrameParams {
    ConstantBuffer<Frame> u;
    StructuredBuffer<float4> draws;
};
ParameterBlock<FrameParams> gFrame;
struct PassParams {
    Texture2DMS<float4> color;
    RWTexture2D<float4> image;
    RWStructuredBuffer<uint> counts;
    Texture2D<float4> lut;
    SamplerState lutSampler;
};
ParameterBlock<PassParams> gPass;

struct VOut { float4 pos : SV_Position; nointerpolation uint id : ID; };
[shader("vertex")]
VOut vsMain(uint vid : SV_VulkanVertexID) {
    VOut o;
    o.pos = mul(gFrame.u.viewProj, gFrame.draws[vid]);
    o.id = vid;
    return o;
}
[shader("fragment")]
float4 fsMain(VOut i) : SV_Target0 {
    InterlockedAdd(gPass.counts[i.id], 1u);
    return gPass.lut.Sample(gPass.lutSampler, i.pos.xy);
}
[shader("compute")]
[numthreads(8, 4, 1)]
void csMain(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gFrame.u.size.x) return;
    gPass.image[t.xy] = gPass.color.Load(int2(t.xy), 0);
}
"""


def compile_src(tmp_path: Path, text: str, name: str = "mod") -> tuple[Path, str]:
    src = tmp_path / f"{name}.slang"
    src.write_text(text)
    out = tmp_path / "out"
    shaderc.compile_module(src, out, "test::shaders", [], SLANGC, SPIRV_VAL, str(tmp_path / "dep.d"))
    return out, (out / f"{name}.gen.cpp").read_text()


def disassemble(spv: Path) -> str:
    return subprocess.run([SPIRV_DIS, "--no-color", str(spv)], capture_output=True, text=True, check=True).stdout


def test_layouts_types_visibility_and_threads_come_from_reflection(tmp_path):
    out, cpp = compile_src(tmp_path, TWO_BLOCKS)
    # Group 0: the uniform is read by the vertex and compute entries, the draw table by the vertex entry only.
    assert "{0, uint32_t(kStageVertex | kStageCompute), BindingType::UniformBuffer, false},  // u" in cpp
    assert "{1, uint32_t(kStageVertex), BindingType::StorageBufferReadOnly, false},  // draws" in cpp
    # Group 1: field order is binding order; writable resources are writes; the multisampled texture is flagged.
    assert "{0, uint32_t(kStageCompute), BindingType::Texture, true},  // color" in cpp
    assert "{1, uint32_t(kStageCompute), BindingType::StorageTexture, false},  // image" in cpp
    assert "{2, uint32_t(kStageFragment), BindingType::StorageBuffer, false},  // counts" in cpp
    assert "{3, uint32_t(kStageFragment), BindingType::Texture, false},  // lut" in cpp
    assert "{4, uint32_t(kStageFragment), BindingType::Sampler, false},  // lutSampler" in cpp
    assert '{"gFrame", "FrameParams", kGroup0}' in cpp and '{"gPass", "PassParams", kGroup1}' in cpp
    assert '{"csMain", kStageCompute, {8, 4, 1}}' in cpp
    assert '{"vsMain", kStageVertex, {1, 1, 1}}' in cpp and '{"fsMain", kStageFragment, {1, 1, 1}}' in cpp
    # Both payloads are embedded, and the dependency file names the generated source and the module.
    assert "kSpirv[]" in cpp and "kMsl[]" in cpp and "[[fragment]]" in cpp
    assert (tmp_path / "dep.d").read_text().startswith(f"{out / 'mod.gen.cpp'}: ")
    assert "mod.slang" in (tmp_path / "dep.d").read_text()


def test_a_regenerated_source_is_rewritten_only_when_it_changes(tmp_path):
    out, _ = compile_src(tmp_path, TWO_BLOCKS)
    gen = out / "mod.gen.cpp"
    first = gen.stat().st_mtime_ns
    compile_src(tmp_path, TWO_BLOCKS)
    assert gen.stat().st_mtime_ns == first


@pytest.mark.parametrize("decl, message", [
    ("struct P { float4 plain; Texture2D<float4> t; };\nParameterBlock<P> gP;", "must be a resource"),
    ("Texture2D<float4> gLoose;", "is not a ParameterBlock"),
    ("struct P { Texture2D<float4> t[3]; };\nParameterBlock<P> gP;", "array bindings"),
    ("struct P { TextureCube<float4> t; };\nParameterBlock<P> gP;", "not supported yet"),
])
def test_modules_that_break_the_binding_rules_are_refused(tmp_path, decl, message):
    body = '[shader("compute")]\n[numthreads(1, 1, 1)]\nvoid cs(uint3 t : SV_DispatchThreadID) {}\n'
    with pytest.raises(shaderc.ShaderError, match=message):
        compile_src(tmp_path, decl + "\n" + body)


def test_entry_point_uniform_parameters_are_refused(tmp_path):
    text = '[shader("compute")]\n[numthreads(1, 1, 1)]\nvoid cs(uint3 t : SV_DispatchThreadID, uniform float k) {}\n'
    with pytest.raises(shaderc.ShaderError, match="uniform parameter"):
        compile_src(tmp_path, text)


PDC = """
struct P { RWStructuredBuffer<uint> out; };
ParameterBlock<P> gP;
//! patch fsCover post_depth_coverage
[shader("fragment")]
[earlydepthstencil]
float4 fsCover(float4 pos : SV_Position, uint cov : SV_Coverage) : SV_Target0 {
    InterlockedOr(gP.out[0], cov);
    return float4(1.0);
}
[shader("fragment")]
float4 fsPlain(float4 pos : SV_Position, uint cov : SV_Coverage) : SV_Target0 { return float4(float(cov)); }
"""


def test_post_depth_coverage_patches_one_entry_on_both_targets(tmp_path):
    out, cpp = compile_src(tmp_path, PDC)
    dis = disassemble(out / "mod.spv")
    assert "OpCapability SampleMaskPostDepthCoverage" in dis
    assert 'OpExtension "SPV_KHR_post_depth_coverage"' in dis
    modes = re.findall(r"OpExecutionMode %(\w+) PostDepthCoverage", dis)
    assert modes == ["fsCover"]
    msl = (out / "mod.metal").read_text()
    cover = next(l for l in msl.splitlines() if " fsCover(" in l)
    plain = next(l for l in msl.splitlines() if " fsPlain(" in l)
    assert "[[sample_mask, post_depth_coverage]]" in cover
    assert "post_depth_coverage" not in plain
    assert "post_depth_coverage" in cpp  # the embedded MSL is the patched text


INTERLOCK = """
//! targets spirv
struct P { RWStructuredBuffer<uint> io; };
ParameterBlock<P> gP;
//! patch fsInterlock sample_interlock
//! patch gP.io coherent
[shader("fragment")]
float4 fsInterlock(float4 pos : SV_Position) : SV_Target0 {
    uint k = uint(pos.x);
    beginInvocationInterlock();
    gP.io[k] = gP.io[k] * 3u + 1u;
    endInvocationInterlock();
    return float4(1.0);
}
"""


def test_spirv_only_module_with_interlock_and_coherent_patches(tmp_path):
    out, cpp = compile_src(tmp_path, INTERLOCK)
    dis = disassemble(out / "mod.spv")
    assert re.search(r"OpExecutionMode %fsInterlock SampleInterlockOrderedEXT", dis)
    assert "PixelInterlockOrderedEXT" not in dis
    assert "OpCapability FragmentShaderSampleInterlockEXT" in dis
    assert re.search(r"OpDecorate %gP_io Coherent", dis)
    assert (out / "mod.metal").read_text() == ""
    assert 'std::string_view(kMsl, sizeof kMsl - 1)' in cpp


ROV = """
struct P { RWStructuredBuffer<uint> plain; RasterizerOrderedStructuredBuffer<uint> rov; };
ParameterBlock<P> gP;
//! patch gP.rov raster_order_group
[shader("fragment")]
float4 fsRov(float4 pos : SV_Position) : SV_Target0 {
    uint k = uint(pos.x);
    gP.rov[k] = gP.rov[k] + 1u;
    gP.plain[k] = 1u;
    return float4(1.0);
}
"""


def test_raster_order_group_patches_the_argument_buffer_member(tmp_path):
    out, cpp = compile_src(tmp_path, ROV)
    assert "{1, uint32_t(kStageFragment), BindingType::StorageBuffer, false},  // rov" in cpp
    msl = (out / "mod.metal").read_text()
    assert re.search(r"rov_\d+ \[\[raster_order_group\(0\)\]\];", msl)
    assert not re.search(r"plain_\d+ \[\[raster_order_group", msl)


def test_targets_must_include_spirv(tmp_path):
    with pytest.raises(shaderc.ShaderError, match="targets"):
        compile_src(tmp_path, "//! targets metal\n" + ROV)


def test_unknown_or_misplaced_patches_are_refused(tmp_path):
    with pytest.raises(shaderc.ShaderError, match="unknown patch"):
        compile_src(tmp_path, PDC.replace("post_depth_coverage\n", "wobble\n", 1))
    with pytest.raises(shaderc.ShaderError, match="names a binding"):
        compile_src(tmp_path, PDC.replace("//! patch fsCover post_depth_coverage", "//! patch fsCover coherent"))
    with pytest.raises(shaderc.ShaderError, match="does not have"):
        compile_src(tmp_path, PDC.replace("//! patch fsCover", "//! patch fsMissing"))


def test_header_declares_every_module(tmp_path):
    out = tmp_path / "x.h"
    assert shaderc.main(["header", "--out", str(out), "--namespace", "a::b", "one", "two"]) == 0
    text = out.read_text()
    assert "namespace a::b {" in text
    assert "const palladion::rhi::ShaderSource& one();" in text and "ShaderSource& two();" in text
