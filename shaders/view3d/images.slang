// What the images on a surface (package.fbs, SurfaceMap) make of it at a place of the picture: its colour and alpha, its
// roughness and metalness, the way it faces, how much of the light from all sides arrives, and what it gives off; the
// lines on it (SurfaceLines); and the colours that its corners have, or that the numbers there stand for. Every path that shades a triangle asks here.
// The colours of a lit surface go in as stated and come out as light.
//
// A draw's images are entries among the draws' records (abi.h, ImageHead and SurfaceImage): the first is of what its
// corners hold, and one follows for each kind in meta.x and then in its own furtherKinds, in the order of the kinds, one for the lines, one for what lies over it, one for what
// goes through it, and those of the cutters that take part of it away. A draw without images has the first one, too, where kFlagMore or kFlagOpened is set.
#pragma once
#include "palladion/light_colour.slang"
#include "corner_values.slang"
#include "cutter.slang"
#include "surface_image.slang"
#include "marks.slang"
#ifdef VIEW_LAYERS
#include "light/layers.slang"
#endif
static const uint kImageKinds = 63u;  // of meta.x >> 2
static const uint kFlagMore = 2048u;  // of meta.x, and a chunk's: its entries say more than its images
static const uint kFlagOpened = 4096u;  // likewise: cutters take part of it away
static const uint kWearsShader = 8192u;   // of meta.x
static const uint kFirstImageFrom = 14u, kImagesARecord = 5u;  // of meta.x, above every flag: the record (prepare.h)
static const uint kCutKind = 32u;   // among them, 1 << ImageKind.Cut
enum ImageKind : uint { Color = 0, MetalRough = 1, Normal = 2, Occlusion = 3, Emission = 4, Cut = 5, Specular = 6, Coat = 7, CoatNormal = 8, Anisotropy = 9, Sheen = 10, Translucency = 11, TranslucentColor = 12 };

struct CutterShapes {
    uint shape[4];  // package.fbs, CutterShape
    uint pad[8];
};

struct SurfaceLines {
    float3 color;        // in linear light
    float opacity;
    float2 every, from;  // a line where every * (u, v) + from is a whole number, u and v from 0 to 1
    float width;         // px
    uint pad[3];
};

// What lies over it and how its gloss is drawn out, as stated (cpp's scene::SurfaceLayers).
struct SurfaceLayers {
    float coat, coatRoughness, anisotropy, turn;
    float3 sheen;
    float sheenRoughness;
    uint pad[4];
};
#ifdef VIEW_LAYERS
// The same at a place, with its images: 0 everywhere of a surface that states none.
struct LayersHere {
    float coat, coatRoughness;
    float3 coatNormal;  // in the scene, not yet unit; 0: the surface's own before an image leans it
    float3 sheen;
    float sheenRoughness;
    float anisotropy;
    float3 along;       // the way in which its gloss is drawn out, in the scene
    float turns;        // Layers.turns
    float3 own;         // the surface's normal before an image leans it, not yet unit; 0 where none does
    float3 up;          // the same, from which the coat's leans
};
static LayersHere sLayers = {};
// Held, for a surface shaded with `normal`; `turned`: its normal as an image or its corners have it was turned about for that.
Layers layersHeld(float3 normal, float3 own, bool turned) {
    Layers o;
    o.coat = saturate(sLayers.coat), o.coatRoughness = saturate(sLayers.coatRoughness);
    o.sheen = saturate(sLayers.sheen), o.sheenRoughness = clamp(sLayers.sheenRoughness, 0.01, 1.0);
    o.coatNormal = own;
    if (any(sLayers.coatNormal != 0.0)) {
        // Leant from `own`, which is of all of the pixel that is on the surface, and not from the one triangle's: a level image is no image.
        const float side = turned ? -1.0 : 1.0;
        o.coatNormal = normalize(own + side * (normalize(sLayers.coatNormal) - normalize(sLayers.up)));
    }
    const float3 along = sLayers.along - normal * dot(normal, sLayers.along);
    const float size2 = dot(along, along);
    o.anisotropy = size2 > 1e-8 ? saturate(sLayers.anisotropy) : 0.0;
    o.along = size2 > 1e-8 ? along * rsqrt(size2) : 0.0, o.turns = sLayers.turns;
    return o;
}
#endif
struct SurfaceSheet {
    float3 color;        // what is left of the light that goes through it, as stated;
    float share;         // and how much does
    uint own;            // 1: of the colour that the surface has there; 0: that is all of it
    float straight;      // the share of that which keeps its direction, and GGX's alpha of its lobe; 0: straight on
    float width;
    uint pad[5];
};
// Of a surface that light goes through (kSheet), as wearImages leaves it: the colour of that light, and its share.
static float4 sSheet = 0.0;
static float2 sStraight = 0.0;  // and how much of it goes straight on, in how wide a lobe
// Where what follows a draw's images and lines begins: its layers, its cutters and what is painted onto it.
PER_PIXEL uint pastImages(Look d, ImageHead head) { return 1u + countbits(d.meta.x >> 2 & kImageKinds) + countbits(furtherKinds(head)) + (head.bits & kHeadLines); }
PER_PIXEL uint sheets(ImageHead head) { return (head.bits & kHeadSheet) != 0u ? 1u : 0u; }
PER_PIXEL SurfaceImage* entriesOf(Look d, DrawRec* draws) { return (SurfaceImage*)draws + kImagesARecord * (d.meta.x >> kFirstImageFrom); }

