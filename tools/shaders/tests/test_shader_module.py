"""Tests of shaders/package/palladion/shader.slang, the module an author's shader is written against (C12 N6): a material
compiles into compute and into a fragment stage on both targets with everything it needs passed in (root C5, B14), what
the module closes is closed, and a packed material reads back as it was made (on the CPU, through Slang's own target).

Run through ctest (pld_shader_toolchain_test), inside tools/env, where slangc and spirv-* are on PATH.
"""
from __future__ import annotations

import ctypes
import importlib.util
import json
import math
import random
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
MODULES, COMMON, GRAPH = (ROOT / "shaders" / name for name in ("package", "common", "graph"))
spec = importlib.util.spec_from_file_location("pld_shaderc", HERE.parent / "pld_shaderc.py")
shaderc = importlib.util.module_from_spec(spec)
sys.modules["pld_shaderc"] = shaderc
spec.loader.exec_module(shaderc)

SLANGC, SPIRV_VAL = shutil.which("slangc"), shutil.which("spirv-val")
pytestmark = pytest.mark.skipif(not (SLANGC and SPIRV_VAL), reason="needs tools/env (slangc, spirv-*)")

# As an author writes it: Params in any order, with a float3, a bool and a matrix.
BRICK = """
import palladion.shader;
struct BrickParams {
    Tex2D normals;
    [Color] float3 base;
    [Range(0.05, 1.0)] float rough;
    bool wet;
    Sampler smp;
    float3x3 turn;
    float glow;
};
struct Brick : ISurfaceMaterial {
    typealias Params = BrickParams;
    static const uint reads = kReadsUv | kReadsColor;
    static Material eval(BrickParams p, MaterialPoint at) {
        const float3 n = mul(p.turn, at.sample(p.normals, p.smp).xyz * 2.0 - 1.0);
        const float3 stripes = 0.5 + 0.5 * sin(at.own * 40.0) * saturate(1.0 - length(at.ownX) * 40.0);
        return metalRough(p.base * stripes * at.color.rgb, 0.0, p.wet ? 0.1 : p.rough)
            .withNormal(at.tangentNormal(n)).emitting(p.glow).occluded(0.5);
    }
}
"""
# As the builder will write it: Params from plain words and handles, so that one block has one layout on both targets
# whatever the author's struct is. In a pushed block they lie flat: Metal's reflection places a nested struct that holds a
# handle by the handle.
UNPACK = """
import palladion.shader;
import brick;
struct Block { uint w[16]; DescriptorHandle<Texture2D<float4>> t; DescriptorHandle<SamplerState> s; };
BrickParams load(Block b) {
    BrickParams p;
    p.normals = b.t;
    p.smp = b.s;
    p.base = asfloat(uint3(b.w[0], b.w[1], b.w[2]));
    p.rough = asfloat(b.w[3]);
    p.wet = b.w[4] != 0u;
    p.turn = float3x3(asfloat(uint3(b.w[5], b.w[6], b.w[7])), asfloat(uint3(b.w[8], b.w[9], b.w[10])),
                      asfloat(uint3(b.w[11], b.w[12], b.w[13])));
    p.glow = asfloat(b.w[14]);
    return p;
}
MaterialPoint pointOf(float* f) {
    MaterialPoint p = {};
    p.position = float3(f[0], f[1], f[2]);
    p.own = p.position;
    p.ownX = float3(f[3], f[4], f[5]);
    p.normal = p.flatNormal = float3(f[6], f[7], f[8]);
    p.toEye = p.normal;
    p.uv = float2(f[9], f[10]);
    p.uvX = float2(f[11], 0.0);
    p.uvY = float2(0.0, f[11]);
    p.color = 1.0;
    return p;
}
"""
COMPUTE = UNPACK + """
struct Root { float* points; uint4* records; uint count; float exposure; };
struct MaterialPush { Root* root; %s };
[[vk::push_constant]] ConstantBuffer<MaterialPush> g;
[shader("compute")]
[numthreads(64, 1, 1)]
void csMaterial(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.root.count) return;
    g.root.records[t.x] = Brick::eval(load(%s), pointOf(g.root.points + 12u * t.x)).packed(g.root.exposure);
}
"""
FLAT = "uint w[16]; DescriptorHandle<Texture2D<float4>> t; DescriptorHandle<SamplerState> s;"
FRAGMENT = UNPACK + """
struct FragmentPush { float* at; uint w[16]; DescriptorHandle<Texture2D<float4>> t; DescriptorHandle<SamplerState> s; };
[[vk::push_constant]] ConstantBuffer<FragmentPush> g;
[shader("fragment")]
float4 fsMaterial(float4 pos : SV_Position) : SV_Target0 {
    const MaterialRecord r = unpackMaterial(Brick::eval(load({ g.w, g.t, g.s }), pointOf(g.at)).packed(1.0), float3(0.0, 0.0, 1.0));
    return float4(r.base + r.emitted + r.normal, r.open);
}
"""


