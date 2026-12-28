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
    assert "{0, uint32_t(kStageVertex | kStageCompute), BindingType::UniformBuffer, false, TextureDimension::D2, 0},  // u" in cpp
    assert "{1, uint32_t(kStageVertex), BindingType::StorageBufferReadOnly, false, TextureDimension::D2, 0},  // draws" in cpp
    # Group 1: field order is binding order; writable resources are writes; the multisampled texture is flagged.
    assert "{0, uint32_t(kStageCompute), BindingType::Texture, true, TextureDimension::D2, 0},  // color" in cpp
    assert "{1, uint32_t(kStageCompute), BindingType::StorageTexture, false, TextureDimension::D2, 0},  // image" in cpp
    assert "{2, uint32_t(kStageFragment), BindingType::StorageBuffer, false, TextureDimension::D2, 0},  // counts" in cpp
    assert "{3, uint32_t(kStageFragment), BindingType::Texture, false, TextureDimension::D2, 0},  // lut" in cpp
    assert "{4, uint32_t(kStageFragment), BindingType::Sampler, false, TextureDimension::D2, 0},  // lutSampler" in cpp
    assert '{"gFrame", "FrameParams", kGroup0}' in cpp and '{"gPass", "PassParams", kGroup1}' in cpp
    # The last field is the groups each entry point's Metal code declares (a mask): Slang gives every entry function
    # every ParameterBlock of its module, used or not.
    assert '{"csMain", kStageCompute, {8, 4, 1}, std::span<const ShaderBindingUse>(kUses2, 3), 0x3u}' in cpp
    assert '{"vsMain", kStageVertex, {1, 1, 1}, std::span<const ShaderBindingUse>(kUses0, 2), 0x3u}' in cpp
    assert '{"fsMain", kStageFragment, {1, 1, 1}, std::span<const ShaderBindingUse>(kUses1, 3), 0x3u}' in cpp
    # Each entry point lists exactly the bindings it touches, with their kind (checked at pipeline creation).
    uses = re.search(r"const ShaderBindingUse kUses2\[\] = \{\n(.*?)\n\};", cpp, re.S).group(1)
    assert uses.split("\n") == ["    {0, 0, BindingType::UniformBuffer, false, TextureDimension::D2, 0},",
                                 "    {1, 0, BindingType::Texture, true, TextureDimension::D2, 0},",
                                 "    {1, 1, BindingType::StorageTexture, false, TextureDimension::D2, 0},"]
    # Both payloads are embedded, and the dependency file names the generated source and the module.
    assert "kSpirv[]" in cpp and "kMsl[]" in cpp and "[[fragment]]" in cpp
    assert (tmp_path / "dep.d").read_text().startswith(f"{out / 'mod.gen.cpp'}: ")
    assert "mod.slang" in (tmp_path / "dep.d").read_text()


def test_the_groups_each_metal_route_declares_are_read_from_its_entry_function(tmp_path):
    out, cpp = compile_src(tmp_path, TWO_BLOCKS)
    groups = [{"block": "gFrame"}, {"block": "gPass"}]
    # Slang's MSL: one text for the module, every entry function taking both blocks.
    msl = (out / "mod.metal").read_text()
    for e in ("vsMain", "fsMain", "csMain"):
        assert shaderc.metal_declared_groups("mod", msl, e, groups) == {0, 1}, e
    # SPIRV-Cross's MSL: one text per entry point, each set's argument buffer a parameter.
    for i, e in enumerate(("vsMain", "fsMain", "csMain")):
        cross = re.search(r'const char kCross%d\[\] =\n(.*?)\)pldmsl";\n' % i, cpp, re.S).group(1)
        assert shaderc.metal_declared_groups("mod", cross, e, groups, cross=True) == {0, 1}, e
    # What is read is the entry function's own parameter list, not other functions' nor the module's blocks.
    slang_text = """
[[kernel]] void other(A_0 constant* gA_0 [[buffer(0)]], B_0 constant* gB_0 [[buffer(1)]])
{
}
[[fragment]] [[early_fragment_tests]]
pixelOutput_0 fsOne(float4 pos_0 [[position]], B_0 constant* gB_1 [[buffer(1)]])
{
}
"""
    assert shaderc.metal_declared_groups("m", slang_text, "fsOne", groups) == {1}
    assert shaderc.metal_declared_groups("m", slang_text, "other", groups) == {0, 1}
    cross_text = """
[[ early_fragment_tests ]] fragment main0_out fsOne(main0_in in [[stage_in]], constant spvDescriptorSetBuffer1& spvDescriptorSet1 [[buffer(1)]])
{
}
"""
    assert shaderc.metal_declared_groups("m", cross_text, "fsOne", groups, cross=True) == {1}
    # A buffer that is no ParameterBlock's, or an entry function not found, is a toolchain defect: refused.
    with pytest.raises(shaderc.ShaderError, match="Metal buffer 1"):
        shaderc.metal_declared_groups("m", slang_text, "fsOne", groups[:1])
    with pytest.raises(shaderc.ShaderError, match="no entry function 'fsTwo'"):
        shaderc.metal_declared_groups("m", slang_text, "fsTwo", groups)