// What cuts holes into a draw: an image, cutters. The raster of triangles' numbers (ids.slang), which is made once, asks too.
PER_PIXEL bool isHoled(uint flags) { return (flags >> 2 & kCutKind) != 0u; }
PER_PIXEL bool isOpened(uint flags) { return (flags & kFlagOpened) != 0u; }

// Whether a package's shader gives its material, whose record engine.materials holds (prepare.h, kWearsShader): of a look
// without images.
bool wearsShader(Look d) { return (d.meta.x & (kImageKinds << 2 | kFlagMore)) == 0u && (d.meta.x & kWearsShader) != 0u; }
// Every module that shades is made twice (bind.py, with_images; cpp's images_step.h), and the one without VIEW_IMAGES is for
// what has none: asking each surface made frames without an image 7 to 10 % slower on an L4.
#ifdef VIEW_IMAGES  // `flags`: a look's meta.x, or a chunk's
PER_PIXEL bool hasImages(uint flags) { return (flags & (kImageKinds << 2 | kFlagMore)) != 0u; }  // or what else the entries say
PER_PIXEL bool leansBy(uint flags) { return (flags >> 2 & 1u << uint(ImageKind.Normal)) != 0u; }
PER_PIXEL bool isCut(uint flags) { return isHoled(flags) || isOpened(flags); }  // not all its samples show
PER_PIXEL bool isSheet(Look d) { return (d.meta.y & kSheet) != 0u; }
// What is painted onto the surface that wearImages was asked of last. A path that shades several forgets it before each.
static Marked sMarked = unmarked();
static float sUnpainted = 1.0;  // its opacity before that
PER_PIXEL void forgetMarks() { sMarked = unmarked(); }
PER_PIXEL float3 underShade(float3 light, bool shown = false) { return light * (shown ? sMarked.shadeShown : sMarked.shade); }
#else
PER_PIXEL void forgetMarks() {}
PER_PIXEL float3 underShade(float3 light, bool shown = false) { return light; }
PER_PIXEL bool hasImages(uint flags) { return false; }
PER_PIXEL bool leansBy(uint flags) { return false; }
PER_PIXEL bool isCut(uint flags) { return false; }
PER_PIXEL bool isSheet(Look d) { return false; }
#endif

// Past a few images a pixel the smallest copy is read whatever the number.
PER_PIXEL float2 imageBy(SurfaceImage m, float2 by) { return clamp(float2(dot(m.u.xy, by), dot(m.v.xy, by)), -8.0, 8.0); }

static const float2 kSamplePlaces[4] = {float2(0.375, 0.125), float2(0.875, 0.375), float2(0.125, 0.625), float2(0.625, 0.875)};