def gpu(tmp_path: Path, name: str, text: str) -> tuple[bytes, str]:
    (tmp_path / "brick.slang").write_text(BRICK)
    src = tmp_path / f"{name}.slang"
    src.write_text(text)
    shaderc.compile_gpu_module(src, tmp_path / "out", "x", [str(MODULES), str(COMMON), str(tmp_path)], SLANGC, SPIRV_VAL, None, True)
    return (tmp_path / "out" / f"{name}.spv").read_bytes(), (tmp_path / "out" / f"{name}.metal").read_text()


@pytest.mark.parametrize("name,text", [
    ("pushed", COMPUTE % (FLAT, "{ g.w, g.t, g.s }")),
    ("far", COMPUTE % ("Block* params;", "*g.params")),  # more values than a pushed block has room for
    ("fragment", FRAGMENT),
])
def test_a_material_compiles_for_both_targets(tmp_path, name, text):
    spv, metal = gpu(tmp_path, name, text)
    assert spv and "[[" in metal
    words = shaderc.spirv_words(spv)
    caps = {ops[0] for _, op, ops in shaderc.spirv_instructions(words) if op == shaderc.OP_CAPABILITY}
    # Nothing is asked of a neighbouring pixel: neither derivatives of a control flow's nor a compute group's.
    assert not caps & {51, 5288, 5350}, caps
    ops = {op for _, op, _ in shaderc.spirv_instructions(words)}
    assert not ops & set(range(207, 216)), "a derivative"
    assert 87 not in ops, "a sample without its level or gradient"


# As the builder will write it for surfaces of one code (the plan's rule 6): each surface's own values and textures.
MANY = UNPACK + """
struct Root { float* points; Block* params; uint4* records; uint count; };
struct ManyPush { Root* root; };
[[vk::push_constant]] ConstantBuffer<ManyPush> g;
[shader("compute")]
[numthreads(64, 1, 1)]
void csMany(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.root.count) return;
    g.root.records[t.x] = Brick::eval(load(g.root.params[t.x]), pointOf(g.root.points + 12u * t.x)).packed(1.0);
}
"""


def test_surfaces_of_one_dispatch_may_differ_in_their_textures(tmp_path):
    spv, _ = gpu(tmp_path, "many", MANY)
    instructions = list(shaderc.spirv_instructions(shaderc.spirv_words(spv)))
    marked = {ops[0] for _, op, ops in instructions if op == shaderc.OP_DECORATE and ops[1] == 5300}  # NonUniform
    samples = [ops for _, op, ops in instructions if op == 88]  # OpImageSampleExplicitLod: type, result, sampled image
    assert samples and all(ops[2] in marked for ops in samples)


PAINT = """
import palladion.shader;
struct HatchParams { float4 ink; float period; Tex2D day, night; Sampler smp; };
struct Hatch : IPaint {
    typealias Params = HatchParams;
    static const uint reads = kReadsStroke;
    static float4 eval(HatchParams p, PaintPoint at, uint seed) {
        const float wave = 0.5 + 0.5 * sin(6.2831853 * (at.position.x + at.along) / p.period);
        const float4 room = lerp(at.sample(p.day, p.smp), at.sample(p.night, p.smp), saturate(length(at.position)));
        return room * p.ink * lerp(0.5, wave, resolved(p.period, length(float2(at.positionX.x, at.positionY.x))));
    }
}
struct PaintPush { float4 ink; float4 at; float period; uint seed; Tex2D day, night; Sampler smp; DescriptorHandle<RWTexture2D<float4>> picture; };
[[vk::push_constant]] ConstantBuffer<PaintPush> g;
[shader("compute")]
[numthreads(8, 8, 1)]
void csPaint(uint3 t : SV_DispatchThreadID) {
    PaintPoint at = {};
    at.position = g.at.xy + float2(t.xy) * float2(g.at.z, -g.at.z);
    at.positionX = float2(g.at.z, 0.0);
    at.positionY = float2(0.0, -g.at.z);
    if (Hatch::reads == kReadsStroke) at.along = g.at.w;
    at.box = at.position;
    at.boxX = at.positionX;
    at.boxY = at.positionY;
    g.picture[t.xy] = Hatch::eval({ g.ink, g.period, g.day, g.night, g.smp }, at, g.seed);
}
"""