ATTRIBUTE_NAMED = """
struct A { RWStructuredBuffer<uint> a; };
ParameterBlock<A> gA;
[shader("compute")][numthreads(1, 1, 1)] void csUse(uint3 t : SV_DispatchThreadID) { gA.a[0] = 1u; }
[shader("fragment")] float4 buffer(float4 pos : SV_Position) : SV_Target0 { return float4(1.0); }
"""


def test_an_entry_named_like_an_attribute_is_read_from_its_own_signature(tmp_path):
    # `buffer` also appears inside csUse's parameter list as `[[buffer(0)]]`: the entry function is the identifier
    # before a signature's parameter list, never a token inside one.
    with pytest.raises(shaderc.ShaderError):  # SPIRV-Cross renames `buffer` (below)
        compile_src(tmp_path, ATTRIBUTE_NAMED)
    msl = (tmp_path / "out" / "mod.metal").read_text()  # Slang's MSL, written before the SPIRV-Cross route runs
    assert shaderc.metal_declared_groups("mod", msl, "buffer", [{"block": "gA"}]) == {0}
    assert shaderc.metal_declared_groups("mod", msl, "csUse", [{"block": "gA"}]) == {0}
    cross = "fragment _buffer_out _buffer(constant spvDescriptorSetBuffer0& spvDescriptorSet0 [[buffer(0)]])\n{\n}\n"
    with pytest.raises(shaderc.ShaderError, match="no entry function"):
        shaderc.metal_declared_groups("mod", "struct S {};\n", "buffer", [{"block": "gA"}], cross=True)
    with pytest.raises(shaderc.ShaderError, match="SPIRV-Cross named entry point 'fsTwo''s function '_buffer'"):
        shaderc.metal_declared_groups("mod", cross, "fsTwo", [{"block": "gA"}], cross=True)


def test_an_entry_name_spirv_cross_renames_is_refused(tmp_path):
    # SPIRV-Cross names `buffer`'s function `_buffer` (a name MSL reserves), and the Metal backend looks a function up
    # by its entry point's name: on that route the pipeline could not be made.
    with pytest.raises(shaderc.ShaderError, match="SPIRV-Cross named entry point 'buffer''s function '_buffer'"):
        compile_src(tmp_path, ATTRIBUTE_NAMED)


ONE_UNUSED = """
struct S { StructuredBuffer<float4> pos; };
struct B { RWStructuredBuffer<uint> out; };
ParameterBlock<S> gScene;
ParameterBlock<B> gBuild;
struct VOut { float4 pos : SV_Position; };
[shader("vertex")]
VOut vsMesh(uint vid : SV_VulkanVertexID) { VOut o; o.pos = gScene.pos[vid]; return o; }
[shader("fragment")]
float4 fsBuild(VOut i) : SV_Target0 { InterlockedAdd(gBuild.out[0], 1u); return gScene.pos[0]; }
"""


def test_declared_but_unused_groups_are_reported_without_failing(tmp_path, capsys):
    # vsMesh's Metal code takes gBuild, which it never reads: correct code (its pipeline binds the group), reported.
    out, cpp = compile_src(tmp_path, ONE_UNUSED)
    assert '{"vsMesh", kStageVertex, {1, 1, 1}, std::span<const ShaderBindingUse>(kUses0, 1), 0x3u}' in cpp
    assert '{"fsBuild", kStageFragment, {1, 1, 1}, std::span<const ShaderBindingUse>(kUses1, 2), 0x3u}' in cpp
    err = capsys.readouterr().err
    assert err.count("declared on Metal but unused") == 1, err
    assert "vsMesh: group 1 (gBuild)" in err and "fsBuild" not in err
    # A module whose entry points use every group they declare reports nothing; neither does a SPIR-V-only module.
    compile_src(tmp_path, ONE_UNUSED.replace("o.pos = gScene.pos[vid];", "o.pos = gScene.pos[vid + gBuild.out[0]];"),
                name="all_used")
    out, cpp = compile_src(tmp_path, "//! targets spirv\n" + ONE_UNUSED, name="spirv_only")
    assert "declared on Metal" not in capsys.readouterr().err
    assert '{"vsMesh", kStageVertex, {1, 1, 1}, std::span<const ShaderBindingUse>(kUses0, 1), 0x0u}' in cpp


