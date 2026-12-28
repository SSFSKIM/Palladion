// What lies painted on a surface (package.fbs SurfaceMark): how much of each mark is there at a place, and of what it is made.
// One function answers every path that asks for a surface, of a pixel or of a ray: it knows no pixel, no neighbour and no shared memory.
#pragma once
#include "palladion/light_colour.slang"
#include "cutter.slang"
#include "surface_image.slang"
#include "mark_cover.slang"
#include "mark_tree.slang"
// view3d/abi.h's: after a draw's cutters a MarkList, then for each mark, the lowest first, the way to it (CutterPlace), a MarkLook, a
// MarkShape and its image; and where they are many a MarkTree.
struct MarkList {
    uint count;
    uint sheet;   // its two sides are told apart
    float glass;  // of a draw that lets light through for good: 1 over how opaque it is by what fades its marks too; else 0
    uint tree;    // so many entries behind this; 0: all are asked, one after another
    uint pad[8];
};
struct MarkLook {
    float3 color;      // as it is stated
    float opacity;
    float3 emission;   // light, with the exposure in it
    float metalness;
    float roughness, coat, coatRoughness;
    uint bits;         // kMark...
};
static const uint kMarkColours = 1u, kMarkMetals = 2u, kMarkRoughens = 4u, kMarkGlows = 8u, kMarkCoats = 16u, kMarkSheer = 32u, kMarkMultiplies = 64u, kMarkShades = 128u,
                  kMarkPictured = 256u, kMarkFromScene = 512u, kMarkFront = 1024u, kMarkBack = 2048u, kMarkCoatRoughens = 4096u;

// What they do to a surface together, one after another: each of its numbers x becomes x * a + b.
struct Marked {
    float3 times, plus;            // of its colour, as it is stated and before it is turned to light's (painted)
    float2 metal, rough, coat, coatRough;
    float glowTimes;
    float3 glow;
    float bare, clear;             // how much of what is seen there no paint is; and how much none gives a colour, a sheer one's too
    float covers;                  // of a place, once painted, that is seen and not seen through
    float3 shade;                  // what is left of the light that leaves it; and of what is display-linear already
    float3 shadeShown;
    bool any;
};
PER_PIXEL Marked unmarked() {
    Marked o;
    o.times = 1.0, o.plus = 0.0, o.metal = o.rough = o.coat = o.coatRough = float2(1.0, 0.0), o.glowTimes = 1.0, o.glow = 0.0, o.bare = o.clear = o.covers = 1.0, o.shade = o.shadeShown = 1.0, o.any = false;
    return o;
}
// A colour with their paint on it. `lit`: it is one of light already, and so is what is given back.
PER_PIXEL float3 painted(Marked m, float3 c, bool lit) { return lit ? toLight(fromLight(c) * m.times + m.plus) : c * m.times + m.plus; }
PER_PIXEL float2 laidOver(float2 x, float share, float v) { return float2(x.x * (1.0 - share), x.y * (1.0 - share) + v * share); }