def test_a_paint_compiles_for_both_targets(tmp_path):
    spv, metal = gpu(tmp_path, "paint", PAINT)
    assert spv and "[[" in metal


@pytest.mark.parametrize("target", ["spirv", "metal"])
def test_a_fields_marks_can_be_read(tmp_path, target):
    """What the builder learns of Params: the fields' names in the author's order, and their marks."""
    (tmp_path / "brick.slang").write_text(BRICK)
    src = tmp_path / "read.slang"
    src.write_text("import palladion.shader;\nimport brick;\nstruct Push { BrickParams p; float4* o; };\n"
                   "[[vk::push_constant]] ConstantBuffer<Push> g;\n"
                   '[shader("compute")] [numthreads(1, 1, 1)] void csRead() { *g.o = float4(g.p.base, g.p.rough); }\n')
    r = subprocess.run([SLANGC, str(src), "-I", str(MODULES), "-I", str(COMMON), "-I", str(GRAPH), "-I", str(tmp_path), "-target", target,
                        "-o", str(tmp_path / "read.out"), "-reflection-json", str(tmp_path / "read.json")],
                       capture_output=True, text=True)
    assert r.returncode == 0, r.stdout + r.stderr
    fields = json.loads((tmp_path / "read.json").read_text())["parameters"][0]["type"]["elementType"]["fields"][0]["type"]["fields"]
    assert [f["name"] for f in fields] == ["normals", "base", "rough", "wet", "smp", "turn", "glow"]
    marks = {f["name"]: [(m["name"], m["arguments"]) for m in f["userAttribs"]] for f in fields if "userAttribs" in f}
    assert marks == {"base": [("Color", [])], "rough": [("Range", [pytest.approx(0.05), 1.0])]}


MISUSE = """
import palladion.shader;
struct NoParams { float x; };
struct M : ISurfaceMaterial {
    typealias Params = NoParams;
    static const uint reads = 0u;
    static Material eval(NoParams p, MaterialPoint at) { %s }
}
RWStructuredBuffer<uint4> o;
[shader("compute")] [numthreads(1, 1, 1)] void main() {
    NoParams p = { 0.5 };
    MaterialPoint at = {};
    o[0] = M::eval(p, at).packed(1.0);
}
"""


@pytest.mark.parametrize("body,said", [
    ("return metalRough(p.x, 0.0, p.x);", None),
    ("Material m = metalRough(p.x, 0.0, p.x); m.base = 2.0; return m;", "'base' is not accessible"),
    ("Material m = metalRough(p.x, 0.0, p.x); return metalRough(m.base, 0.0, 1.0);", "'base' is not accessible"),
    ("Material m = {}; return m;", "cannot use initializer list for type 'Material'"),
    ("Material m; return m;", "use of uninitialized variable 'm'"),
    ("return at.position;", "expected an expression of type 'Material'"),
])
def test_a_material_is_made_by_the_module_alone(tmp_path, body, said):
    src = tmp_path / "m.slang"
    src.write_text(MISUSE % body)
    r = subprocess.run([SLANGC, str(src), "-I", str(MODULES), "-I", str(COMMON), "-I", str(GRAPH), "-target", "spirv", "-warnings-as-errors", "41016",
                        "-o", str(tmp_path / "m.spv")], capture_output=True, text=True)
    text = r.stdout + r.stderr
    if said is None:
        assert r.returncode == 0, text
        return
    assert r.returncode != 0 and said in text, text
    line = next(i for i, l in enumerate((MISUSE % body).splitlines(), 1) if "eval(NoParams" in l)
    assert f"m.slang:{line}:" in text, text  # the author's own line


ROUND_TRIP = """
import palladion.shader;
export __extern_cpp void roundTrip(float* in, float* out, uint* words) {
    const float3 base = float3(in[0], in[1], in[2]), light = float3(in[5], in[6], in[7]);
    const float3 n = float3(in[8], in[9], in[10]);
    Material m = metalRough(base, in[3], in[4]).emitting(light).occluded(in[12]);
    if (in[13] != 0.0) m = m.withNormal(n, in[11]);
    if (in[14] < 1.0) m = m.withOpacity(in[14]);
    const uint4 w = m.packed(1.0);
    const MaterialRecord r = unpackMaterial(w, float3(0.0, 0.0, 1.0));
    const float o[14] = { r.base.x, r.base.y, r.base.z, r.metal, r.roughness, r.emitted.x, r.emitted.y, r.emitted.z,
                          r.normal.x, r.normal.y, r.normal.z, r.spread, r.open, r.opacity };
    for (uint i = 0u; i < 14u; ++i) out[i] = o[i];
    for (uint i = 0u; i < 4u; ++i) words[i] = w[i];
}
"""