def make_tokens(text: str) -> list[str]:
    """A Makefile rule's words as make reads them: backslash-newline joins lines, a backslash escapes a space."""
    text = text.replace("\\\n", " ")
    return [re.sub(r"\\(.)", r"\1", t).replace("$$", "$") for t in re.findall(r"(?:\\.|[^\s\\])+", text)]


@pytest.mark.parametrize("dirname", ["dir with space", "$gpu dir"])
def test_the_dependency_file_keeps_paths_with_spaces_and_dollars(tmp_path, dirname):
    root = tmp_path / dirname
    (root / "inc dir").mkdir(parents=True)
    (root / "inc dir" / "helper.slang").write_text("uint twice(uint x) { return x * 2; }\n")
    src = root / "mod.slang"
    src.write_text('#include "inc dir/helper.slang"\n'
                   "struct P { RWStructuredBuffer<uint> o; };\nParameterBlock<P> gP;\n"
                   + CS_BODY % "gP.o[0] = twice(3);")
    out = root / "out"
    dep = root / "dep.d"
    shaderc.compile_module(src, out, "test::shaders", [], SLANGC, SPIRV_VAL, str(dep))
    text = dep.read_text()
    assert ("$$gpu" in text) == ("$" in dirname) and "$$$" not in text  # make reads $$ as one $
    words = make_tokens(text)
    assert words[0] == f"{out / 'mod.gen.cpp'}:"
    assert str((root / "inc dir" / "helper.slang").resolve()) in words[1:]
    assert str(src.resolve()) in words[1:]


def test_a_regenerated_source_is_rewritten_only_when_it_changes(tmp_path):
    out, _ = compile_src(tmp_path, TWO_BLOCKS)
    gen = out / "mod.gen.cpp"
    first = gen.stat().st_mtime_ns
    compile_src(tmp_path, TWO_BLOCKS)
    assert gen.stat().st_mtime_ns == first


@pytest.mark.parametrize("decl, message", [
    ("struct P { float4 plain; Texture2D<float4> t; };\nParameterBlock<P> gP;", "must be a resource"),
    ("Texture2D<float4> gLoose;", "is not a ParameterBlock"),
    ("struct P { RWTexture2D<float4> t[3]; };\nParameterBlock<P> gP;", "read-only resources"),
    ("struct P { RWStructuredBuffer<uint> b[2]; };\nParameterBlock<P> gP;", "read-only resources"),
    ("struct P { Texture2DMS<float4> t[2]; };\nParameterBlock<P> gP;", "read-only resources"),
    ("struct P { TextureCubeArray<float4> t; };\nParameterBlock<P> gP;", "not supported"),
    ("struct P { Texture3D<float4> t; };\nParameterBlock<P> gP;", "not supported"),
])
def test_modules_that_break_the_binding_rules_are_refused(tmp_path, decl, message):
    body = '[shader("compute")]\n[numthreads(1, 1, 1)]\nvoid cs(uint3 t : SV_DispatchThreadID) {}\n'
    with pytest.raises(shaderc.ShaderError, match=message):
        compile_src(tmp_path, decl + "\n" + body)


CS_BODY = '[shader("compute")]\n[numthreads(1, 1, 1)]\nvoid cs(uint3 t : SV_DispatchThreadID) { %s }\n'


@pytest.mark.parametrize("payload, use, where", [
    # A float3 followed by a scalar: the scalar sits at byte 12 in SPIR-V and 16 in a Metal constant buffer.
    ("struct T { float3 position; float weight; };\nstruct P { ConstantBuffer<T> u; RWStructuredBuffer<float> o; };",
     "gP.o[0] = gP.u.weight;", "gP.u.weight"),
    # A scalar then a float3 in a storage buffer: std430 aligns the float3 to 16, Metal packs it at 4.
    ("struct T { float a; float3 b; };\nstruct P { StructuredBuffer<T> s; RWStructuredBuffer<float> o; };",
     "gP.o[0] = gP.s[0].b.x;", "gP.s.b"),
    # A structured buffer of float3: records 16 bytes apart in SPIR-V, 12 in MSL (packed_float3).
    ("struct P { StructuredBuffer<float3> v; RWStructuredBuffer<float> o; };",
     "gP.o[0] = gP.v[1].y;", "gP.v: record stride 16 in SPIR-V but 12 in MSL"),
    # The same, as a resource table: each element's payload is checked.
    ("struct P { StructuredBuffer<float3> v[2]; RWStructuredBuffer<float> o; };",
     "gP.o[0] = gP.v[1][1].y;", "gP.v: record stride 16 in SPIR-V but 12 in MSL"),
    # A uniform array of scalars: 16-byte stride in SPIR-V, 4 in MSL.
    ("struct T { float k[4]; };\nstruct P { ConstantBuffer<T> u; RWStructuredBuffer<float> o; };",
     "gP.o[0] = gP.u.k[1];", "gP.u.k"),
])
def test_payloads_whose_layouts_differ_between_backends_are_refused(tmp_path, payload, use, where):
    with pytest.raises(shaderc.ShaderError, match=re.escape(where)):
        compile_src(tmp_path, payload + "\nParameterBlock<P> gP;\n" + CS_BODY % use)