// Which of a pixel's four samples see the triangle, where an image cuts holes into its surface. Seen from near, a sample
// sees it where the image's alpha is over the threshold; where a sample covers many texels, the image also says how much of
// them is no hole (pictures.h, Kind::Cut), and so large a share of the samples sees it. Of the sixteen
// samples of a block of four pixels exactly that share, and which ones another draw, triangle and block has at random, so
// that what lies behind shows through several layers by as much as it should.
PER_PIXEL uint cutCover(Look d, DrawRec* draws, Corners t, uint2 pixel, float2 size, uint draw, uint triangle) {
    SurfaceImage* entry = entriesOf(d, draws);
    const ImageHead head = *(ImageHead*)entry;
    const SurfaceImage m = entry[countbits(d.meta.x >> 2 & kImageKinds)];  // the last kind
    const uint set = m.bits & 1u;
    const float2 a = cornerUv(head, t.vertices, t.at.x, set), b = cornerUv(head, t.vertices, t.at.y, set) - a,
                 c = cornerUv(head, t.vertices, t.at.z, set) - a;
    float3 wx, wy, n, nx, ny;
    sharesAt(t, float2(pixel) + 0.5, size, wx, wy, n, nx, ny);
    // A sample stands for a square of half a pixel's side.
    const float2 dx = imageBy(m, b * wx.y + c * wx.z) * 0.5, dy = imageBy(m, b * wy.y + c * wy.z) * 0.5;
    const float2 texels = texelsOf(m);
    const float far = saturate(log2(max(max(length(dx * texels), length(dy * texels)), 1.0)));
    uint turn = draw * 0x9e3779b9u + triangle;
    turn = (turn ^ turn >> 15) * 0x85ebca6bu + (pixel.x >> 1);
    turn = (turn ^ turn >> 13) * 0xc2b2ae35u + (pixel.y >> 1);
    turn = (turn ^ turn >> 16) * 0x9e3779b1u >> 28;
    const uint block = ((pixel.x ^ pixel.y) & 1u) * 2u + (pixel.y & 1u);
    uint cover = 0u;
    for (uint s = 0u; s < 4u; ++s) {
        const float3 at = n + nx * (kSamplePlaces[s].x - 0.5) + ny * (kSamplePlaces[s].y - 0.5), w = at / (at.x + at.y + at.z);
        const float2 over = nonuniform(m.image).SampleGrad(nonuniform(m.sampler), imageAt(m, a + b * w.y + c * w.z), dx, dy).rg;
        const float some = (float((s ^ turn & 3u) * 4u + (block ^ turn >> 2)) + 0.5) / 16.0;
        if (lerp(over.r, over.g, far) >= lerp(m.strength, some, far)) cover |= 1u << s;
    }
    return cover;
}

// The way in which u grows at a place, `along`, and the side on which v does, as an image that leans a surface needs them. All in the
// scene, so that a surface that is stretched unevenly leans as far as another.
struct CornerFrame {
    float3 up, along;  // unit
    float side;
};
// The three corners' ways, by the set `set` of u and v where they have none and the triangle says one.
PER_PIXEL void cornerWays(ImageHead head, Corners t, uint set, out float4 a, out float4 b, out float4 c) {
    if (hasTangents(head)) a = cornerTangent(head, t.vertices, t.at.x), b = cornerTangent(head, t.vertices, t.at.y), c = cornerTangent(head, t.vertices, t.at.z);
    else a = b = c = triangleTangent(head, t, set);
}
// `onto`: with `upright` for its normal, and not the corners'.
PER_PIXEL CornerFrame cornerFrame(ImageHead head, Corners t, Placed place, float3 w, uint set, bool onto, float3 upright) {
    float4 a, b, e;
    cornerWays(head, t, set, a, b, e);
    const float3 on = a.xyz * w.x + b.xyz * w.y + e.xyz * w.z;
    CornerFrame o;
    o.up = onto ? upright : normalize(place.normal(t.normal(w)));
    o.along = place.way(on);
    o.along -= o.up * dot(o.up, o.along);
    o.along /= max(length(o.along), 1e-30);
    o.side = (a.w + b.w + e.w < 0.0 ? -place.side : place.side);  // most of the three: at a pole no way says one
    return o;
}
// The image's two ways, by u and v: what it says of a direction goes along them, however it lies.
PER_PIXEL float2 alongImage(SurfaceImage m, float2 way) {
    const float2 right = m.u.xy / max(length(m.u.xy), 1e-30), upwards = m.v.xy / -max(length(m.v.xy), 1e-30);
    return right * way.x + upwards * way.y;
}
PER_PIXEL float3 leantBy(SurfaceImage m, CornerFrame f, float3 lean) {
    const float2 by = alongImage(m, lean.xy) * m.strength;
    return f.along * by.x + cross(f.up, f.along) * (f.side * by.y) + f.up * lean.z;
}
// Where a pixel covers many of the image's normals their mean is short by as much as they differ, and the surface as much
// rougher (Toksvig). A little is left out: 8 bits do not hold a length of one.
PER_PIXEL float roughenedBy(SurfaceImage m, float3 lean, float2 dx, float2 dy, float roughness) {
    const float2 texels = texelsOf(m);
    const float covers = max(length(dx * texels), length(dy * texels));
    const float r = clamp(length(lean) + 0.01, 0.1, 1.0), held = saturate(roughness), rough = held * held;
    const float wider = min(2.0 * (1.0 - r) / r * m.strength * m.strength * saturate(covers - 1.0), 0.18);  // as widthInPixel's
    return wider > 0.0 ? sqrt(sqrt(min(rough * rough + wider, 1.0))) : roughness;
}