# Rec. 2020's primaries by sRGB's (shaders/common/palladion/light_colour.slang), which a package's side turns colours to.
LIGHT = ((0.627403896, 0.329283038, 0.043313066), (0.069097289, 0.919540395, 0.011362316), (0.016391439, 0.088013308, 0.895595253))


def as_light(c) -> list[float]:
    return [sum(m * x for m, x in zip(row, c)) for row in LIGHT]


def on_the_cpu(tmp_path: Path, text: str, name: str):
    """The function `name` of a Slang module, compiled for this processor."""
    src, lib = tmp_path / f"{name}.slang", tmp_path / f"lib{name}.so"
    src.write_text(text)
    r = subprocess.run([SLANGC, str(src), "-I", str(MODULES), "-I", str(COMMON), "-I", str(GRAPH), "-target", "shader-sharedlib", "-o", str(lib)],
                       capture_output=True, text=True)
    assert r.returncode == 0, r.stdout + r.stderr
    return getattr(ctypes.CDLL(str(lib)), name)


def test_a_packed_material_reads_back(tmp_path):
    call = on_the_cpu(tmp_path, ROUND_TRIP, "roundTrip")

    def through(values: list[float]) -> tuple[list[float], list[int]]:
        i, o, w = (ctypes.c_float * 15)(*values, *[1.0] * (15 - len(values))), (ctypes.c_float * 14)(), (ctypes.c_uint32 * 4)()
        call(i, o, w)
        return list(o), list(w)

    rnd = random.Random(6)
    worst = 0.0
    for case in range(4000):
        cover = rnd.choice([0.0, 0.5, rnd.random()]) if case % 3 == 0 else 1.0
        base = [rnd.random() for _ in range(3)]
        light = [rnd.random() * 10 ** rnd.uniform(-4, 4) for _ in range(3)]
        n = [rnd.gauss(0, 1) for _ in range(3)]
        size = math.sqrt(sum(x * x for x in n))
        bends = float(case % 4 != 0)
        spread = rnd.random() ** 4
        o, _ = through([*base, rnd.random(), rnd.random(), *light, *n, spread, rnd.random(), bends, cover])
        assert abs(o[13] - cover) <= (0.501 / 127 if bends else 0.501 / 65535) if cover < 1 else o[13] == 1.0
        for a, b in zip(as_light(base), o):
            assert abs(math.sqrt(a) - math.sqrt(b)) <= 0.502 / 1023
        light = as_light(light)
        top = max(light)
        for a, b in zip(light, o[5:8]):
            assert abs(a - b) <= max(top / 510, 2 ** -24)
        if bends:
            dot = min(1.0, sum(a / size * b for a, b in zip(n, o[8:11])))
            cross = math.dist([a / size for a in n], o[8:11])
            worst = max(worst, cross if cover == 1.0 else cross / 4)  # 12 bits a side beside an opacity
            assert dot > 0
            assert abs(math.sqrt(spread) - math.sqrt(o[11])) <= 0.501 / 255
        else:
            assert o[8:11] == [0.0, 0.0, 1.0] and o[11] == 0.0
    assert worst < 2.5e-4  # radians: 14 bits a side
    # Exact: the ends of every range, and the axes.
    for v in (0.0, 1.0):
        o, _ = through([v] * 5 + [v] * 3 + [0, 0, 1, v, v, 1])
        assert o[:8] == [v] * 8 and o[11:13] == [v, v]
    for axis in range(3):
        for sign in (-1.0, 1.0):
            n = [sign * float(k == axis) for k in range(3)]
            for cover in (1.0, 0.25):
                o, _ = through([0.5] * 5 + [0] * 3 + n + [0, 1, 1, cover])
                assert o[8:11] == n
    # No direction, or none that is a number: the point's own normal.
    for n in ([0.0] * 3, [math.nan, 0.0, 1.0], [math.inf, 0.0, 0.0]):
        o, w = through([0.5] * 5 + [0] * 3 + n + [0.5, 1, 1])
        assert o[8:12] == [0.0, 0.0, 1.0, 0.0] and w[3] == 0
    # What lies outside a value's meaning is held to it, a colour as the light it is: one past sRGB may be none past that. And
    # light past the largest the record holds is the largest.
    o, _ = through([-2, 2, 0.5, 3, -1, 1e9, -1e10, 0, 0, 0, 1, 9, 7, 1])
    assert o[:2] == [0.0, 1.0] and o[3:8] == [1.0, 0.0, 0.0, 0.0, 0.0] and o[11:13] == [1.0, 1.0]
    o, _ = through([-0.05, 0.4, 0.4, 0, 1, 1e9, 0, 0, 0, 0, 1, 0, 1, 1])
    assert o[:3] == pytest.approx(as_light([-0.05, 0.4, 0.4]), abs=1e-3) and o[5:8] == [65408.0] * 3