def test_mixed_width_payloads_with_one_layout_are_accepted(tmp_path):
    text = ("struct T { float4 a; float2 b; uint c; float d; uint2 e; float2 f; int4 g; float3 h; float i; };\n"
            "struct P { ConstantBuffer<T> u; StructuredBuffer<T> s; RWStructuredBuffer<float> o; };\n"
            "ParameterBlock<P> gP;\n" + CS_BODY % "gP.o[0] = gP.u.d + gP.s[0].i;")
    with pytest.raises(shaderc.ShaderError, match=re.escape("gP.u.i")):
        compile_src(tmp_path, text)  # the float3 still breaks the constant buffer
    compile_src(tmp_path, text.replace("float3 h; float i;", "float4 h;").replace("gP.s[0].i", "gP.s[0].h.w"))
    # The packed 3-vector the header names: a struct of three scalars is 12 bytes apart on both backends.
    compile_src(tmp_path, "struct P3 { float x, y, z; };\n"
                "struct P { StructuredBuffer<P3> v; RWStructuredBuffer<float> o; };\n"
                "ParameterBlock<P> gP;\n" + CS_BODY % "gP.o[0] = gP.v[1].y;")


def test_generated_code_and_diagnostics_name_no_local_directory(tmp_path):
    out, cpp = compile_src(tmp_path, TWO_BLOCKS)
    assert str(tmp_path) not in cpp and str(Path.home()) not in cpp
    assert '#line' in cpp and '"mod.slang"' in cpp
    with pytest.raises(shaderc.ShaderError) as e:
        compile_src(tmp_path, "this is not slang", name="bad")
    assert str(tmp_path) not in str(e.value) and "bad.slang" in str(e.value)


DIVERGENT = """
struct A { RWStructuredBuffer<uint> a; StructuredBuffer<uint> b; };
struct B { RWStructuredBuffer<uint> c; };
ParameterBlock<A> gA;
ParameterBlock<B> gB;
uint readIt() {
    __target_switch {
    case metal: return gB.c[0];
    default: return gA.b[0];
    }
}
[shader("compute")][numthreads(1, 1, 1)] void cs1(uint3 t : SV_DispatchThreadID) { gA.a[0] = readIt(); }
[shader("compute")][numthreads(1, 1, 1)] void cs2(uint3 t : SV_DispatchThreadID) { gA.a[1] = gB.c[1]; }
"""


def test_entry_points_whose_resource_use_differs_by_target_are_refused(tmp_path):
    # cs1 reaches gB only on Metal: the uses generated from SPIR-V would let a dispatch leave gB unset there.
    with pytest.raises(shaderc.ShaderError, match=re.escape("'cs1' touches ParameterBlock group(s) [0] on SPIR-V but [0, 1] on Metal")):
        compile_src(tmp_path, DIVERGENT)
    # Without the divergence, both entries pass, each checked against its own Metal compile.
    compile_src(tmp_path, DIVERGENT.replace("case metal: return gB.c[0];\n", ""))


def test_a_relative_output_directory_is_accepted(tmp_path, monkeypatch):
    (tmp_path / "mod.slang").write_text(TWO_BLOCKS)
    monkeypatch.chdir(tmp_path)
    shaderc.compile_module(Path("mod.slang"), Path("out"), "test::shaders", [], SLANGC, SPIRV_VAL, None)
    assert (tmp_path / "out" / "mod.gen.cpp").exists()
    assert sorted(p.name for p in (tmp_path / "out").iterdir() if p.name.startswith("entry.")) == []