// Which of a pixel's four samples see the triangle, of a draw that cutters take part of away.
PER_PIXEL uint openCover(Look d, DrawRec* draws, Corners t, uint2 pixel, float2 size) {
    SurfaceImage* entry = entriesOf(d, draws);
    const ImageHead head = *(ImageHead*)entry;
    entry = entry + pastImages(d, head) + (head.bits >> 31) + sheets(head);  // the last two for SurfaceLayers and SurfaceSheet
    const CutterShapes shapes = *(CutterShapes*)entry;
    CutterPlace* places = (CutterPlace*)(entry + 1);
    float3 wx, wy;
    sharesAt(t, float2(pixel) + 0.5, size, wx, wy);
    const float3 px = t.pa * wx.x + t.pb * wx.y + t.pc * wx.z, py = t.pa * wy.x + t.pb * wy.y + t.pc * wy.z;
    uint cover = 15u;
    for (uint c = 0u; c < (head.bits >> kHeadCuts & 7u) && cover != 0u; ++c) {
        const CutterPlace to = places[c];
        const CutterTakes takes = cutterTakes(shapes.shape[c], to, t.pa, t.pb, t.pc, px, py);
        for (uint s = 0u; s < 4u; ++s)
            if ((cover >> s & 1u) != 0u && takes.at(to.into(t.point(t.shares(float2(pixel) + kSamplePlaces[s], size))))) cover &= ~(1u << s);
    }
    return cover;
}

// How much of a square pixel lies on the lines at the whole numbers of `at`, which changes by `by` from this pixel to the
// next ones: as a stroke's edge has it, by the way across the line. Where the lines come so close that their widths would
// run together they fade, and are gone before they could beat with the pixels.
PER_PIXEL float linesCover(float at, float2 by, float width) {
    const float apart = 1.0 / max(length(by), 1e-30), off = abs(at - round(at)) * apart, reach = 0.5 * width;
    const float covered = saturate(min(off + 0.5, reach) - max(off - 0.5, -reach));
    return covered * smoothstep(2.0, 6.0, apart / max(width, 1.0));
}

// A sky's picture (package.fbs, Light.picture) seen from the middle of it along `way`, which changes by wx and wy from this
// pixel to the next: the middle column lies along +Y, a quarter of the picture further right +X, and the top row +Z. The way
// has no seam and no poles, so what the place on the picture changes by is worked out from it.
PER_PIXEL float3 skyAlong(SurfaceImage m, float3 way, float3 wx, float3 wy) {
    static const float kTurn = 0.15915494309;  // 1 / 2 pi
    const float flat2 = max(dot(way.xy, way.xy), 1e-20 * way.z * way.z + 1e-30), flat = sqrt(flat2), all2 = flat2 + way.z * way.z;
    const float2 uv = float2(0.5 + atan2(way.x, way.y) * kTurn, atan2(flat, way.z) * (2.0 * kTurn));
    const float2 about = float2(way.y, -way.x) * (kTurn / flat2), away = way.xy / flat;
    const float2 dx = float2(dot(about, wx.xy), (dot(away, wx.xy) * way.z - flat * wx.z) * (2.0 * kTurn) / all2),
                 dy = float2(dot(about, wy.xy), (dot(away, wy.xy) * way.z - flat * wy.z) * (2.0 * kTurn) / all2);
    return nonuniform(m.image).SampleGrad(nonuniform(m.sampler), uv, clamp(dx, -0.5, 0.5), clamp(dy, -0.5, 0.5)).rgb;
}
// The colours of a scale (package.fbs ColorScale), as scene::scale_list wrote them: worked out where they are asked for, so
// that a surface has the very colour that a formula gives a dot (eval/scales.h ColourScale).
struct ScaleColours {
    DrawRec* draws;
    uint first;
    PER_PIXEL float4 entry(uint i) { return draws[first + (i >> 2)].mvp[i & 3u]; }
    PER_PIXEL float4 stop(uint i) { return entry(3u + i); }  // its number, and its colour in the space that is mixed in

