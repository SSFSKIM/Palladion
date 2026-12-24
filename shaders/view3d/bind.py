"""Build Tier 1's four modules with N2 bindings while both renderers exist.

Share coverage, lighting, the depth and ordering rules, and the sample arithmetic.
The counted variants route long lists to a separate per-pixel sort.
"""
from pathlib import Path
import sys


# The modules that shade surfaces, whose draws may have images. CMakeLists.txt and view3d's images_step.cpp list them too.
SHADES = ["opaque", "coded", "under", "glass_build", "shade", "shade_cards", "opaque_shade", "lit", "opaque_lit",
          "lit_around", "opaque_lit_around", "lit_materials", "opaque_lit_materials", "lit_materials_around",
          "opaque_lit_materials_around", "lit_build", "shaded_lists",
          *(f"{form}build{end}" for form in ("count_", "requested_") for end in ("", "_metal")),
          *(f"shaded_tail_{size}" for size in ("32", "128", "512", "4096", "parallel32", "parallel128"))]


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
    emit("palladion/mirrored", (old / "../common/palladion/mirrored.slang").read_text())
    emit("half16", (old / "half16.slang").read_text())
    for name in ("depth", "card_map"):
        emit("tier1_" + name, read(name))
    # The glass of engine.shutter wants the nearest layer's depth beside its draw: the depth as a half above the draw's
    # code, so that the largest is the nearest, and of equal ones the later draw.
    emit("tier1_list", replace(read("list"), "    if (acc.front == kNoDraw && alpha > 0.0) acc.front = f.id;", """#if defined(VIEW_GLASS) && defined(VIEW_RESOLVE)
    if (acc.front == kNoDraw) acc.front = f2h(keptDepth(f.z, gScene.layer->range)) << 16 | (draw + 0x400u);
#else
    if (acc.front == kNoDraw && alpha > 0.0) acc.front = f.id;
#endif"""))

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
    # A kernel of another library that shades from triangle numbers (shade.slang) has the records, and its own push block.
    scene = read("scene")
    emit("scene_types", "#pragma once\n" + scene[scene.index("static const uint kFlagTranslucent"):scene.index("struct SceneParams {")])
    for name in ("raster", "resolve", "shade"):
        emit(name, (here / f"{name}.slang").read_text())

    geom = replace(read("geometry"), "VSOut vsMesh(VSIn i, uint draw : SV_VulkanInstanceID) {", """VSOut vsMesh(uint vid : SV_VertexID) {
    uint draw = gScene.draw;
    uint base = gScene.indices[vid] * 6u;
    VSIn i;
    i.pos = float3(gScene.vertices[base], gScene.vertices[base + 1], gScene.vertices[base + 2]);
    i.nrm = float3(gScene.vertices[base + 3], gScene.vertices[base + 4], gScene.vertices[base + 5]);""")
    # A fragment knows its draw from the pushed block, and carries its triangle instead: what the images on it need.
    geom = replace(geom, "    nointerpolation uint draw : DRAWIDX;", "    nointerpolation uint triangle : TRIANGLE;  // of the draw's")
    geom = replace(geom, "    o.draw = draw;", "    o.triangle = vid / 3u;")
    geom = replace(geom, '#include "tier1_scene.slang"', '#include "tier1_scene.slang"\n#include "images.slang"')
    # A view of engine.lit3d lights what is transparent as it lights the rest.
    geom = replace(geom, "// A surface's own colour at a point:", '''#ifdef VIEW_LIT_THROUGH
#include "lit_through.slang"
#endif

// A surface's own colour at a point:''')
    geom = replace(geom, "// A fragment's premultiplied colour:", """// What the images on the draw make of its record and of the normal at a fragment.
void wearAt(inout DrawRec d, inout VSOut i) {
    if (!hasImages(d)) return;
    uint* at = gScene.indices + 3u * i.triangle;
    const Corners t = cornersAt((uint*)gScene.vertices, uint3(at[0], at[1], at[2]), d);
    float3 n;
    if (wearImages(d, gScene.draws, t, floor(i.pos.xy) + 0.5, float2(gScene.step.size.xy), n)) i.nrm = n;
}

// Which of a pixel's samples see this triangle, of a draw that an image cuts holes into.
uint coverAt(uint triangle, float4 pos) {
    const DrawRec d = gScene.draws[gScene.draw];
    uint* at = gScene.indices + 3u * triangle;
    return cutCover(d, gScene.draws, cornersAt((uint*)gScene.vertices, uint3(at[0], at[1], at[2]), d), uint2(pos.xy), float2(gScene.step.size.xy), gScene.draw, triangle);
}

// A fragment's premultiplied colour:""")
    worn = ("    d.base.rgb = surfaceColour(d, i.value);\n", "    d.base.rgb = surfaceColour(d, i.value);\n    wearAt(d, i);\n")
    geom = replace(geom, *worn)
    emit("tier1_geometry", geom.replace("i.draw", "gScene.draw"))
    # The one shading model, for kernels: from its first function to where fragments begin.
    model = geom[geom.index("[ForceInline]\nfloat ggxD"):geom.index("// What the images on the draw")]
    emit("shading", "#pragma once\n#include \"palladion/mirrored.slang\"\n" + model.replace("gScene.step.", "SHADED->step[0].").replace("gScene.draws[", "SHADED->draws["))
    emit("view_ids", (here / "ids.slang").read_text())
    emit("view_ids_under", "#define VIEW_IDS\n#define VIEW_UNDER\n" + (here / "ids.slang").read_text())
    for name in ("surfaces", "find_surfaces", "lit", "lamps_of", "lit_through", "corners", "images", "surface_image", "find_materials"):
        emit(name, (here / f"{name}.slang").read_text())
    opaque = replace(read("opaque"), *worn)
    opaque = opaque.replace("i.draw", "gScene.draw") + """
struct CutOut {
    float4 color : SV_Target0;
    uint draw : SV_Target1;
    uint cover : SV_Coverage;
};
[shader("fragment")]
CutOut fsCut(VSOut i, bool front : SV_IsFrontFace) {
    CutOut o;
    o.cover = coverAt(i.triangle, i.pos);
    if (o.cover == 0u) discard;
    const OpaqueOut c = opaque<kLightsDynamic>(i, front);
    o.color = c.color;
    o.draw = c.draw;
    return o;
}
"""
    emit("view_opaque", replace(opaque, "    OpaqueOut o;", "    if (culled(gScene.draw, front)) discard;\n    OpaqueOut o;"))
    # The views of engine.shutter: one target, the draw's number in its alpha.
    coded = replace(opaque, "    OpaqueOut o;", "    if (culled(gScene.draw, front)) discard;\n    OpaqueOut o;")
    coded = replace(coded, "    uint draw : SV_Target1;     // r32uint\n", "")
    coded = replace(replace(coded, "    uint draw : SV_Target1;\n", ""), "    o.draw = c.draw;\n", "")
    coded = replace(coded, "    o.draw = gScene.draw + 1u;\n", "    o.color.a = drawCode(gScene.draw, (d.meta.x & kFlagDisplay) != 0);\n")
    emit("view_coded", coded + '\n#include "draw_code.slang"\n')
    # The surfaces under each pixel's nearest one.
    under = replace(coded, "    OpaqueOut o;", "    if (drawOf(gScene.nearest.Load(int3(int2(i.pos.xy), 0)).y) == gScene.draw) discard;\n    OpaqueOut o;")
    emit("view_under", "#define VIEW_UNDER\n" + under + '\n#include "draw_code.slang"\n')
    emit("view_open", (here / "open.slang").read_text())
    emit("draw_code", (here / "draw_code.slang").read_text())
    distinct = (here / "../regions/distinct.slang").read_text()
    emit("distinct", replace(distinct, '"../tier1/half16.slang"', '"half16.slang"'))
    emit("moves", (here / "moves.slang").read_text())
    emit("view_motion", (here / "motion.slang").read_text())
    emit("view_moved", (here / "moved.slang").read_text())
    emit("view_shape", (here / "shape.slang").read_text())
    emit("overlay_record", (here / "../regions/overlay_record.slang").read_text())
    emit("glass_pixel", (here / "glass_pixel.slang").read_text())
    # SV_SampleIndex requires SampleRateShading for the entire SPIR-V module.
    # VulkanCore does not enable it. Keep the gated entries in Metal-only modules.
    build = replace(read("build"), "    int2 p =", """    if (culled(i.draw, front)) return;
    if (isCut(gScene.draws[i.draw])) coverage &= coverAt(i.triangle, i.pos);
    int2 p =""").replace("i.draw", "gScene.draw")
    cards = read("card_build")
    def variants(name, text, ids=""):
        emit(f"view_{name}", text)
        emit(f"view_count_{name}", ids + "#define VIEW_COUNT_LINKS\n" + text)
        emit(f"view_requested_{name}", ids + "#define VIEW_REQUESTED_LINKS\n" + text)

    # VulkanCore's opaque raster holds triangle numbers (ids.slang), Metal's colours and draw numbers.
    ids = "#define VIEW_IDS\n"
    variants("build_metal", build)
    variants("card_build_metal", cards)
    mesh_gate = build.index('    [shader("fragment")] void fsBuildGated')
    build = build[:mesh_gate].rstrip().removesuffix(chr(92)).rstrip() + "\n" + build[build.index("T1_BUILD(,"):]
    cards = cards[:cards.index("// Metal: the node")]
    if "SV_SampleIndex" in build or "SV_SampleIndex" in cards:
        raise ValueError("sample-rate entry in a VulkanCore module")
    variants("build", build, ids)
    variants("card_build", cards, ids)
    emit("view_lit_build", ids + "#define VIEW_LIT_THROUGH\n#define VIEW_COUNT_LINKS\n" +
         replace(build, "    buildWrite(p, gScene.draw << 16,", "    shadingAt(p, gScene.draw, m);\n    buildWrite(p, gScene.draw << 16,"))
    emit("view_lit_card_build", ids + "#define VIEW_LIT_THROUGH\n#define VIEW_COUNT_LINKS\n" + cards)
    emit("view_glass_build", "#define VIEW_GLASS\n#define VIEW_COUNT_LINKS\n" + build)
    emit("view_glass_card_build", "#define VIEW_GLASS\n#define VIEW_COUNT_LINKS\n" + cards)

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
    abuf = '#ifdef VIEW_GLASS\n#include "draw_code.slang"\n#endif\n' + replace(abuf, """    uint od = loadMS(gBuild.opaqueDraw, p, s);
    if (od == 0u) return true;
    float zo = loadMS(gBuild.opaqueDepth, p, s);
    return zs > zo || (zs == zo && draw + 1u > od);""", """#ifdef VIEW_GLASS
    const float code = loadMS(gBuild.opaqueDraw, p, s).w;
    uint od = code == 0.0 ? 0u : drawOf(code) + 1u;
#else
    uint od = loadMS(gBuild.opaqueDraw, p, s);
#endif
    if (od == 0u) return true;
    float zo = loadMS(gBuild.opaqueDepth, p, s);
#ifdef VIEW_IDS
    return zs > zo || (zs == zo && draw > drawOf(gScene.shaded, od));
#else
    return zs > zo || (zs == zo && draw + 1u > od);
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
    for name in ("tail_order", "fours_order", "tail_route", "tail_enqueue", "resolve_pixel", "resolve_store",
                 "pixels", "lists", "samples"):
        emit(name, (here / f"{name}.slang").read_text())
    shallow = resolve[:resolve.index("// A 32-lane group")] + '#include "pixels.slang"\n'
    shallow = replace(shallow, "guard < kMaxWalk", "guard < kReg")
    shallow = replace(shallow, "page < (kMaxWalk + kReg - 1) / kReg", "page < 1")
    lists = shallow + '#include "lists.slang"\n'
    emit("view_shallow", "#define VIEW_RESOLVE\n" + lists)
    emit("view_shade", ids + "#define VIEW_RESOLVE\n" + shallow)
    emit("view_shaded_lists", ids + "#define VIEW_RESOLVE\n" + lists)
    emit("view_opaque_shade", ids + "#define VIEW_RESOLVE\n#define VIEW_OPAQUE_ONLY\n" + shallow)
    # The same where some of the surfaces are opaque tiles of cards' pictures, and what draws those and the others.
    emit("view_shade_cards", ids + "#define VIEW_CARDS\n#define VIEW_RESOLVE\n" + shallow)
    layout = here / "../../cpp/render/coverage2d/include/palladion/render/coverage2d/layer_layout.h"
    emit("layer_layout", layout.read_text())
    emit("coverage2d_layer", replace((here / "../coverage2d/coverage2d_layer.slang").read_text(),
                                     '"../../cpp/render/coverage2d/include/palladion/render/coverage2d/layer_layout.h"', '"layer_layout.slang"'))
    emit("card_picture", (here / "card_picture.slang").read_text())
    emit("flat_walk", (here / "flat_walk.slang").read_text())
    emit("sort_cards", (here / "sort_cards.slang").read_text())
    tiles = (here / "card_tiles.slang").read_text()
    emit("view_card_ids", tiles)
    # The same two over a view's surfaces and lamps' light (lit.slang).
    emit("view_lit", ids + "#define VIEW_LIT\n#define VIEW_RESOLVE\n" + shallow)
    emit("view_opaque_lit", ids + "#define VIEW_LIT\n#define VIEW_RESOLVE\n#define VIEW_OPAQUE_ONLY\n" + shallow)
    # And with light from all round, which reads the table of lobes: apart, so that a frame without it pays nothing.
    emit("view_lit_around", ids + "#define VIEW_LIT\n#define VIEW_AROUND\n#define VIEW_RESOLVE\n" + shallow)
    emit("view_opaque_lit_around", ids + "#define VIEW_LIT\n#define VIEW_AROUND\n#define VIEW_RESOLVE\n#define VIEW_OPAQUE_ONLY\n" + shallow)
    # And with the materials of a package's shaders, which engine.materials has worked out.
    for around in ("", "_around"):
        head = ids + "#define VIEW_LIT\n#define VIEW_MATERIALS\n#define VIEW_RESOLVE\n" + ("#define VIEW_AROUND\n" if around else "")
        emit("view_lit_materials" + around, head + shallow)
        emit("view_opaque_lit_materials" + around, head + "#define VIEW_OPAQUE_ONLY\n" + shallow)
    emit("view_opaque_resolve", "#define VIEW_RESOLVE\n#define VIEW_OPAQUE_ONLY\n" + shallow + '#include "samples.slang"\n')
    emit("view_poison", "#define VIEW_RESOLVE\n#define VIEW_POISON_EXTERIOR\n" + lists)
    emit("view_poison_shade", ids + "#define VIEW_RESOLVE\n#define VIEW_POISON_EXTERIOR\n" + shallow)
    tail = (here / "tail.slang").read_text()
    for limit in (32, 128, 512, 4096):
        emit(f"view_tail_{limit}", f"#define TAIL_LIMIT {limit}u\n" + tail)
        emit(f"view_shaded_tail_{limit}", ids + f"#define TAIL_LIMIT {limit}u\n" + tail)
    fours = (here / "tail_fours.slang").read_text()
    middle = "#define TAIL_LINKS 128\n#define TAIL_PIXELS 1\n" + fours  # tail_args.slang's kMiddlePixels
    emit("view_tail_parallel128", middle)
    emit("view_shaded_tail_parallel128", ids + middle)
    emit("view_tail_parallel32", fours)
    emit("view_shaded_tail_parallel32", ids + fours)
    # The same lists of a view of engine.shutter, and of one that engine.shutter.glass is given: only what a pixel keeps
    # differs.
    for name, glass in (("glass", "#define VIEW_GLASS\n"), ("given", "#define VIEW_GLASS\n#define VIEW_GIVEN\n")):
        for limit in (512, 4096):
            emit(f"view_{name}_tail_{limit}", glass + f"#define TAIL_LIMIT {limit}u\n" + tail)
        emit(f"view_{name}_tail_32", glass + fours)
        emit(f"view_{name}_tail_128", glass + middle)
        emit(f"view_{name}_lists", glass + "#define VIEW_RESOLVE\n" + replace(lists, '#include "pixels.slang"\n', '#include "resolve_pixel.slang"\n'))
    # What shades, once more for the surfaces with images (images.slang).
    for name in SHADES:
        (out / f"view_{name}_images.slang").write_text("#define VIEW_IMAGES\n" + (out / f"view_{name}.slang").read_text())


if __name__ == "__main__":
    generate(*map(Path, sys.argv[1:]))