// A place on a draw, in its own space and in the scene (from where the view's places are counted): `normal`, the smooth one that its corners
// say, outwards; `x` and `y`: how far a pixel or a ray reaches there. `front`: it is seen from the side that the normal looks to.
// `pane`: how much of the place is seen before any paint, of glass less than 1. Paint on it is the more of what is seen there, the clearer
// the glass is, and by that its numbers count beside the glass's.
struct MarkSpot {
    float3 at, normal, x, y;
};
// One more over what they are already.
PER_PIXEL void layMark(inout Marked o, MarkList* list, uint k, MarkSpot own, MarkSpot scene, bool front) {
    CutterPlace* entry = (CutterPlace*)(list + 1) + 4u * k;
    const MarkLook look = *(MarkLook*)(entry + 1);
    MarkSpot s = own;
    if ((look.bits & kMarkFromScene) != 0u) s = scene;
    const CutterPlace to = entry[0];
    const float3 q = to.into(s.at), dx = to.way(s.x), dy = to.way(s.y);
    const MarkShape shape = *(MarkShape*)(entry + 2);
    float share = markWithin(shape, q, dx, dy) * look.opacity;
    if (share <= 0.0) return;
    const float leans = markLeans(to, s.normal);
    if (list->sheet != 0u && (look.bits & ((leans > 0.0) == front ? kMarkFront : kMarkBack)) == 0u) return;
    share *= markFacing(shape, list->sheet != 0u ? abs(leans) : leans);
    float3 c = look.color;
    if ((look.bits & kMarkPictured) != 0u && share > 0.0) {
        const float4 of = markPicture(*(SurfaceImage*)(entry + 3), shape, q, dx, dy);
        c *= of.rgb, share *= of.a;
    }
    if (share <= 0.0) return;
    o.any = true;
    if ((look.bits & kMarkShades) != 0u) {
        o.shade *= 1.0 - share + toLight(c) * share, o.shadeShown *= 1.0 - share + c * share;
        return;
    }
    if ((look.bits & (kMarkSheer | kMarkMultiplies)) == 0u) {
        const float seen = share + (1.0 - share) * o.covers;
        share /= seen, o.covers = seen;
    }
    const float left = 1.0 - share;
    if ((look.bits & kMarkColours) != 0u) {
        if ((look.bits & kMarkMultiplies) != 0u) o.times *= left + c * share, o.plus *= left + c * share;
        else o.times *= left, o.plus = o.plus * left + c * share, o.clear *= left;
    }
    if ((look.bits & kMarkMetals) != 0u) o.metal = laidOver(o.metal, share, look.metalness);
    if ((look.bits & kMarkRoughens) != 0u) o.rough = laidOver(o.rough, share, look.roughness);
    if ((look.bits & kMarkCoats) != 0u) o.coat = laidOver(o.coat, share, look.coat);
    if ((look.bits & kMarkCoatRoughens) != 0u) o.coatRough = laidOver(o.coatRough, share, look.coatRoughness);
    if ((look.bits & kMarkGlows) != 0u) o.glowTimes *= left, o.glow = o.glow * left + look.emission * share;
    if ((look.bits & (kMarkSheer | kMarkMultiplies)) == 0u) o.bare *= left;
}
PER_PIXEL Marked marksAt(MarkList* list, MarkSpot own, MarkSpot scene, bool front, float pane) {
    Marked o = unmarked();
    o.covers = pane;
    const uint count = list->count, tree = list->tree;
    const float reachOwn = 0.5 * (length(own.x) + length(own.y)), reachScene = 0.5 * (length(scene.x) + length(scene.y));
    MarkTree* boxes = nullptr;
    if (tree != 0u) boxes = (MarkTree*)(list + tree);
    uint from = 0u;
    while (true) {
        const NearMarks here = marksNear(boxes, count, from, own.at, reachOwn, scene.at, reachScene);
        for (uint k = 0u; k < here.count; ++k) layMark(o, list, here.at[k], own, scene, front);
        if (!here.more) return o;
        from = here.at[kNearMarks - 1u] + 1u;
    }
}
// What of them lies, lit as paint is, on a surface that gives a picture of its own and takes no light (lit.slang, see_through.slang): so much
// of what is seen, of this base colour, as stated, this metalness and this roughness. What they give off comes on top of it all.
struct MarkedPaint {
    float covers, metal, rough;
    float3 base;
};
PER_PIXEL MarkedPaint paintOf(Marked m) {
    MarkedPaint o;
    o.covers = 1.0 - m.clear;
    const float by = 1.0 / max(o.covers, 1e-6);
    // What one that is sheer doesn't state is there plain paint's too.
    o.base = m.plus * by, o.metal = saturate(m.metal.y * by), o.rough = saturate((m.rough.y + 0.5 * max(m.rough.x - m.clear, 0.0)) * by);
    return o;
}