def test_modules_sharing_an_entry_name_compile_concurrently_into_one_directory(tmp_path):
    # The build runs one compile per module into a shared output directory: per-entry scratch must not collide.
    import concurrent.futures
    out = tmp_path / "out"
    srcs = []
    for i in range(6):
        srcs.append(tmp_path / f"mod{i}.slang")
        srcs[-1].write_text(TWO_BLOCKS)
    with concurrent.futures.ThreadPoolExecutor(len(srcs)) as pool:
        for f in [pool.submit(shaderc.compile_module, src, out, "test::shaders", [], SLANGC, SPIRV_VAL, None)
                  for src in srcs]:
            f.result()
    assert all((out / f"mod{i}.gen.cpp").exists() for i in range(len(srcs)))
    assert not [p.name for p in out.iterdir() if "entry" in p.name]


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
    assert "{1, uint32_t(kStageFragment), BindingType::StorageBuffer, false, TextureDimension::D2, 0},  // rov" in cpp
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


TABLES = """
struct P {
    Texture2DArray<float4> layers;
    TextureCube<float4> sky;
    Texture2D<float> shadow;
    SamplerComparisonState shadowCmp;
    SamplerState lin;
    Texture2D<float4> table[4];
    RWTexture2DArray<float4> outLayers;
    StructuredBuffer<float4> bufs[2];
    RWTexture2D<float4> image;
};
ParameterBlock<P> gP;
[shader("compute")]
[numthreads(8, 8, 1)]
void cs(uint3 t : SV_DispatchThreadID) {
    float2 uv = (float2(t.xy) + 0.5) / 16.0;
    float4 a = gP.layers.SampleLevel(gP.lin, float3(uv, 1), 0);
    float4 c = gP.sky.SampleLevel(gP.lin, float3(uv, 1), 2);
    float s = gP.shadow.SampleCmpLevelZero(gP.shadowCmp, uv, 0.5);
    float4 x = gP.table[t.x & 3].SampleLevel(gP.lin, uv, 0);
    gP.image[t.xy] = a + c + s + x + gP.bufs[t.y & 1][0];
    gP.outLayers[uint3(t.xy, 1)] = a;
}
"""


def test_arrays_cubes_layers_and_resource_tables_come_from_reflection(tmp_path):
    out, cpp = compile_src(tmp_path, TABLES)
    want = [
        "{0, uint32_t(kStageCompute), BindingType::Texture, false, TextureDimension::D2Array, 0},  // layers",
        "{1, uint32_t(kStageCompute), BindingType::Texture, false, TextureDimension::Cube, 0},  // sky",
        "{3, uint32_t(kStageCompute), BindingType::Sampler, false, TextureDimension::D2, 0},  // shadowCmp",
        "{5, uint32_t(kStageCompute), BindingType::Texture, false, TextureDimension::D2, 4},  // table",
        "{6, uint32_t(kStageCompute), BindingType::StorageTexture, false, TextureDimension::D2Array, 0},  // outLayers",
        "{7, uint32_t(kStageCompute), BindingType::StorageBufferReadOnly, false, TextureDimension::D2, 2},  // bufs",
        "{8, uint32_t(kStageCompute), BindingType::StorageTexture, false, TextureDimension::D2, 0},  // image",
    ]
    for line in want:
        assert line in cpp
    assert "    {0, 5, BindingType::Texture, false, TextureDimension::D2, 4}," in cpp


def test_the_spirv_cross_route_writes_one_msl_per_entry_with_the_backends_argument_slots(tmp_path):
    out, cpp = compile_src(tmp_path, TABLES + PDC.replace("ParameterBlock<P> gP;", "ParameterBlock<Q> gQ;")
                           .replace("struct P {", "struct Q {").replace("gP.", "gQ."))
    assert "std::span<const std::string_view>(kCross, 3)" in cpp
    cross = re.search(r'const char kCross0\[\] =\n(.*?)\)pldmsl";\n', cpp, re.S).group(1)
    # Argument-buffer ids are the backend's slots: the table of 4 at binding 5 takes slots 5-8, so binding 6 is
    # slot 9 and binding 8 (after the buffer pair) is slot 12.
    assert re.search(r"gP_table \[\[id\(5\)\]\]", cross)
    assert re.search(r"gP_outLayers \[\[id\(9\)\]\]", cross)
    assert re.search(r"gP_bufs \[\[id\(10\)\]\]", cross)
    assert re.search(r"gP_image \[\[id\(12\)\]\]", cross)
    # SPIRV-Cross writes post_depth_coverage from the patched SPIR-V, on the patched entry only.
    cover = re.search(r'const char kCross1\[\] =\n(.*?)\)pldmsl";\n', cpp, re.S).group(1)
    plain = re.search(r'const char kCross2\[\] =\n(.*?)\)pldmsl";\n', cpp, re.S).group(1)
    assert "post_depth_coverage" in cover and "post_depth_coverage" not in plain