TANGENT = """
import palladion.shader;
export __extern_cpp void tangentNormal(float* in, float* out) {
    MaterialPoint p = {};
    p.positionX = float3(in[0], in[1], in[2]);
    p.positionY = float3(in[3], in[4], in[5]);
    p.normal = float3(in[6], in[7], in[8]);
    p.uvX = float2(in[9], in[10]);
    p.uvY = float2(in[11], in[12]);
    p.tangent = float4(in[13], in[14], in[15], in[16]);
    p.front = in[17] != 0.0;
    const SpreadNormal n = p.tangentNormal(float3(in[18], in[19], in[20]), 1.0);
    const float3 d = normalize(n.direction);
    out[0] = d.x; out[1] = d.y; out[2] = d.z; out[3] = n.spread;
}
"""


def test_a_normal_map_turns_the_normal_the_way_its_uv_lies(tmp_path):
    """A plane seen from anywhere, its (u, v) turned, stretched, skewed and mirrored, with and without the mesh's own tangent, from
    in front and from behind: x of the map leans along rising u, y along falling v, and the back is the front reversed."""
    call = on_the_cpu(tmp_path, TANGENT, "tangentNormal")
    rnd = random.Random(7)
    dot = lambda a, b: sum(x * y for x, y in zip(a, b))
    cross = lambda a, b: [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
    unit = lambda a: [x / math.sqrt(dot(a, a)) for x in a]
    for case in range(2000):
        n = unit([rnd.gauss(0, 1) for _ in range(3)])  # the front's normal
        u = unit(cross(n, [rnd.gauss(0, 1) for _ in range(3)]))
        hand = rnd.choice((1.0, -1.0))
        minus_v = [hand * x for x in cross(n, u)]  # along falling v
        front = case % 3 != 0
        shown = n if front else [-x for x in n]
        # The camera looks against the shown normal, slanted, its pixels right and down.
        eye = unit([a + 0.6 * b for a, b in zip(shown, unit([rnd.gauss(0, 1) for _ in range(3)]))])
        right = unit(cross([rnd.gauss(0, 1) for _ in range(3)], eye))
        down = cross(right, eye)
        assert dot(cross(right, down), eye) < 0
        on_plane = lambda d: [1e-3 * (a - b * dot(d, n) / dot(eye, n)) for a, b in zip(d, eye)]
        px, py = on_plane(right), on_plane(down)
        # Stretched and skewed: u rises across the lines of equal v, too.
        su, sv, skew = rnd.uniform(0.2, 9.0), rnd.uniform(0.2, 9.0), rnd.uniform(-3.0, 3.0)
        uv = lambda d: (su * dot(d, u) + skew * dot(d, minus_v), -sv * dot(d, minus_v))
        m = unit([rnd.uniform(-1, 1), rnd.uniform(-1, 1), 1.5])
        want = [m[0] * a + m[1] * b + m[2] * c for a, b, c in zip(u, minus_v, n)]
        if not front:
            want = [-x for x in want]
        tangent = [*u, hand] if case % 2 else [0.0] * 4
        out = (ctypes.c_float * 4)()
        call((ctypes.c_float * 21)(*px, *py, *shown, *uv(px), *uv(py), *tangent, float(front), *m), out)
        assert math.dist(want, out[:3]) < 2e-3, (case, front, tangent, want, out[:3])
        assert out[3] == 0.0  # a map's texel of length 1 stands for one normal


RANDOM = """
import palladion.shader;
export __extern_cpp void draw(uint* in, float* out) {
    for (uint i = 0u; i < 4096u; ++i) out[i] = random(in[0], in[1], int3(int(i % 64u) - 32, int(i / 64u) - 32, int(in[2])));
}
"""


def test_random_numbers_differ_by_seed_number_and_cell(tmp_path):
    call = on_the_cpu(tmp_path, RANDOM, "draw")

    def field(*v: int) -> list[float]:
        out = (ctypes.c_float * 4096)()
        call((ctypes.c_uint32 * 3)(*v), out)
        return list(out)

    def alike(a: list[float], b: list[float]) -> float:
        return sum((x - 0.5) * (y - 0.5) for x, y in zip(a, b)) / 4096 * 12

    first = field(7, 0, 0)
    assert first == field(7, 0, 0) and all(0 <= x < 1 for x in first)
    fields = [first, field(8, 0, 0), field(7, 1, 0), field(7, 2, 0), field(7, 0, 1), field(0, 0, 0), field(0, 1, 0)]
    for k, a in enumerate(fields):
        assert abs(sum(a) / 4096 - 0.5) < 0.025 and abs(alike(a, a) - 1) < 0.08
        assert abs(alike(a[1:] + a[:1], a)) < 0.08 and abs(alike(a[64:] + a[:64], a)) < 0.08  # neighbours
        for b in fields[k + 1:]:
            assert abs(alike(a, b)) < 0.08


NOISE = """
import palladion.shader;
export __extern_cpp void draw(float* in, float* out) {
    for (uint i = 0u; i < 8192u; ++i) {
        const float3 at = float3(in[0], in[1], in[2]) + float(i) * float3(in[3], in[4], in[5]);
        out[i] = noise(uint(in[6]), at, in[7], int(in[8]));
    }
}
"""


def test_noise_is_smooth_even_and_fades_where_it_is_finer_than_a_pixel(tmp_path):
    call = on_the_cpu(tmp_path, NOISE, "draw")

    def line(step, seed=3, width=0.0, octaves=1, start=(0.3, -40.2, 7.1), way=(0.48, 0.6, 0.64)) -> list[float]:
        out = (ctypes.c_float * 8192)()
        call((ctypes.c_float * 9)(*start, *(step * w for w in way), seed, width, octaves), out)
        return list(out)

    def spread(a) -> float:
        m = sum(a) / len(a)
        return math.sqrt(sum((x - m) ** 2 for x in a) / len(a))

    for octaves in (1, 5):
        far = line(1.37, octaves=octaves)
        assert all(0 <= x <= 1 for x in far) and abs(sum(far) / 8192 - 0.5) < 0.01
        assert 0.12 < spread(far) < 0.22
        assert max(far) > 0.9 and min(far) < 0.1
        assert far != line(1.37, seed=4, octaves=octaves)
        near = line(0.001, octaves=octaves)
        assert max(abs(a - b) for a, b in zip(near, near[1:])) < 0.006 * octaves  # no step where a cell ends
    # Along an axis as across it.
    assert abs(spread(line(1.37, way=(1, 0, 0))) - spread(line(1.37))) < 0.02
    whole, fades = line(1.37, octaves=5), line(1.37, octaves=5, width=0.07)
    assert spread([a - b for a, b in zip(whole, fades)]) < 0.05  # the finest two, half as strong each time
    assert set(line(1.37, octaves=5, width=0.6)) == {0.5}


FRAME_POINT = """
import palladion.shader;
export __extern_cpp void framePoint(int* in, float* out) {
    const FramePoint p = FramePoint(int2(in[0], in[1]), int2(in[2], in[3]), 9.0);
    out[0] = p.position.x; out[1] = p.position.y; out[2] = p.step;
}
"""


def test_a_frame_point_is_in_the_same_place_at_every_size(tmp_path):
    call = on_the_cpu(tmp_path, FRAME_POINT, "framePoint")

    def at(*v: int) -> list[float]:
        out = (ctypes.c_float * 3)()
        call((ctypes.c_int * 4)(*v), out)
        return list(out)

    small, large = at(0, 0, 1920, 1080), at(0, 0, 3840, 2160)
    for size, p in ((1920, small), (3840, large)):
        step = 16 / size  # a frame 16 by 9
        assert p == pytest.approx([-8 + step / 2, 4.5 - step / 2, step], rel=1e-6)
    # Four pixels of the master lie round the preview's one.
    four = [at(x, y, 3840, 2160) for x in (1000, 1001) for y in (400, 401)]
    assert [sum(p[k] for p in four) / 4 for k in (0, 1)] == pytest.approx(at(500, 200, 1920, 1080)[:2], abs=1e-6)


SHOWN = """
import palladion.shader;
export __extern_cpp void stepped(float* in, float* out) {
    const Amount a = 0.25 + 0.5 * Amount(in[0], float2(in[1], in[2])) - (1.0 - Amount(0.75));
    out[0] = a.value; out[1] = a.change; out[2] = step(a, in[3], in[4]);
}
export __extern_cpp void alone(float* in, float* out) {
    const MaterialRecord r = unpackMaterial(Material::lightOnly(float3(in[0], in[1], in[2])).packed(0.5), float3(0.0, 0.0, 1.0));
    out[0] = r.emitted.x; out[1] = r.emitted.y; out[2] = r.emitted.z; out[3] = float(r.alone); out[4] = float(r.shown);
}
export __extern_cpp void answered(float* in, float* out) {
    const float3 c = float3(in[0], in[1], in[2]);
    const Answer a = in[3] > 0.0 ? asLight(c) : shown(c);
    const MaterialRecord r = unpackMaterial(a.packed(0.5), float3(0.0, 0.0, 1.0));
    out[0] = r.emitted.x; out[1] = r.emitted.y; out[2] = r.emitted.z; out[3] = float(r.alone); out[4] = float(r.shown);
}
"""


def test_a_step_is_as_soft_as_its_amount_changes(tmp_path):
    call = on_the_cpu(tmp_path, SHOWN, "stepped")

    def at(*v: float) -> list[float]:
        out = (ctypes.c_float * 3)()
        call((ctypes.c_float * 5)(*v), out)
        return [round(x, 5) for x in out]

    assert at(0.8001, 0.0, 0.0, 0.4, 0.0)[1:] == [0.0, 1.0] and at(0.79, 0.0, 0.0, 0.4, 0.0)[2] == 0.0
    assert at(0.8, 0.0, 0.0, 0.4, 0.1) == [0.4, 0.0, 0.5]
    assert at(0.9, 0.3, 0.4, 0.4, 0.1)[1:] == [0.25, 0.784]  # 0.05 over the edge of one that changes by 0.25 a pixel


def test_an_answer_keeps_its_parts(tmp_path):
    out = (ctypes.c_float * 5)()
    want = pytest.approx([x / 2 for x in as_light([200.0, 0.003, 0.0])] + [1.0, 0.0], rel=1e-6)
    on_the_cpu(tmp_path, SHOWN, "alone")((ctypes.c_float * 3)(200.0, 0.003, 0.0), out)
    assert list(out) == want
    answered = on_the_cpu(tmp_path, SHOWN, "answered")
    answered((ctypes.c_float * 4)(200.0, 0.003, 0.0, 1.0), out)
    assert list(out) == want  # light has the exposure on it
    answered((ctypes.c_float * 4)(1.5, 0.25, 0.0, 0.0), out)
    assert list(out) == [1.5, 0.25, 0.0, 1.0, 1.0]  # a shown colour hasn't


INSIDE = """
import palladion.shader;
export __extern_cpp void inside(int which, float* out) {
    Matter m;
    if (which == 1) m = Matter(0.25);
    if (which == 2) m = Matter(float3(-1.0, 0.5, 3.0), 1.0 / 0.0);
    if (which == 3) m.way.y = 0.004, m.light = 7.0;
    const Matter o = m.over(0.75, 0.5, 9.0);
    const float3 v[3] = { o.color, o.way, o.light };
    for (uint k = 0u; k < 9u; ++k) out[k] = v[k / 3u][k % 3u];
    out[9] = float(m.saysWay);
}
"""


def test_what_a_matter_leaves_unsaid_is_the_bodys(tmp_path):
    call = on_the_cpu(tmp_path, INSIDE, "inside")

    def said(which: int) -> list[float]:
        out = (ctypes.c_float * 10)()
        call(which, out)
        return list(out)

    assert said(0) == [.75] * 3 + [.5] * 3 + [9.0] * 3 + [0.0]
    assert said(1) == [.25] * 3 + [.5] * 3 + [9.0] * 3 + [0.0]
    # Held to what each can be: a colour 0 to 1, and a way without an end one that arithmetic can go on with.
    assert said(2) == pytest.approx([0.0, .5, 1.0] + [1e30] * 3 + [9.0] * 3 + [1.0])
    assert said(3) == pytest.approx([.75] * 3 + [0.0, .004, 0.0] + [7.0] * 3 + [1.0])


AT_REST = """
import palladion.shader;
import palladion.graph.material_points;
export __extern_cpp void rests(float* out) {
    MaterialView view = {};
    view.origin = float3(0.0, 0.0, 10.0), view.ahead = float3(0.0, 0.0, -1.0), view.across = float3(0.01, 0.0, 0.0), view.down = float3(0.0, -0.01, 0.0);
    view.perspective = 1.0, view.high = 100.0;
    MaterialLook look = {};  // of a thing that is drawn at twice its size
    look.own[0] = float4(0.5, 0.0, 0.0, 0.1), look.own[1] = float4(0.0, 0.5, 0.0, 0.2), look.own[2] = float4(0.0, 0.0, 0.5, 0.3);
    uint words[14];
    for (uint k = 0u; k < 14u; ++k) words[k] = 0u;
    const float3 place = float3(0.25, -0.5, 0.0);
    for (uint k = 0u; k < 3u; ++k) words[2u + k] = asuint(2.0 * place[k]), words[5u + k] = asuint(place[k]);
    MaterialPoint up = {};
    up.normal = up.flatNormal = float3(0.0, 0.0, 1.0), up.position = 2.0 * place, up.own = place, up.front = true;
    writeMaterialPoint(&words[0], 0u, 0u, 0u, up);
    writeDepth(&words[0], kReadsDepth, 0.75);
    // Four times as wide as high, turned on its side, and 7 m along.
    const float3x4 rest = float3x4(float4(0.0, 1.0, 0.0, 7.0), float4(4.0, 0.0, 0.0, 0.0), float4(0.0, 0.0, 1.0, 0.0));
    const InsidePoint at = readInsidePoint(&words[0], kReadsDepth, &view, look, rest, 3.0);
    const float v[6] = { at.place.x, at.place.y, at.place.z, at.width, at.seconds, at.depth };
    for (uint k = 0u; k < 6u; ++k) out[k] = v[k];
}
"""


def test_a_place_and_a_width_are_metres_of_the_body_at_rest(tmp_path):
    out = (ctypes.c_float * 6)()
    on_the_cpu(tmp_path, AT_REST, "rests")(out)
    # A pixel is a tenth of a metre there, half of that in the thing's own space, and along its x four times that at rest.
    assert list(out) == pytest.approx([6.5, 1.0, 0.0, 0.2, 3.0, 0.75], rel=1e-4)


ARRIVING = """
import palladion.shader;
import palladion.graph.material_points;
export __extern_cpp void told(float* in, float* out) {
    const float3 light = float3(in[0], in[1], in[2]);
    Arriving at = nothingArrives();
    at.around = at.rest = at.highlight = at.unshaded = light;
    uint words[15];
    const uint reads = 0x7fu << 16 | 1u << 8;
    writeArriving(&words[0], reads, at, 0u);
    writeArrivingLamp(arrivingLamp(&words[0], reads, 0u), Amount(1.0), light, float3(0.0, 0.0, 1.0), 0.5);
    MaterialNormals n = { float3(0.0, 0.0, 1.0), 0.0, 0.0 };
    const Arriving o = readArriving(&words[0], reads, n, 0.5);
    const float3 v[5] = { o.around, o.rest, o.highlight, o.unshaded, o.lamps[0].light };
    for (uint k = 0u; k < 15u; ++k) out[k] = v[k / 3u][k % 3u];
}
"""


def test_a_painted_surface_is_told_of_light_in_its_own_primaries(tmp_path):
    """What arrives is turned back once, whatever part of it; and a light that sRGB's primaries do not hold is told as it is, with a
    part below 0, and not held."""
    call = on_the_cpu(tmp_path, ARRIVING, "told")

    def told(light) -> list[float]:
        out = (ctypes.c_float * 15)()
        call((ctypes.c_float * 3)(*light), out)
        assert list(out) == list(out[:3]) * 5
        return list(out[:3])

    for c in ([4.0, 4.0, 4.0], [1.0, 0.3, 0.02], [0.05, 0.42, 0.40]):
        assert told([x / 2 for x in as_light(c)]) == pytest.approx(c, abs=0.006 * max(c))
    assert told([4.0, 4.0, 4.0]) == [8.0, 8.0, 8.0]
    # A lamp as red as Rec. 2020's own red on paint of that colour.
    red = told([1.0, 0.0, 0.0])
    assert red == pytest.approx([2 * 1.660491, -2 * 0.124550, -2 * 0.018151], abs=1e-3)