    // The last stop that `n` has reached, or the first: the numbers themselves are compared, as ColourScale::colour does, so
    // that whatever has the number a stop is at has that stop's colour.
    PER_PIXEL uint reached(float n, uint count) {
        uint i = 0u;
        for (uint many = count; many > 1u;) {
            const uint half = many / 2u;
            if (stop(i + half).x <= n) { i += half; many -= half; }
            else many = half;
        }
        return i;
    }
    // In linear light, between a stop and the one after it.
    PER_PIXEL float3 between(float4 a, float4 b, float n, bool ratio, float space) {
        float s = 0.0;
        if (b.x > a.x) s = saturate(ratio ? log(max(n / a.x, 1e-37)) / log(b.x / a.x) : (n - a.x) / (b.x - a.x));
        float3 c = lerp(a.yzw, b.yzw, s);
        if (space == 2.0) {  // OKLab
            const float3 l = c.x + float3(0.3963377774, -0.1055613458, -0.0894841775) * c.y + float3(0.2158037573, -0.0638541728, -1.2914855480) * c.z;
            const float3 v = l * l * l;
            c = float3(4.0767416621, -1.2684380046, -0.0041960863) * v.x + float3(-3.3077115913, 2.6097574011, -0.7034186147) * v.y +
                float3(0.2309699292, -0.3413193965, 1.7076147010) * v.z;
        }
        c = saturate(c);
        return space == 0.0 ? select(c <= 0.04045, c / 12.92, pow((c + 0.055) / 1.055, 2.4)) : c;
    }
    // The colour of the number `n`, which changes by `by` from this pixel to the next: where two colours meet, the mean of
    // those over a pixel's width.
    PER_PIXEL float3 at(float n, float2 by) {
        const float4 head = entry(0u), base = entry(2u);  // how many stops, the space, 1: by ratio and 2: edges, the way; what it is mixed with, and how much
        const uint count = uint(head.x), kind = uint(head.z);
        const float3 none = entry(1u).rgb;
        if (count == 0u || (asuint(n) & 0x7FFFFFFFu) > 0x7149F2CAu) return none;  // no number, or past 1e30
        n *= head.w;
        const bool ratio = (kind & 1u) != 0u;
        const float side = ratio ? sign(stop(0u).x) : 0.0;  // where a number has a ratio to the stops, of what sign it is
        // What the pixel sees goes from n - reach to n + reach, here from -1 to 1: counted from its middle, however large
        // the numbers are.
        const float reach = min(0.5 * length(by), 1e30);
        float seen = 1.0;  // how much of it has a colour
        float3 c = 0.0;
        if (!((kind & 2u) != 0u || side * n < reach && ratio) || !(reach > 2.4e-7 * abs(n))) {
            if (side * n < 0.0) return none;
            const uint i = reached(n, count);
            c = between(stop(i), stop(min(i + 1u, count - 1u)), n, ratio, head.y);
        } else {
            const float zero = clamp(-n / reach, -1.0, 1.0), end = side < 0.0 ? zero : 1.0;
            float from = side > 0.0 ? zero : -1.0;
            seen = 0.5 * (end - from);
            uint i = reached(n + reach * from, count);
            for (uint k = 0u; k < count; ++k, ++i) {
                const float4 a = stop(min(i, count - 1u)), b = stop(min(i + 1u, count - 1u));
                const float to = i + 1u < count ? clamp((b.x - n) / reach, from, end) : end;
                if (to > from) c += between(a, b, n + reach * 0.5 * (from + to), ratio, head.y) * (0.5 * (to - from));
                from = to;
                if (!(to < end)) break;
            }
        }
        if (base.a != 1.0) c = lerp(base.rgb * seen, c, base.a);
        return seen < 1.0 ? c + none * (1.0 - seen) : c;
    }
};

