"""Build Tier 1's four modules with N2 bindings while both renderers exist.

Share coverage, lighting, the depth and ordering rules, and the sample arithmetic.
The counted variants route long lists to a separate per-pixel sort.
"""
from pathlib import Path
import sys


# engine.lit3d's for the pixels that show one surface: with lists or without, with light from all round or none, of any lamps or
# of suns alone, and with a package's materials; and for the pixels that those leave.
LIT = [form + "lit" + around + suns for form in ("", "opaque_") for around in ("", "_around") for suns in ("", "_suns")]
LIT += [form + "_materials" + around for form in ("lit", "opaque_lit", "lit_left") for around in ("", "_around")] + ["lit_left", "lit_left_around"]
# The modules that shade surfaces, whose draws may have images. CMakeLists.txt and view3d's images_step.cpp list them too.
SHADES = ["opaque", "opaque_lamps", "coded", "under", "see", "glass_see", "tile_draw", "tile_draw_lamps", "plain", "plain_lamps", "shade", "shade_cards", "opaque_shade", "shaded_lists",
          *LIT, "lit_see", "lit_materials_see", "lit_see_metal", "see_metal", "shade_cards_metal",
          "count_build_metal", "requested_build_metal", "see_air", "shade_air", "shade_cards_air", "shade_cards_metal_air", "opaque_shade_air",
          "lit_air", "opaque_lit_air", "lit_around_air", "opaque_lit_around_air", "lit_see_air", "lit_materials_see_air", "lit_see_metal_air",
          "lit_materials_air", "opaque_lit_materials_air", "lit_materials_around_air", "opaque_lit_materials_around_air",
          *(f"shaded_tail_{size}" for size in ("32", "128", "512", "4096", "parallel32", "parallel128"))]

# Those that light a surface in light from all round, for frames in which one has something over it or its gloss drawn out
# (images.slang's SurfaceLayers): CMakeLists.txt and layers_step.cpp list them too.
LAYERED = ["lit_around", "opaque_lit_around", "lit_left_around", "lit_materials_around", "opaque_lit_materials_around", "lit_left_materials_around", "lit_see",
           "lit_around_air", "opaque_lit_around_air", "lit_materials_around_air", "opaque_lit_materials_around_air", "lit_see_air"]


def replace(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f"expected one Tier 1 binding: {old!r}")
    return text.replace(old, new)


def section(text, start, end, body=""):
    a = text.index(start)
    b = text.index(end, a) + len(end)
    return replace(text, text[a:b], body)


written: set[Path] = set()
taken: set[Path] = set()


class Source(type(Path())):
    """A file of the repository. What is read of them, the build learns from a depfile: a list of them beside it falls behind."""

    def read_text(self, *args, **more):
        taken.add(self.resolve())
        return super().read_text(*args, **more)


def put(path: Path, text: str) -> None:
    """Only what changed, or a build would compile every module again for a change to one."""
    written.add(path)
    if not path.exists() or path.read_text() != text:
        path.write_text(text)


