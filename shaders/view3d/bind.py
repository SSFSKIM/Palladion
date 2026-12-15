"""Build Tier 1's four modules with N2 bindings while both renderers exist.

Share coverage, lighting, the depth and ordering rules, and the sample arithmetic.
The counted variants route long lists to a separate per-pixel sort.
"""
from pathlib import Path
import sys


def replace(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f"expected one Tier 1 binding: {old!r}")
    return text.replace(old, new)


def section(text, start, end, body=""):
    a = text.index(start)
    b = text.index(end, a) + len(end)
    return replace(text, text[a:b], body)


def generate(old, out):
    out.mkdir(parents=True, exist_ok=True)
    here = Path(__file__).parent

    def read(name):
        return (old / f"tier1_{name}.slang").read_text()

    def emit(name, text):
        (out / f"{name}.slang").write_text(text.replace("gScene.step.", "gScene.step[0]."))

    # The GPU tool's include path is shaders/gpu only. Keep the relative includes
    # local to this directory; use the same sources for the depth and half helpers.
    (out / "palladion").mkdir(exist_ok=True)
    emit("palladion/msaa", (old / "../common/palladion/msaa.slang").read_text())
    emit("half16", (old / "half16.slang").read_text())
    for name in ("list", "depth", "card_map"):
        emit("tier1_" + name, read(name))

    card = read("card")
    glyph = card[card.index("struct CardGlyph {"):card.index("struct CardParams {")]
    card = section(card, "struct CardGlyph {", "ParameterBlock<CardParams> gCard;")
    emit("tier1_card", replace(card, "cardVertex(vid);", "cardVertex(gScene.draw + vid);"))
    bindings = """
import palladion.gpu.bump;
#ifdef VIEW_RESOLVE
#include "resolve.slang"
#else
""" + glyph + '#include "raster.slang"\n#endif\n'
    emit("tier1_scene", section(read("scene"), "struct SceneParams {", "ParameterBlock<SceneParams> gScene;", bindings))
    for name in ("raster", "resolve"):
        emit(name, (here / f"{name}.slang").read_text())

    geom = replace(read("geometry"), "VSOut vsMesh(VSIn i, uint draw : SV_VulkanInstanceID) {", """VSOut vsMesh(uint vid : SV_VertexID) {
    uint draw = gScene.draw;
    uint base = gScene.indices[vid] * 6u;
    VSIn i;
    i.pos = float3(gScene.vertices[base], gScene.vertices[base + 1], gScene.vertices[base + 2]);
    i.nrm = float3(gScene.vertices[base + 3], gScene.vertices[base + 4], gScene.vertices[base + 5]);""")
    emit("tier1_geometry", geom)
    emit("view_opaque", replace(read("opaque"), "    OpaqueOut o;", "    if (culled(i.draw, front)) discard;\n    OpaqueOut o;"))
    # SV_SampleIndex requires SampleRateShading for the entire SPIR-V module.
    # VulkanCore does not enable it. Keep the gated entries in Metal-only modules.
    build = replace(read("build"), "    int2 p =", "    if (culled(i.draw, front)) return;\n    int2 p =")
    cards = read("card_build")
    def variants(name, text):
        emit(f"view_{name}", text)
        emit(f"view_count_{name}", "#define VIEW_COUNT_LINKS\n" + text)

        emit(f"view_requested_{name}", "#define VIEW_REQUESTED_LINKS\n" + text)

    # Fixed-direction trial: take precisely the production light response,
    # before multiplying by irradiance or cosine. Preserve the skip test.
    prefix = geom[geom.index("    float3 n = normalize(nIn);"):geom.index("    float3 L = d.emission.rgb")]
    light = geom[geom.index("    float3 l = gScene.step.lightDir"):geom.index("        L += brdf *")]
    factors = """float4 response(DrawRec d, float3 world, float3 nIn, bool front) {
    if ((d.meta.x & kFlagDisplay) != 0) return float4(0);
    uint k = 0;
""" + prefix + light + """        return float4(brdf, nl);
    }
    return float4(0, 0, 0, nl);
}
"""

    def capture(name, text):
        entries = text[text.index("// Per light count"):text.index("T1_BUILD(, kLightsDynamic)")]
        entries = entries.replace("buildNode<NL>", "retain")
        header = '#include "tier1_geometry.slang"\n'
        body = (here / "retain.slang").read_text() + entries + "T1_BUILD(, kLightsDynamic)\n"
        emit(name, header + body)
        emit(name.replace("retain", "factor_capture"), "#define VIEW_FACTORS\n" + header + factors + body)

    capture("view_retain_metal", build)
    relight = (here / "relight.slang").read_text()
    emit("view_relight", relight)
    emit("view_factor_relight", "#define VIEW_FACTORS\n" + relight)
    emit("view_factor_args", replace((here / "relight_args.slang").read_text(), "used / 11u", "used / 9u"))
    variants("build_metal", build)
    variants("card_build_metal", cards)
    mesh_gate = build.index('    [shader("fragment")] void fsBuildGated')
    build = build[:mesh_gate].rstrip().removesuffix(chr(92)).rstrip() + "\n" + build[build.index("T1_BUILD(,"):]
    cards = cards[:cards.index("// Metal: the node")]
    if "SV_SampleIndex" in build or "SV_SampleIndex" in cards:
        raise ValueError("sample-rate entry in a VulkanCore module")
    capture("view_retain", build)
    variants("build", build)
    variants("card_build", cards)

    abuf = section(read("abuf"), "// Per-pixel nodes", "ParameterBlock<BuildParams> gBuild;")
    abuf = section(abuf, "// A node index", "// Appends", "// Appends")
    emit("request_count", (here / "request_count.slang").read_text())
    abuf = '#ifdef VIEW_REQUESTED_LINKS\n#include "request_count.slang"\n#endif\n' + abuf
    abuf = replace(abuf, "    uint idx = takeNode(gScene.step.size.z);", """#ifdef VIEW_REQUESTED_LINKS
    uint pixels = gScene.step.size.x * gScene.step.size.y;
    countRequest(gBuild.heads + pixels, uint(p.y) * gScene.step.size.x + uint(p.x));
#endif
    uint idx = takeNode();""")
    abuf = replace(abuf, "uint prev = gBuild.heads[cell].exchange(idx);", """uint prev = gBuild.heads[cell].exchange(idx);
#ifdef VIEW_COUNT_LINKS
    gBuild.heads[gScene.step.size.x * gScene.step.size.y + cell].add(1u);
#endif""")
    emit("tier1_abuf", replace(abuf, "uint b = idx * 8;", "uint b = (idx - 1u) * 8u;"))

    resolve = section(read("resolve"), "struct ResolveParams {", "ParameterBlock<ResolveParams> gRes;")
    for before, after in [
        ("gid.y + gScene.step.band.x", "gid.y + gRes.firstRow"),
        ("int(gScene.step.size.x)", "int(gRes.width)"),
        ("uint(p.y) * gScene.step.size.x", "uint(p.y) * gRes.width"),
        ("uint b = n * 8;", "uint b = (n - 1u) * 8u;"),
        ("gRes.counters[2]", "gRes.report->truncated"),
        ("gRes.counters[1]", "gRes.report->layers"),
        # The pool header is the first member. Slang's address-of operator
        # on a device struct member isn't available on the Metal target.
        ("gRes.counters[0].add(1)", "bumpTakeGuarded((BumpCounter*)gRes.report, 16u)"),
        ("if (idx < gScene.step.size.w) {", "if (!bumpRefused(idx)) {\n            idx /= 16u;"),
        ("gRes.outEntity.Store", "if (gRes.entities != nullptr) gRes.outEntity.Store"),
    ]:
        resolve = replace(resolve, before, after)
    emit("view_resolve", "#define VIEW_RESOLVE\n" + resolve)
    for name in ("node_word", "tail_order", "tail_route", "tail_enqueue", "resolve_store", "shallow"):
        emit(name, (here / f"{name}.slang").read_text())
    shallow = resolve[:resolve.index("// A 32-lane group")] + '#include "shallow.slang"\n'
    shallow = replace(shallow, "guard < kMaxWalk", "guard < kReg")
    shallow = replace(shallow, "page < (kMaxWalk + kReg - 1) / kReg", "page < 1")
    emit("view_shallow", "#define VIEW_RESOLVE\n" + shallow)
    # Keep the same list walk and comparisons as the raster path.
    linked = replace(shallow, "    uint b = (n - 1u) * 8u;", "")
    linked = replace(linked, "gRes.nodes[b]", "nodeWord(n, 0)")
    for k in range(1, 8):
        linked = replace(linked, f"gRes.nodes[b + {k}]", f"nodeWord(n, {k})")
    linked = replace(linked, "bool readNode(", '#include "node_word.slang"\n\nbool readNode(')
    emit("view_linked_shallow", "#define VIEW_REPLAY\n#define VIEW_RESOLVE\n" + linked)
    emit("view_factor_shallow", "#define VIEW_FACTORS\n#define VIEW_REPLAY\n#define VIEW_RESOLVE\n" + linked)
    tail = (here / "tail.slang").read_text()
    for limit in (32, 128, 512, 4096):
        emit(f"view_factor_tail_{limit}", f"#define VIEW_FACTORS\n#define VIEW_REPLAY\n#define TAIL_LIMIT {limit}u\n" + tail)
        emit(f"view_linked_tail_{limit}", f"#define VIEW_REPLAY\n#define TAIL_LIMIT {limit}u\n" + tail)
        emit(f"view_tail_{limit}", f"#define TAIL_LIMIT {limit}u\n" + tail)


if __name__ == "__main__":
    generate(*map(Path, sys.argv[1:]))
