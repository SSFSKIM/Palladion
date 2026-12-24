"""Build Tier 1's four modules with N2 bindings while both renderers exist.

Share coverage, lighting, the depth and ordering rules, and the sample arithmetic.
The counted variants route long lists to a separate per-pixel sort.
"""
from pathlib import Path
import sys


# The modules that shade surfaces, whose draws may have images. CMakeLists.txt and view3d's images_step.cpp list them too.
SHADES = ["opaque", "coded", "under", "see", "glass_see", "shade", "shade_cards", "opaque_shade", "lit", "opaque_lit", "shaded_lists",
          "count_build_metal", "requested_build_metal", "see_air", "shade_air", "shade_cards_air", "opaque_shade_air", "lit_air", "opaque_lit_air", "glass_see_air",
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
    geom = replace(geom, """    float alpha = d.base.a;
    d.base.rgb = surfaceColour(d, i.value);
""", """    d.base.rgb = surfaceColour(d, i.value);
    wearAt(d, i);
    float alpha = d.base.a;
""")
    emit("tier1_geometry", geom.replace("i.draw", "gScene.draw"))
    # The one shading model, for kernels: from its first function to where fragments begin.
    model = geom[geom.index("[ForceInline]\nfloat ggxD"):geom.index("// What the images on the draw")]
    emit("shading", "#pragma once\n" + model.replace("gScene.step.", "SHADED->step[0].").replace("gScene.draws[", "SHADED->draws["))
    emit("view_ids", (here / "ids.slang").read_text())
    for name in ("surfaces", "find_surfaces", "lit", "corners", "images"):
        emit(name, (here / f"{name}.slang").read_text())
    opaque = replace(read("opaque"), "    d.base.rgb = surfaceColour(d, i.value);\n", "    d.base.rgb = surfaceColour(d, i.value);\n    wearAt(d, i);\n")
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
    for name in ("draw_code", "kept_depth"):
        emit(name, (here / f"{name}.slang").read_text())
    distinct = (here / "../regions/distinct.slang").read_text()
    emit("distinct", replace(distinct, '"../tier1/half16.slang"', '"half16.slang"'))
    emit("view_motion", (here / "motion.slang").read_text())
    emit("view_shape", (here / "shape.slang").read_text())
    emit("overlay_record", (here / "../regions/overlay_record.slang").read_text())
    emit("glass_pixel", (here / "glass_pixel.slang").read_text())
    # SV_SampleIndex requires SampleRateShading for the entire SPIR-V module.
    # VulkanCore does not enable it. Keep the gated entries in Metal-only modules.
    build = replace(read("build"), "    int2 p =", """    if (culled(i.draw, front)) return;
    if (isCut(gScene.draws[i.draw])) coverage &= coverAt(i.triangle, i.pos);
    int2 p =""").replace("i.draw", "gScene.draw")
    cards = read("card_build")
    def variants(name, text):
        emit(f"view_{name}", text)
        emit(f"view_count_{name}", "#define VIEW_COUNT_LINKS\n" + text)
        emit(f"view_requested_{name}", "#define VIEW_REQUESTED_LINKS\n" + text)

    # VulkanCore's opaque raster holds triangle numbers (ids.slang), Metal's colours and draw numbers.
    ids = "#define VIEW_IDS\n#define VIEW_PLACES\n"
    variants("build_metal", build)
    variants("card_build_metal", cards)
    cards = cards[:cards.index("// Metal: the node")]
    if "SV_SampleIndex" in cards:
        raise ValueError("sample-rate entry in a VulkanCore module")
    emit("view_cards", ids + cards)
    emit("view_see", ids + (here / "see_through.slang").read_text())
    for name in ("places", "place_build", "seen"):
        emit(name, (here / f"{name}.slang").read_text())
    emit("view_glass_see", "#define VIEW_GLASS\n#define VIEW_PLACES\n" + (here / "see_through.slang").read_text())
    emit("view_glass_cards", "#define VIEW_GLASS\n#define VIEW_PLACES\n" + cards)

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
    abuf = replace(abuf, "uint b = idx * 8;", "uint b = (idx - 1u) * 8u;")
    # VulkanCore keeps a fragment in four words, a card's with its element and opacity where a surface's has slopes.
    at = abuf.index("// Appends the node of a fragment")
    emit("tier1_abuf", abuf[:at] + """#ifdef VIEW_PLACES
#include "place_build.slang"
#ifdef VIEW_AIR
#include "air.slang"
#endif
void buildWrite(int2 p, uint key, float4 c, DepthPlane dp, uint m) {
    uint alpha = f2h(c.a);
    if (alpha == 0u) return;
    const float z = depthAt(dp, float2(p) + 0.5);
    float3 straight = c.rgb / h2f(alpha);
#ifdef VIEW_AIR
    // As see_through.slang's keepSeenInAir.
    AirHead* air = (AirHead*)(gScene.step + 1);
    const bool display = (gScene.draws[key >> 16].meta.x & kFlagDisplay) != 0u;
    const AirFragment a = throughFragment(airTo(air, float2(p) + 0.5, airDistance(air, z)), straight, display, h2f(alpha));
    const uint less = packLess(a.opacity);
    const float behind = z - abs(z) * 0x1p-20;
    if (shareOf(less) > 0.0) keepFragment(p, uint4((air->kinds + (display ? 0u : 1u)) << 16 | less | m, asuint(behind), packSlopes(behind, dp.slope), packLight(a.other)));
    alpha = f2h(h2f(alpha) * a.share), straight = a.colour;
    if (alpha == 0u) return;
#endif
    keepFragment(p, uint4((key & 0xffff0000u) | kCard | m, asuint(z), (key & 0xffffu) | alpha << 16, packLight(straight)));
}
#else
""" + abuf[at:] + "#endif\n")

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
        ("gRes.outEntity.Store", "if (gRes.entities != nullptr) ENTITY.Store"),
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
    # The same of frames whose air holds light or mist (air.slang).
    emit("air", (here / "air.slang").read_text())
    airy = ids + "#define VIEW_AIR\n#define VIEW_RESOLVE\n"
    emit("view_shade_air", airy + shallow)
    emit("view_shade_cards_air", "#define VIEW_CARDS\n" + airy + shallow)
    emit("view_opaque_shade_air", "#define VIEW_OPAQUE_ONLY\n" + airy + shallow)
    emit("view_lit_air", "#define VIEW_LIT\n" + airy + shallow)
    emit("view_opaque_lit_air", "#define VIEW_LIT\n#define VIEW_OPAQUE_ONLY\n" + airy + shallow)
    emit("view_cards_air", "#define VIEW_AIR\n" + ids + cards)
    emit("view_see_air", "#define VIEW_AIR\n" + ids + (here / "see_through.slang").read_text())
    emit("view_motion_air", "#define VIEW_AIR\n" + (here / "motion.slang").read_text())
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
    # The same lists of a view of engine.shutter: only what a pixel keeps differs.
    for limit in (512, 4096):
        emit(f"view_glass_tail_{limit}", f"#define VIEW_GLASS\n#define VIEW_PLACES\n#define TAIL_LIMIT {limit}u\n" + tail)
    emit("view_glass_tail_32", "#define VIEW_GLASS\n#define VIEW_PLACES\n" + fours)
    emit("view_glass_tail_128", "#define VIEW_GLASS\n#define VIEW_PLACES\n" + middle)
    emit("view_glass_lists", "#define VIEW_GLASS\n#define VIEW_PLACES\n#define VIEW_RESOLVE\n" + replace(lists, '#include "pixels.slang"\n', '#include "resolve_pixel.slang"\n'))
    for name in ("see", "cards", "lists", "tail_32", "tail_128", "tail_512", "tail_4096"):
        emit(f"view_glass_{name}_air", "#define VIEW_AIR\n" + (out / f"view_glass_{name}.slang").read_text())
    # What shades, once more for the surfaces with images (images.slang).
    for name in SHADES:
        (out / f"view_{name}_images.slang").write_text("#define VIEW_IMAGES\n" + (out / f"view_{name}.slang").read_text())


if __name__ == "__main__":
    generate(*map(Path, sys.argv[1:]))