def generate(old, out):
    out.mkdir(parents=True, exist_ok=True)
    here = Source(__file__).parent

    def read(name):
        return (old / f"tier1_{name}.slang").read_text()

    def emit(name, text):
        put(out / f"{name}.slang", text.replace("gScene.step.", "gScene.step[0]."))

    # What a step has more here: a draw's place and its look are in the scene and not in the view (places.slang).
    def with_scene(text):
        return replace(text, "    uint4 band;                  // x: first row of the band; y: lights\n", """    uint4 band;                  // x: first row of the band; y: lights
    float4 toClip[4];            // from the step's origin to clip
    float3 originHigh;           // that origin in the scene, as a place has its translation
    float exposure;              // of what a surface gives off
    float3 originLow;
    uint mirrored;               // 1: the view turns front faces round
    uint surfaces;               // how many draws are surfaces: a card's numbers follow them
    uint records;                // of `draws`; after them a bit for each draw: whether it is display-referred
    uint chunks;                 // how many the surfaces' triangles have; the numbers after them are cards', of the pictures
    uint more;                   // whose chunks are so many words after `draws`
    uint copied;                 // the first chunk of a copy's
    uint whole, lobes;           // bytes from `draws` to the view's lamps and to the table of lobes (whole_lamps.slang); 0: none
    uint reach;                  // the same of the table of which lamps light what (light/reach.slang); 0: every one all
""")

    # The GPU tool's include path is shaders/gpu only. Keep the relative includes
    # local to this directory; use the same sources for the depth and half helpers.
    (out / "palladion").mkdir(exist_ok=True)
    emit("palladion/msaa", (old / "../common/palladion/msaa.slang").read_text())
    emit("palladion/tile_list", (old / "../common/palladion/tile_list.slang").read_text())
    emit("palladion/mirrored", (old / "../common/palladion/mirrored.slang").read_text())
    emit("palladion/light_colour", (old / "../common/palladion/light_colour.slang").read_text())
    emit("palladion/looks", (old / "../common/palladion/looks.slang").read_text())
    emit("half16", (old / "half16.slang").read_text())
    for name in ("depth", "card_map"):
        emit("tier1_" + name, read(name))
    # The glass of engine.shutter wants the nearest layer's depth beside its draw: the depth as a half above the draw's
    # code, so that the largest is the nearest, and of equal ones the later draw.
    listed = replace(read("list"), "    float alpha = ba.y;\n", "    float alpha = abs(ba.y);\n")  # its sign: seen.slang
    listed = replace(listed, "    if (displayReferred(draw)) {", "    if (displayReferred(draw) || f.ba >> 31 != 0u) {")
    emit("tier1_list", replace(listed, "    if (acc.front == kNoDraw && alpha > 0.0) acc.front = f.id;", """#if defined(VIEW_GLASS) && defined(VIEW_RESOLVE)
    if (acc.front == kNoDraw) acc.front = f2h(keptDepth(f.z, gScene.layer->range)) << 16 | (draw + 0x400u);
#else
    if (acc.front == kNoDraw && alpha > 0.0) acc.front = f.id;
#endif"""))

    card = read("card")
    glyph = card[card.index("struct CardGlyph {"):card.index("struct CardParams {")]
    card = section(card, "struct CardGlyph {", "ParameterBlock<CardParams> gCard;")
    card = replace(card, "    r.look.base = float4(g.color.rgb, 1.0);\n",
                   "    r.look.base = float4(g.color.rgb, 1.0);\n#ifdef VIEW_LIT_THROUGH\n    shadingCard(g.meta.x);\n#elif defined(VIEW_WHOLE_LAMPS)\n    shadingThing(g.meta.x);\n#endif\n")
    emit("tier1_card", replace(card, "cardVertex(vid);", "cardVertex(gScene.first + vid);"))
    bindings = """
import palladion.gpu.bump;
#ifdef VIEW_RESOLVE
#include "resolve.slang"
#else
""" + glyph + '#include "raster.slang"\n#endif\n'
    bindings += """
[ForceInline]
DrawRec cardOf(uint draw) { return gScene.draws[draw - gScene.step[0].surfaces + 1u]; }  // of a card's number; 0 is nobody's record
bool displayReferred(uint draw) { return (((uint*)(gScene.draws + gScene.step[0].records))[draw >> 5] >> (draw & 31u) & 1u) != 0u; }
// The entity-table slot of a fragment key (draw << 16 | sub-element).
uint entitySlot(uint key) {
    const uint draw = key >> 16;
    return draw < gScene.step[0].surfaces ? draw : cardOf(draw).look.meta.z + (key & 0xFFFFu);
}
"""
    emit("tier1_scene", with_scene(section(read("scene"), "struct SceneParams {", "look.meta.z + (key & 0xFFFFu); }", bindings)))
    # A kernel of another library that shades from triangle numbers (shade.slang) has the records, and its own push block.
    scene = read("scene")
    emit("scene_types", "#pragma once\n" + with_scene(scene[scene.index("static const uint kFlagTranslucent"):scene.index("struct SceneParams {")]))
    for name in ("raster", "resolve", "shade", "places"):
        emit(name, (here / f"{name}.slang").read_text())

    geom = section(read("geometry"), "VSOut vsMesh(VSIn i, uint draw : SV_VulkanInstanceID) {", "\n}\n", """VSOut vsMesh(uint vid : SV_VertexID) {
    const RasterCorner corner = rasterCorner(vid);
    VSOut o = {};
    o.pos = o.clip = kNowhere;
    o.draw = corner.chunk.draw;
    o.triangle = corner.triangle;
    if (corner.at == nullptr) return o;
    const float3 pos = float3(corner.at[0], corner.at[1], corner.at[2]);
    const Placed place = corner.placed();
    o.world = place.point(pos);
    o.pos = o.clip = clipAt(gScene.step, o.world);
    o.nrm = place.normal(float3(corner.at[3], corner.at[4], corner.at[5]));
    o.faces = culledFaces(corner.chunk, place) | (place.mirrored ? kFacesMirrored : 0u);
    if ((corner.chunk.looks & kFlagColoured) != 0u) {
        const Look d = lookOf(gScene.runs, corner.chunk.looks, lookIn(corner.chunk), gScene.step);
        o.value = dot(d.base.rgb, pos) + d.params.y;  // before the model, which may flatten it
    }
    return o;
}
""")
    # A fragment carries its triangle too: one less than its number.
    geom = replace(geom, "    nointerpolation uint draw : DRAWIDX;", """    nointerpolation uint draw : DRAWIDX;
    nointerpolation uint triangle : TRIANGLE;
    nointerpolation uint faces : FACES;  // culledFaces, and:""")
    geom = replace(geom, "struct VSOut {", "static const uint kFacesMirrored = 4u;\nstruct VSOut {")
    geom = replace(geom, '#include "tier1_scene.slang"', '#include "tier1_scene.slang"\n#include "images.slang"')
    geom = replace(geom, "// A fragment's premultiplied colour:", """// Where a triangle's corners are, and a number that it keeps however many are drawn before it.
PER_PIXEL Corners cornersIn(uint triangle, Chunk chunk, Placed place, out uint own) {
    const Mesh mesh = gScene.meshes[chunk.mesh];
    const uint first = chunk.indices + 3u * (triangle & ((1u << gScene.bits) - 1u));
    own = first / 3u;
    return cornersAt(mesh.vertices + chunk.points, uint3(mesh.indices[first], mesh.indices[first + 1], mesh.indices[first + 2]), place, gScene.step);
}
PER_PIXEL Chunk chunkAt(uint triangle) { return gScene.chunks[triangle >> gScene.bits]; }
PER_PIXEL Look lookAt(VSOut i) {
    const Chunk chunk = chunkAt(i.triangle);
    Look d = lookOf(gScene.runs, chunk.looks, lookIn(chunk), gScene.step);
    d.meta.y |= (i.faces & kFacesMirrored) != 0u ? 1u : 0u;
#ifdef VIEW_WHOLE_LAMPS
    shadingThing(i.draw);
#endif
    return d;
}
// Whether a face is one of those that are left out (raster.slang's culledFaces).
PER_PIXEL bool culled(uint faces, bool front) { return (faces & (front ? 1u : 2u)) != 0u; }
// What the images on the draw make of its look and of the normal at a fragment.
PER_PIXEL void wearAt(inout Look d, inout VSOut i) {
    const Chunk chunk = chunkAt(i.triangle);
    if (!hasImages(chunk.looks)) return;
    const Placed place = placeOf(gScene.runs, chunk.places, chunk.place, gScene.step);
    uint own;
    const Corners t = cornersIn(i.triangle, chunk, place, own);
    float3 n;
    if (wearImages(d, place, gScene.draws, t, floor(i.pos.xy) + 0.5, float2(gScene.step.size.xy), n)) i.nrm = n;
}

// Which of a pixel's samples see this triangle, of a draw that an image or a cutter cuts holes into.
PER_PIXEL uint coverAt(uint triangle, float4 pos) {
    const Chunk chunk = chunkAt(triangle);
    const Placed place = placeOf(gScene.runs, chunk.places, chunk.place, gScene.step);
    uint own;
    const Corners t = cornersIn(triangle, chunk, place, own);
    const Look d = lookOf(gScene.runs, chunk.looks, lookIn(chunk), gScene.step);
    const uint2 pixel = uint2(pos.xy);
    const float2 size = float2(gScene.step.size.xy);
    uint cover = isOpened(chunk.looks) ? openCover(d, gScene.draws, t, pixel, size) : 15u;
    if (cover != 0u && isHoled(chunk.looks)) cover &= cutCover(d, gScene.draws, t, pixel, size, chunk.place, own);
    return cover;
}

// A fragment's premultiplied colour:""")
    geom = replace(geom, "    Look d = lookOf(i.draw);", "    Look d = lookAt(i);")
    worn = ("    d.base.rgb = surfaceColour(d, i.value);\n", "    d.base.rgb = surfaceColour(d, i.value);\n    wearAt(d, i);\n")
    geom = replace(geom, *worn)
    geom = replace(geom, "return float4(d.base.rgb * alpha, alpha);", "return float4(underShade(d.base.rgb, true) * alpha, alpha);")
    geom = replace(geom, "sceneRadiance<NL>(d, i.world, i.nrm, front) * alpha", "underShade(sceneRadiance<NL>(d, i.world, i.nrm, front)) * alpha")
    # A view of engine.lit3d lights what is transparent as it lights the rest.
    emit("tier1_geometry", replace(geom, "// A surface's own colour at a point:", '''#ifdef VIEW_LIT_THROUGH
#include "lit_through.slang"
#elif defined(VIEW_WHOLE_LAMPS)
#include "whole_lamps.slang"
#endif

// A surface's own colour at a point:'''))
    # The one shading model, for kernels: from its first function to where fragments begin.
    model = geom[geom.index("[ForceInline]\nfloat ggxD"):geom.index("// Where a triangle's corners are")]
    emit("shading", "#pragma once\n#include \"palladion/mirrored.slang\"\n" + model.replace("gScene.step.", "SHADED->step[0].").replace("gScene.draws[", "SHADED->draws["))
    emit("view_ids", (here / "ids.slang").read_text())
    emit("view_ids_over", "#define VIEW_IDS\n#define VIEW_OVER\n" + (here / "ids.slang").read_text())
    emit("view_ids_under", "#define VIEW_IDS\n#define VIEW_UNDER\n" + (here / "ids.slang").read_text())
    for name in ("edge_types", "edges", "edges_plane", "edges_patches", "finished", "surfaces", "find_surfaces", "lit", "lamps_of", "sent_light", "around_light", "along", "arriving", "lit_through", "whole_lamps", "corners", "corner_values", "triangles", "images", "marks", "mark_cover", "mark_tree", "cutter", "found_point", "found_points", "find_materials", "mirror", "traced", "clear", "clear_exact", "clear_solids", "thrown", "hidden", "traced_sums", "traced_learn", "traced_show", "asked", "asked_groups", "painted_points", "painted_asks", "through_surface", "surface_place", "formula_table", "formula_tiles", "formula_place", "formula_hits", "formula_hits_tape", "place_check", "place_check_tape", "moved_place", "shares"):
        emit(name, (here / f"{name}.slang").read_text())
    for name in ("tile_copies", "tile_draws", "crowd_tiles.h", "copy_values", "copy_finish", "row_stands.h"):
        emit(name, (here / f"{name}.slang").read_text())
    for name, base in (("find_tiles", "find_materials"), ("merge_tiles", "merge_places"), ("gather_tiles", "gather_painted")):
        emit(name, "#define VIEW_PAINTED\n#define VIEW_TILES\n" + (here / f"{base}.slang").read_text())
    emit("find_painted", "#define VIEW_PAINTED\n" + (here / "find_materials.slang").read_text())
    emit("find_through", "#define VIEW_PAINTED\n#define VIEW_THROUGH\n" + (here / "find_materials.slang").read_text())
    emit("gather_painted", "#define VIEW_PAINTED\n" + (here / "gather_painted.slang").read_text())
    emit("bends", (here / "bends.slang").read_text())
    emit("merge_places", (here / "merge_places.slang").read_text())
    emit("merge_through", "#define VIEW_THROUGH\n" + (here / "merge_places.slang").read_text())
    emit("gather_through", "#define VIEW_PAINTED\n#define VIEW_THROUGH\n" + (here / "gather_painted.slang").read_text())
    emit("worn_through", (here / "worn_through.slang").read_text())
    emit("through", (here / "through.slang").read_text())
    opaque = replace(read("opaque"), "    Look d = lookOf(i.draw);", "    Look d = lookAt(i);")
    opaque = replace(opaque, *worn)
    opaque = replace(opaque, "roundHalf3(d.base.rgb)", "roundHalf3(underShade(d.base.rgb, true))")
    opaque = replace(opaque, "roundHalf3(sceneRadiance<NL>(d, i.world, i.nrm, front))", "roundHalf3(underShade(sceneRadiance<NL>(d, i.world, i.nrm, front)))")
    opaque += """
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
    # What Metal draws; and the same for frames with lamps that need whole_lamps.slang, which makes a fragment's code four
    # times as long and every surface slower, in whatever light.
    whole = "#define VIEW_WHOLE_LAMPS\n"
    plain = replace(opaque, "T1_OPAQUE(fsOpaque, kLightsDynamic)\n", """[shader("fragment")] OpaqueOut fsOpaque(VSOut i, bool front : SV_IsFrontFace) {
    if (culled(i.faces, front)) discard;
    return opaque<kLightsDynamic>(i, front);
}
// Of draws whose faces the pass leaves out: without a discard a tile GPU shades no surface that another one hides.
T1_OPAQUE(fsOpaqueFacing, kLightsDynamic)
""")
    plain = replace(plain, "    o.cover = coverAt(i.triangle, i.pos);\n", "    o.cover = culled(i.faces, front) ? 0u : coverAt(i.triangle, i.pos);\n")
    emit("view_opaque", plain)
    emit("view_opaque_lamps", whole + plain)
    # The views of engine.shutter: one target, the draw's number in its alpha.
    coded = replace(opaque, "    OpaqueOut o;", "    if (culled(i.faces, front)) discard;\n    OpaqueOut o;")
    coded = replace(coded, "    uint draw : SV_Target1;     // r32uint\n", "")
    coded = replace(replace(coded, "    uint draw : SV_Target1;\n", ""), "    o.draw = c.draw;\n", "")
    coded = replace(coded, "    o.draw = i.draw + 1u;\n", "    o.color.a = drawCode(i.draw, (d.meta.x & (kFlagDisplay | kFlagGlass)) == kFlagDisplay);\n")
    emit("view_coded", coded + '\n#include "draw_code.slang"\n')
    # The surfaces under each pixel's nearest one.
    under = replace(coded, "    OpaqueOut o;", "    if (drawOf(gScene.nearest.Load(int3(int2(i.pos.xy), 0)).y) == i.draw) discard;\n    OpaqueOut o;")
    emit("view_under", "#define VIEW_UNDER\n" + under + '\n#include "draw_code.slang"\n')
    emit("view_open", (here / "open.slang").read_text())
    # The view's pass over tile memory. Their files in Metal's language lie beside them.
    solid = opaque[opaque.index("struct OpaqueOut"):opaque.index("// One entry point per light count")]
    tile = replace((here / "tile_draw.slang").read_text(), "\nOPAQUE\n", "\n" + solid)
    emit("view_tile_draw", tile)
    emit("view_tile_draw_lamps", whole + tile)
    emit("view_tile_fold", (here / "tile_fold.slang").read_text())
    for name in ("tile_draw", "tile_fold"):
        put(out / f"{name}.metal", (here / f"{name}.metal").read_text())
    # A Mac's plain light (plain_draw.slang): the same draws with what the surface shows beside its light, and the lamp's map.
    drawn = replace(tile, "//! metal tile_draw.metal\n", "//! metal plain_draw.metal\n")
    drawn = replace(drawn, "packHalf2(c.b, c.a), cover)", "blueAnd(c, draw), cover)")
    drawn = replace(drawn, "packHalf2(c.b, c.a), cardLayerKept", "blueAnd(c, meta.x), cardLayerKept")
    drawn = "#define VIEW_PLAIN\n" + drawn + (here / "plain_draw.slang").read_text()
    emit("view_plain", drawn)
    emit("view_plain_lamps", whole + drawn)
    for name in ("sun_map", "sun_arrives", "sun_fit", "plain_end"):
        emit(name, (here / f"{name}.slang").read_text())
    emit("plain_picture", "#define PLAIN_PICTURE\n" + (here / "plain_end.slang").read_text())
    emit("plain_finished", "#define PLAIN_FINISHED\n" + replace((here / "plain_end.slang").read_text(), "//! metal plain_end.metal\n", "//! metal plain_finished.metal\n"))
    # How many layers a sample has is the lower half of the header's second word there.
    layers = (here / "tile_draw.metal").read_text()
    for before, after in (("if (at.header.z == 0u)", "if ((at.header.y & 0xffffu) == 0u)"), ("o.header.z = at.header.z + 1u;", "o.header.y = at.header.y + 1u;")):
        layers = replace(layers, before, after)
    put(out / "plain_draw.metal", layers)
    fold = (here / "tile_fold.metal").read_text()
    end = fold[:fold.index("// A sample's layers from the nearest on")] + (here / "plain_end.metal").read_text()
    for name, context in (("plain_end", ""), ("plain_finished", ", &kernelContext")):  # slangc gives it to the functions that read the block
        put(out / f"{name}.metal", f"#define PLAIN_CONTEXT {context}\n" + end)
    emit("draw_code", (here / "draw_code.slang").read_text())
    emit("one_plane", (here / "one_plane.slang").read_text())
    distinct = (here / "../regions/distinct.slang").read_text()
    emit("distinct", replace(distinct, '"../tier1/half16.slang"', '"half16.slang"'))
    emit("moves", (here / "moves.slang").read_text())
    emit("way_of", (here / "way_of.slang").read_text())
    emit("view_motion", (here / "motion.slang").read_text())
    emit("view_moved", (here / "moved.slang").read_text())
    emit("view_shape", (here / "shape.slang").read_text())
    emit("view_shape_copies", "#define SHAPE_COPIES\n" + (here / "shape.slang").read_text())
    emit("overlay_record", (here / "../regions/overlay_record.slang").read_text())
    emit("glass_pixel", (here / "glass_pixel.slang").read_text())
    emit("glass_samples", (here / "glass_samples.slang").read_text())
    # SV_SampleIndex requires SampleRateShading for the entire SPIR-V module.
    # VulkanCore does not enable it. Keep the gated entries in Metal-only modules.
    build = replace(read("build"), "    int2 p =", """    if (culled(i.faces, front)) return;
    if (isCut(chunkAt(i.triangle).looks)) coverage &= coverAt(i.triangle, i.pos);
    int2 p =""")
    cards = read("card_build")
    def variants(name, text):
        emit(f"view_{name}", text)
        emit(f"view_count_{name}", "#define VIEW_COUNT_LINKS\n" + text)
        emit(f"view_requested_{name}", "#define VIEW_REQUESTED_LINKS\n" + text)

    # VulkanCore's opaque raster holds triangle numbers (ids.slang), Metal's colours and draw numbers; that of a lit view
    # holds triangle numbers on both, as does a view with card pictures.
    ids = "#define VIEW_IDS\n#define VIEW_PLACES\n"
    variants("build_metal", whole + build)
    variants("card_build_metal", whole + cards)
    gated = cards
    cards = cards[:cards.index("// Metal: the node")]
    if "SV_SampleIndex" in cards:
        raise ValueError("sample-rate entry in a VulkanCore module")
    see = (here / "see_through.slang").read_text()
    for name in ("fragments", "place_build", "seen"):
        emit(name, (here / f"{name}.slang").read_text())
    for name, defines in (("", ids), ("lit_", ids + "#define VIEW_LIT_THROUGH\n"), ("glass_", "#define VIEW_GLASS\n#define VIEW_PLACES\n")):
        emit(f"view_{name}see", defines + see)
        emit(f"view_{name}cards", defines + cards)
    emit("view_lit_materials_see", ids + "#define VIEW_LIT_THROUGH\n#define VIEW_MATERIALS\n" + see)
    emit("view_see_metal", ids + whole + "#define VIEW_GATED\n" + see)
    emit("view_cards_metal", ids + whole + gated)
    emit("view_lit_see_metal", ids + "#define VIEW_LIT_THROUGH\n#define VIEW_GATED\n" + see)
    emit("view_lit_cards_metal", ids + "#define VIEW_LIT_THROUGH\n" + gated)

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
    abuf = '#ifdef VIEW_GLASS\n#include "draw_code.slang"\n#endif\n#include "one_plane.slang"\n' + replace(abuf, """bool inFrontOfOpaque(float zs, uint draw, int2 p, int s) {
    uint od = loadMS(gBuild.opaqueDraw, p, s);
    if (od == 0u) return true;
    float zo = loadMS(gBuild.opaqueDepth, p, s);
    return zs > zo || (zs == zo && draw + 1u > od);""", """bool inFrontOfOpaque(float zs, float2 slope, uint draw, int2 p, int s) {
#ifdef VIEW_GLASS
    const float code = loadMS(gBuild.opaqueDraw, p, s).w;
    uint od = code == 0.0 ? 0u : drawOf(code) + 1u;
#else
    uint od = loadMS(gBuild.opaqueDraw, p, s);
#endif
    float zo = loadMS(gBuild.opaqueDepth, p, s);
    if (od == 0u) return zo == 0.0;  // elsewhere the view is not drawn: engine.surfaces.wide's `open`
    if (!onePlane(zs, zo, slope)) return zs > zo;
#ifdef VIEW_IDS
    return draw > drawn(od);
#else
    return draw + 1u > od;
#endif""")
    abuf = replace(abuf, "inFrontOfOpaque(zs, draw, p, s)", "inFrontOfOpaque(zs, dp.slope, draw, p, s)")
    abuf = replace(abuf, "uint b = idx * 8;", "uint b = (idx - 1u) * 8u;")
    # VulkanCore keeps a fragment in four words, a card's with its element and opacity where a surface's has slopes.
    at = abuf.index("// Appends the node of a fragment")
    emit("tier1_abuf", abuf[:at] + """#ifdef VIEW_PLACES
#include "place_build.slang"
#ifdef VIEW_AIR
#include "air.slang"
BodyAt* viewBodies(AirHead* air) { return (BodyAt*)((uint64_t*)gScene.meshes + air->bodies); }
#endif
void buildWrite(int2 p, uint key, float4 c, DepthPlane dp, uint m) {
    uint alpha = f2h(c.a);
    if (alpha == 0u) return;
    const float z = depthAt(dp, float2(p) + 0.5);
    float3 straight = c.rgb / h2f(alpha);
#ifdef VIEW_AIR
    // As see_through.slang's keepSeen.
    AirHead* air = (AirHead*)(gScene.step + 1);
    const AirSum before = airSum(air, float2(p) + 0.5, airDistance(air, z), true, float4(airLean(air, z, dp.slope), 0.0, 0.0));
    if (displayReferred(key >> 16)) straight = airOnShown(air, before).over(straight);
    else {
        const AirFragment a = throughFragment(airOver(before), straight, h2f(alpha));
        const uint other = packOpacity(a.opacity);
        const float behind = z - abs(z) * 0x1p-20;
        if (other != 0u) keepFragment(p, uint4(air->own << 16 | other | m, asuint(behind), packSlopes(behind, dp.slope), packLight(a.other)));
        alpha = f2h(h2f(alpha) * a.share), straight = a.colour;
        if (alpha == 0u) return;
    }
#endif
    uint fine, light;
    packCardLight(straight, fine, light);
    keepFragment(p, uint4((key & 0xffff0000u) | fine | kCard | m, asuint(z), (key & 0xffffu) | alpha << 16, light));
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
        ("        gRes.outDepth.Store(p, loadMS(gRes.opaqueDepth, p, 0));\n", ""),
        ("gRes.outEntity.Store", "if (gRes.entities != nullptr) ENTITY.Store"),
    ]:
        resolve = replace(resolve, before, after)
    emit("view_resolve", "#define VIEW_RESOLVE\n" + resolve)
    for name in ("tail_order", "fours_order", "tail_route", "tail_enqueue", "resolve_pixel", "resolve_store",
                 "pixels", "lists", "samples", "left_over"):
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
    emit("view_shade_cards_metal", ids + whole + "#define VIEW_CARDS\n#define VIEW_CARD_ROWS\n#define VIEW_RESOLVE\n" + shallow)
    # What joins cards that stand in light to a view that engine.lit3d draws, and where their light is asked.
    for name in ("sheet", "sheet_lit", "sheet_places", "sheet_moments", "sheet_light"):
        emit(name, (here / f"{name}.slang").read_text())
    emit("sheet_table", replace((here / "sheet_table.slang").read_text(), '"../shadows/light_place.slang"', '"shadows/light_place.slang"'))
    emit("view_lit_sheets", ids + "#define VIEW_CARDS\n#define VIEW_SHEETS\n#define VIEW_LIT_THROUGH\n#define VIEW_RESOLVE\n" + shallow)
    # The same of frames whose air holds light or mist (air.slang).
    emit("air", (here / "air.slang").read_text())
    emit("air_knots", replace((here / "air_knots.slang").read_text(), '#include "../tier1/half16.slang"\n#include "../common/', '#include "half16.slang"\n#include "'))
    emit("body", (here.parent / "package" / "palladion" / "body.slang").read_text())
    for name in ("developed", "air_meets"):
        emit(name, replace((here / f"{name}.slang").read_text(), '#include "../common/', '#include "'))
    for name in ("its_own", "lines_laid", "lines_over", "lines_halo.h"):
        emit(name, (here / f"{name}.slang").read_text())
    airy = ids + "#define VIEW_AIR\n#define VIEW_RESOLVE\n"
    emit("view_shade_air", airy + shallow)
    emit("view_shade_cards_air", "#define VIEW_CARDS\n" + airy + shallow)
    emit("view_shade_cards_metal_air", whole + "#define VIEW_CARDS\n#define VIEW_CARD_ROWS\n" + airy + shallow)
    emit("view_opaque_shade_air", "#define VIEW_OPAQUE_ONLY\n" + airy + shallow)
    emit("view_lit_air", "#define VIEW_LIT\n" + airy + shallow)
    emit("view_opaque_lit_air", "#define VIEW_LIT\n#define VIEW_OPAQUE_ONLY\n" + airy + shallow)
    emit("view_lit_around_air", "#define VIEW_LIT\n#define VIEW_AROUND\n" + airy + shallow)
    emit("view_opaque_lit_around_air", "#define VIEW_LIT\n#define VIEW_AROUND\n#define VIEW_OPAQUE_ONLY\n" + airy + shallow)
    for name in ("see", "cards", "lit_see", "lit_materials_see", "lit_cards", "lit_sheets", "lit_see_metal", "lit_cards_metal"):
        emit(f"view_{name}_air", "#define VIEW_AIR\n" + (out / f"view_{name}.slang").read_text())
    turning = "../../cpp/render/view3d/include/palladion/render/view3d/turning.h"
    emit("turning", (here / turning).read_text())
    emit("surface_image", replace((here / "surface_image.slang").read_text(), f'"{turning}"', '"turning.slang"'))
    layout = here / "../../cpp/render/coverage2d/include/palladion/render/coverage2d/layer_layout.h"
    emit("layer_layout", layout.read_text())
    emit("layer_cell", (here / "../coverage2d/layer_cell.slang").read_text())
    emit("coverage2d_layer", replace((here / "../coverage2d/coverage2d_layer.slang").read_text(),
                                     '"../../cpp/render/coverage2d/include/palladion/render/coverage2d/layer_layout.h"', '"layer_layout.slang"'))
    for name in ("card_cells", "card_picture", "moment_cards", "cards_over", "card_moments"):
        emit(name, (here / f"{name}.slang").read_text())
    emit("flat_walk", (here / "flat_walk.slang").read_text())
    emit("sort_cards", (here / "sort_cards.slang").read_text())
    tiles = (here / "card_tiles.slang").read_text()
    emit("view_card_ids", tiles)
    # The same two over a view's surfaces and lamps' light (lit.slang). Light from all round reads the table of lobes, and so
    # does a rectangle: apart, so that a frame without them pays nothing; and so are the materials of a package's shaders,
    # which engine.materials has worked out.
    lit = ids + "#define VIEW_LIT\n#define VIEW_RESOLVE\n"
    parts = (("opaque_", "OPAQUE_ONLY"), ("_left", "LEFT"), ("_materials", "MATERIALS"), ("_around", "AROUND"), ("_suns", "SUNS"))
    # Those with materials that ask the air too.
    parts += (("_air", "AIR"),)
    for name in [*LIT, *(f"{form}lit_materials{around}_air" for form in ("", "opaque_") for around in ("", "_around"))]:
        emit(f"view_{name}", lit + "".join(f"#define VIEW_{on}\n" for at, on in parts if at in name) + shallow)
    # The passes that clean a picture's edges (view.cpp's kinds with edges).
    pattern = (here / "../../cpp/render/coverage2d/include/palladion/render/coverage2d/sample_layout.h").read_text()
    xs, ys = ([int(v) for v in pattern.split(f"{n}[64] = {{")[1].split("}")[0].split(",")] for n in ("kG2SampleX", "kG2SampleY"))
    quarters = [sum(1 << k for k in range(64) if (xs[k] >= 64) + 2 * (ys[k] >= 64) == q) for q in range(4)]
    if any(q.bit_count() != 16 for q in quarters):
        raise ValueError("a quarter of a pixel has not sixteen places")
    emit("sample_layout", pattern + "".join(f"static const uint2 kPlaceQuarter{q} = uint2({m & 0xffffffff:#x}u, {m >> 32:#x}u);\n" for q, m in enumerate(quarters)) + "".join(
        f"static const uint2 kPlace{axis}[7] = {{{', '.join(f'uint2({m & 0xffffffff:#x}u, {m >> 32:#x}u)' for m in (sum(1 << k for k in range(64) if at[k] >> b & 1) for b in range(7)))}}};  // whose position there has bit b\n"
        for axis, at in (("X", xs), ("Y", ys))))
    for name in ("pick", "name", "areas", "store"):
        emit(f"edges_{name}", (here / f"edges_{name}.slang").read_text())
    emit("edges_many", "#define EDGES_MANY\n" + (here / "edges_name.slang").read_text())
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
    # Where a frame has something in its air, lines may be among a list's layers.
    for name in ("lists", "tail_512", "tail_4096", "tail_32", "tail_128", "tail_parallel32", "tail_parallel128"):
        emit(f"view_shaded_{name}_air", "#define VIEW_AIR\n" + (out / f"view_shaded_{name}.slang").read_text())
    # The same lists of a view of engine.shutter, and of one that engine.shutter.glass is given: only what a pixel keeps
    # differs.
    for name, glass in (("glass", "#define VIEW_GLASS\n#define VIEW_PLACES\n"), ("given", "#define VIEW_GLASS\n#define VIEW_GIVEN\n#define VIEW_PLACES\n")):
        for limit in (512, 4096):
            emit(f"view_{name}_tail_{limit}", glass + f"#define TAIL_LIMIT {limit}u\n" + tail)
        emit(f"view_{name}_tail_32", glass + fours)
        emit(f"view_{name}_tail_128", glass + middle)
        emit(f"view_{name}_lists", glass + "#define VIEW_RESOLVE\n" + replace(lists, '#include "pixels.slang"\n', '#include "resolve_pixel.slang"\n'))
    for name in ("lists", "tail_32", "tail_128", "tail_512", "tail_4096"):  # and that lays the air over the view's solid things (glass_pixel.slang)
        emit(f"view_given_{name}_air", "#define GLASS_AIR\n" + (out / f"view_given_{name}.slang").read_text())
    # The rays along what surfaces mirror (mirror.slang): where some wear a package's shader, with glass in the way, and with
    # images on what mirrors.
    for materials in ("", "_materials"):
        for glass in ("", "_glass"):
            for images in ("", "_images"):
                first = "".join(f"#define {on}\n" for at, on in ((materials, "VIEW_MATERIALS"), (glass, "GLASS"), (images, "VIEW_IMAGES")) if at)
                if first:
                    emit("mirror" + materials + glass + images, "//! targets spirv\n" + first + '#include "mirror.slang"\n')
                if images:  # and with coats
                    emit("mirror" + materials + glass + "_layers", "//! targets spirv\n#define VIEW_LAYERS\n" + first + '#include "mirror.slang"\n')
    # All the light of a view (traced.slang), the same two ways.
    for name, first in (("traced_images", "#define VIEW_IMAGES\n"), ("traced_glass", "#define GLASS\n"), ("traced_glass_images", "#define GLASS\n#define VIEW_IMAGES\n"),
                        ("traced_asks", "#define GLASS\n#define ASKS\n"), ("traced_asks_images", "#define GLASS\n#define ASKS\n#define VIEW_IMAGES\n")):
        emit(name, "//! targets spirv\n" + first + '#include "traced.slang"\n')
    # What is seen in clear solids (clear.slang): where all have polished faces, and where some don't.
    for name, first in (("clear_images", "#define VIEW_IMAGES\n"), ("clear_dull", "#define VIEW_DULL\n"), ("clear_dull_images", "#define VIEW_DULL\n#define VIEW_IMAGES\n")):
        emit(name, "//! targets spirv\n" + first + '#include "clear.slang"\n')
        emit(name.replace("clear", "clear_exact"), "//! targets spirv\n" + first + '#include "clear_exact.slang"\n')
    emit("thrown_images", "//! targets spirv\n#define VIEW_IMAGES\n#include \"thrown.slang\"\n")
    # What shades, once more for the surfaces with images (images.slang).
    for name in SHADES:
        put(out / f"view_{name}_images.slang", "#define VIEW_IMAGES\n" + (out / f"view_{name}.slang").read_text())
    for name in LAYERED:
        put(out / f"view_{name}_layers.slang", "//! targets spirv\n#define VIEW_LAYERS\n" + (out / f"view_{name}_images.slang").read_text())


if __name__ == "__main__":
    old, out, named, depfile = map(Path, sys.argv[1:])
    generate(Source(old), out)
    if more := written - set(map(Path, named.read_text().splitlines())):  # the build doesn't know that these change
        sys.exit("shaders/view3d/CMakeLists.txt names no " + ", ".join(sorted(str(p.relative_to(out)) for p in more)))
    first = named.read_text().splitlines()[0]  # the command's first output, for which Ninja looks there
    word = lambda path: str(path).replace(" ", "\\ ").replace("#", "\\#").replace("$", "$$")
    depfile.write_text(f"{word(first)}: " + " ".join(map(word, sorted(taken))) + "\n")