// What is painted onto a look whose images are counted in.
PER_PIXEL void wearMarks(inout Look d, Marked m, bool lit) {
    d.base.rgb = painted(m, d.base.rgb, lit);
    d.params.x = saturate(d.params.x) * m.metal.x + m.metal.y;
    d.params.w *= m.bare;  // paint mirrors as most things do
    d.emission = float4(d.emission.rgb * m.glowTimes + m.glow, saturate(d.emission.w) * m.rough.x + m.rough.y);
}
// What is painted there. `stated`: how opaque the surface is by itself; `pane`: that, of glass, but for what fades its paint too; else 0.
PER_PIXEL Marked marksOn(Look d, ImageHead head, Placed place, DrawRec* draws, Corners t, float3 w, float3 wx, float3 wy, float stated, out float pane) {
    MarkList* list = (MarkList*)(entriesOf(d, draws) + pastImages(d, head) + (head.bits >> 31) + sheets(head) + ((d.meta.x & kFlagOpened) != 0u ? 1u + (head.bits >> kHeadCuts & 7u) : 0u));
    const MarkSpot own = { t.point(w), t.normal(w), t.point(wx), t.point(wy) };
    const MarkSpot scene = { place.point(own.at), place.normal(own.normal), place.way(own.x), place.way(own.y) };
    pane = saturate(stated * list->glass);
    return marksAt(list, own, scene, t.front != place.mirrored, pane > 0.0 ? pane : 1.0);
}
// By how much paint makes another triangle of the draw more opaque where that is seen, at `p` as wearImages has it. By its chunk it has
// entries: a look with a shader of its own doesn't say so.
PER_PIXEL float paintStops(Look d, Placed place, DrawRec* draws, Corners t, float2 p, float2 size) {
    const ImageHead head = *(ImageHead*)entriesOf(d, draws);
    if ((head.bits & kHeadMarks) == 0u) return 1.0;
    float3 wx, wy;
    const float3 past = sharesAt(t, p, size, wx, wy);
    float pane;
    const Marked m = marksOn(d, head, place, draws, t, nearestIn(past, wx, wy), wx, wy, d.base.a, pane);
    return pane > 0.0 ? m.covers / pane : 1.0;
}
// `d` gets what its images say at `p`, in pixels of a picture of `size`; params.z the share of the light from all
// sides that does not arrive. True where an image leans the surface: `normal` is then its normal in the scene. `onto`: the
// surface is seen where its corners have the shares `moved`, and not where the triangle is (moved_place.slang), and its normal
// there, without an image, is `upright`.
PER_PIXEL bool wearImagesAt(inout Look d, Placed place, DrawRec* draws, Corners t, float3 past, float3 wx, float3 wy, out float3 normal, bool onto = false, float3 upright = 0.0);
PER_PIXEL bool wearImages(inout Look d, Placed place, DrawRec* draws, Corners t, float2 p, float2 size, out float3 normal, bool onto = false, float3 moved = 0.0, float3 upright = 0.0) {
    float3 wx, wy, w = sharesAt(t, p, size, wx, wy);
    return wearImagesAt(d, place, draws, t, onto ? moved : w, wx, wy, normal, onto, upright);
}
// The same where the corners' shares are `past`, averaged over what `wx` and `wy` change them by.
PER_PIXEL bool wearImagesAt(inout Look d, Placed place, DrawRec* draws, Corners t, float3 past, float3 wx, float3 wy, out float3 normal, bool onto, float3 upright) {
    const float3 w = onto ? past : nearestIn(past, wx, wy);  // a pixel's centre may lie outside of what it sees
    normal = 0.0;
#ifdef VIEW_IMAGES
    forgetMarks();
#endif
    const float stated = d.base.a;
    SurfaceImage* entry = entriesOf(d, draws);
    const ImageHead head = *(ImageHead*)entry;
    if ((head.bits & kHeadSky) != 0u) {  // past its edge a face of the box goes on to where the next one's points lie the same way
        const SurfaceImage m = entry[1];
        d.base.rgb = toLight(d.emission.rgb * skyAlong(m, t.point(past), t.point(wx), t.point(wy)));  // radiance, as it was stated
        return false;
    }
    const uint apart = head.bits >> kHeadStride & 0xffu;
    if ((head.bits & kHeadScale) != 0u) {
        const float3 n = head.value == 0u ? float3(t.pa[apart], t.pb[apart], t.pc[apart])
                                          : float3(asfloat(t.vertices[head.value + apart * t.at.x]), asfloat(t.vertices[head.value + apart * t.at.y]),
                                                   asfloat(t.vertices[head.value + apart * t.at.z]));
        const ScaleColours scale = { draws, head.place[0] };
        // From the first corner's on, so that a triangle whose corners have one number has that very number all over.
        const float2 more = n.yz - n.x;
        d.base.rgb = scale.at(n.x + dot(more, w.yz), float2(dot(more, wx.yz), dot(more, wy.yz)));
    } else if (head.value != 0u) {
        const float3 n = float3(asfloat(t.vertices[head.value + apart * t.at.x]), asfloat(t.vertices[head.value + apart * t.at.y]),
                                asfloat(t.vertices[head.value + apart * t.at.z]));
        const float at = saturate(dot(n, w) * asfloat(head.place[0]) + asfloat(head.place[1])) * 255.0;
        const uint i = min(uint(at), 254u);  // tier1_geometry.slang's colours: 256, four to a record
        d.base.rgb = lerp(draws[d.meta.w + (i >> 2)].mvp[i & 3u].rgb, draws[d.meta.w + (i + 1u >> 2)].mvp[i + 1u & 3u].rgb, at - float(i));
    }
    if (head.color != 0u) {
        const float4 c = cornerColour(head.skin + head.color, t.at.x) * w.x + cornerColour(head.skin + head.color, t.at.y) * w.y +
                         cornerColour(head.skin + head.color, t.at.z) * w.z;
        d.base.rgb *= c.rgb;
        if ((d.meta.x & 1u) != 0u) d.base.a *= c.a;
    }
    float4 sheet = 1.0;  // what the images make of it
    bool leans = false;
    uint have = 2u;
    float2 uv = 0.0, ux = 0.0, uy = 0.0;
    // The cut's entry is the last of the flags' kinds, and nothing here reads it.
    const uint told = d.meta.x >> 2 & kImageKinds, more = furtherKinds(head);
#ifdef VIEW_LAYERS
    float2 drawnTo = float2(1.0, 0.0);
    float sinTurn = 0.0, cosTurn = 1.0;
    if ((head.bits & kHeadLayers) != 0u) {
        const SurfaceLayers l = *(SurfaceLayers*)(entry + 1 + countbits(told) + countbits(more) + (head.bits & kHeadLines));
        sLayers.coat = l.coat, sLayers.coatRoughness = l.coatRoughness, sLayers.sheen = l.sheen, sLayers.sheenRoughness = l.sheenRoughness;
        sLayers.anisotropy = l.anisotropy;
        sinTurn = sin(l.turn), cosTurn = cos(l.turn);
    }
#endif
    for (uint kinds = more == 0u ? told & ~kCutKind : told | more; kinds != 0u; kinds &= kinds - 1u) {
        const SurfaceImage m = *++entry;
        if ((kinds & ~(kinds - 1u)) == kCutKind) continue;
        if ((m.bits & 1u) != have) {
            have = m.bits & 1u;
            const float2 a = cornerUv(head, t.vertices, t.at.x, have), b = cornerUv(head, t.vertices, t.at.y, have) - a,
                         c = cornerUv(head, t.vertices, t.at.z, have) - a;
            uv = a + b * w.y + c * w.z;
            ux = b * wx.y + c * wx.z, uy = b * wy.y + c * wy.z;
        }
        const float2 dx = imageBy(m, ux), dy = imageBy(m, uy);
        const float4 c = nonuniform(m.image).SampleGrad(nonuniform(m.sampler), imageAt(m, uv), dx, dy);
        switch (ImageKind(firstbitlow(kinds))) {
            case ImageKind::Color:
                d.base.rgb *= c.rgb;
                if ((m.bits & 2u) != 0u) d.base.a *= c.a;
                break;
            case ImageKind::MetalRough:
                d.emission.w *= c.g;
                d.params.x *= c.b;
                break;
            case ImageKind::Normal: {
                const float3 lean = c.rgb * 2.0 - 1.0;
                const CornerFrame f = cornerFrame(head, t, place, w, have, onto, upright);
                normal = leantBy(m, f, lean);
#ifdef VIEW_LAYERS
                sLayers.own = f.up;
#endif
                d.emission.w = roughenedBy(m, lean, dx, dy, d.emission.w);
                leans = true;
                break;
            }
            case ImageKind::Occlusion:
                d.params.z = m.strength * (1.0 - c.r);
                break;
            case ImageKind::Emission:
                d.emission.rgb *= c.rgb;
                if (emissionTurnsAtPixel(d.meta.x)) d.emission.rgb = toLight(d.emission.rgb);
                break;
            case ImageKind::Specular:
                d.params.w = specularOf(d) * c.a - 1.0;
                break;
            case ImageKind::Translucency:
                sheet.a = c.a;
                break;
            case ImageKind::TranslucentColor:
                sheet.rgb = c.rgb;
                break;
#ifdef VIEW_LAYERS
            case ImageKind::Coat:
                sLayers.coat *= c.r, sLayers.coatRoughness *= c.g;
                break;
            case ImageKind::CoatNormal: {
                const float3 lean = c.rgb * 2.0 - 1.0;
                const CornerFrame f = cornerFrame(head, t, place, w, have, onto, upright);
                sLayers.coatNormal = leantBy(m, f, lean), sLayers.up = f.up;
                sLayers.coatRoughness = roughenedBy(m, lean, dx, dy, sLayers.coatRoughness);
                break;
            }
            case ImageKind::Anisotropy: {
                drawnTo = alongImage(m, c.rg * 2.0 - 1.0), sLayers.anisotropy *= c.b;
                break;
            }
            case ImageKind::Sheen:
                sLayers.sheen *= c.rgb, sLayers.sheenRoughness *= c.a;
                break;
#endif
            default: break;
        }
    }
    if ((head.bits & kHeadLines) != 0u) {  // a formula's, whose u and v are one set
        const SurfaceLines l = *(SurfaceLines*)(entriesOf(d, draws) + 1 + countbits(told) + countbits(more));
        const float2 a = cornerUv(head, t.vertices, t.at.x, 0u), b = cornerUv(head, t.vertices, t.at.y, 0u) - a,
                     c = cornerUv(head, t.vertices, t.at.z, 0u) - a;
        // Lines run on past the triangle's edge, or they would break where two meet. Where a triangle is seen so much from
        // the side that this leads far, they are too close to be seen.
        const float2 at = (a + b * past.y + c * past.z) * l.every + l.from;
        const float2 dx = (b * wx.y + c * wx.z) * l.every, dy = (b * wy.y + c * wy.z) * l.every;
        const float along = linesCover(at.x, float2(dx.x, dy.x), l.width), across = linesCover(at.y, float2(dx.y, dy.y), l.width);
        d.base.rgb = lerp(d.base.rgb, l.color, (along + across - along * across) * l.opacity);
    }
    if ((head.bits & kHeadSheet) != 0u) {
        const SurfaceSheet s = *(SurfaceSheet*)(entriesOf(d, draws) + 1 + countbits(told) + countbits(more) + (head.bits & kHeadLines) + (head.bits >> 31));
        sheet *= float4(s.color, s.share);
        sSheet = float4(toLight(s.own != 0u ? sheet.rgb * d.base.rgb : sheet.rgb), sheet.a), sStraight = float2(s.straight, s.width);
    }
    if (lookTurnsAtPixel(d.meta.x)) d.base.rgb = toLight(d.base.rgb);  // whole now
#ifdef VIEW_IMAGES
    sUnpainted = d.base.a;
    if ((head.bits & kHeadMarks) != 0u) {
        float pane;
        sMarked = marksOn(d, head, place, draws, t, w, wx, wy, stated, pane);
        const float3 bare = d.base.rgb;
        if (sMarked.any) wearMarks(d, sMarked, (d.meta.x & LOOK_SHOWN) == 0u);
        // Paint on a thin sheet dyes the light that goes through as it does what the surface itself sends back.
        if (sMarked.any && (head.bits & kHeadSheet) != 0u) sSheet.rgb = saturate(sSheet.rgb * d.base.rgb / max(bare, 1e-4));
        // Paint hides what lies behind a pane, and goes as the pane goes: what an image leaves out has none, and what fades takes it along.
        if (pane > 0.0) d.base.a *= sMarked.covers / pane;
    }
#endif
#ifdef VIEW_LAYERS
    sLayers.sheen = toLight(sLayers.sheen);
#ifdef VIEW_IMAGES
    if (sMarked.any) {
        sLayers.coat = saturate(sLayers.coat) * sMarked.coat.x + sMarked.coat.y, sLayers.coatRoughness = saturate(sLayers.coatRoughness) * sMarked.coatRough.x + sMarked.coatRough.y;
        sLayers.sheen *= sMarked.bare, sLayers.anisotropy *= sMarked.bare;
    }
#endif
    if (sLayers.anisotropy > 0.0) {  // no way at all is the first one
        const CornerFrame f = cornerFrame(head, t, place, w, 0u, onto, upright);
        // How far the corners' ways turn from this pixel to the next, as an even spread of so wide an angle.
        float4 ways[3];
        cornerWays(head, t, 0u, ways[0], ways[1], ways[2]);
        const float3 a = ways[0].xyz, b = ways[1].xyz, c = ways[2].xyz;
        // By how long the way is here: about a pole, which has none, its corners' run together as they do to the middle of a ring.
        const float3 on = a * w.x + b * w.y + c * w.z;
        const float size2 = max(dot(on, on), 1e-30);
        float3 ax = a * wx.x + b * wx.y + c * wx.z, ay = a * wy.x + b * wy.y + c * wy.z;
        ax -= on * (dot(ax, on) / size2), ay -= on * (dot(ay, on) / size2);
        sLayers.turns = min(max(dot(ax, ax), dot(ay, ay)) / (12.0 * size2), 0.5);
        const float held = dot(drawnTo, drawnTo);  // short where a pixel covers an image's different ways
        if (held < 1e-4) drawnTo = float2(1.0, 0.0);
        else sLayers.turns = max(sLayers.turns, saturate(0.98 - held) * 0.5);
        sLayers.along = f.along * (drawnTo.x * cosTurn - drawnTo.y * sinTurn) + cross(f.up, f.along) * (f.side * (drawnTo.x * sinTurn + drawnTo.y * cosTurn));
    }
#endif
    return leans;
}
