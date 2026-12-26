// What the images on a surface (package.fbs, SurfaceMap) make of it at a place of the picture: its colour and alpha, its
// roughness and metalness, the way it faces, how much of the light from all sides arrives, and what it gives off; the
// lines on it (SurfaceLines); and the colours that its corners have, or that the numbers there stand for. Every path that shades a triangle asks here.
// The colours of a lit surface go in as stated and come out as light.
//
// A draw's images are entries among the draws' records (abi.h, ImageHead and SurfaceImage): the first is of what its
// corners hold, and one follows for each kind in meta.x, in the order of the kinds, and one for the lines. A draw without images has the first one, too, where kFlagMore is set.
#pragma once
#include "palladion/light_colour.slang"
#include "corners.slang"
#include "surface_image.slang"
static const uint kImageKinds = 63u;  // of meta.x >> 2
static const uint kFlagMore = 2048u;  // of meta.x, and a chunk's: its entries say more than its images
static const uint kFirstImageFrom = 12u;  // of meta.x, above every flag (prepare.h)
static const uint kCutKind = 32u;   // among them, 1 << ImageKind.Cut
enum ImageKind : uint { Color = 0, MetalRough = 1, Normal = 2, Occlusion = 3, Emission = 4, Cut = 5 };

static const uint kLinesFollow = 1u, kShowsSky = 2u;  // of ImageHead.more
struct ImageHead {
    uint uv[2];          // the corners' u and v, in words from the draw's vertices: two sets
    uint tangent;        // likewise four a corner
    uint across, down;   // of a surface given as a formula, the samples of its grid instead; 0 for a mesh
    uint more;           // kLinesFollow: SurfaceLines come after the images; kShowsSky: its image is a sky's, which is read
                         // by the direction from the middle of what shows it
    uint color;          // as uv: linear r, g, b and opacity at each corner, or 0
    uint value, stride;  // as uv: a number at each corner, this many words apart, that the surface's colour follows; or 0
    float scale, shift;  // which make its place in the colours of it
    uint list;           // the first record of a scale's colours (ScaleColours), or 0; without `value`, `stride` is then the
                         // coordinate before the model that it takes for its number
};

struct SurfaceLines {
    float3 color;        // in linear light
    float opacity;
    float2 every, from;  // a line where every * (u, v) + from is a whole number, u and v from 0 to 1
    float width;         // px
    uint pad[3];
};

// Whether a package's shader gives its material, whose record engine.materials holds (prepare.h, kWearsShader): of a look
// without images, whose first entry's place the bit takes.
bool wearsShader(Look d) { return (d.meta.x & (kImageKinds << 2 | kFlagMore)) == 0u && (d.meta.x >> kFirstImageFrom & 1u) != 0u; }
// Every module that shades is made twice (bind.py, with_images; cpp's images_step.h), and the one without VIEW_IMAGES is for
// what has none: asking each surface made frames without an image 7 to 10 % slower on an L4.
#ifdef VIEW_IMAGES  // `flags`: a look's meta.x, or a chunk's
PER_PIXEL bool hasImages(uint flags) { return (flags & (kImageKinds << 2 | kFlagMore)) != 0u; }  // or what else the entries say
PER_PIXEL bool leansBy(uint flags) { return (flags >> 2 & 1u << uint(ImageKind.Normal)) != 0u; }
PER_PIXEL bool isCut(uint flags) { return (flags >> 2 & kCutKind) != 0u; }
#else
PER_PIXEL bool hasImages(uint flags) { return false; }
PER_PIXEL bool leansBy(uint flags) { return false; }
PER_PIXEL bool isCut(uint flags) { return false; }
#endif

PER_PIXEL float2 cornerUv(ImageHead h, uint* vertices, uint i, uint set) {
    if (h.across != 0u) return float2(i % h.across, i / h.across) / float2(h.across - 1u, h.down - 1u);
    uint* at = vertices + h.uv[set] + 2u * i;
    return float2(asfloat(at[0]), asfloat(at[1]));
}
PER_PIXEL float4 cornerColour(uint* colours, uint i) { return float4(words3(colours + 4u * i), asfloat(colours[4u * i + 3u])); }
// The way in which u grows, and the side on which v does.
PER_PIXEL float4 cornerTangent(ImageHead h, uint* vertices, uint i) {
    if (h.across != 0u) {  // from the samples on both sides
        const uint x = i % h.across;
        const uint a = x > 0u ? i - 1u : i, b = x + 1u < h.across ? i + 1u : i;
        const float3 way = words3(vertices + 6u * b) - words3(vertices + 6u * a);
        // A range given backwards turns the image and not the normal, which is by the formula's own parameters.
        const uint y = i / h.across, c = y > 0u ? i - h.across : i, d = y + 1u < h.down ? i + h.across : i;
        const float3 other = words3(vertices + 6u * d) - words3(vertices + 6u * c);
        const float side = dot(cross(words3(vertices + 6u * i + 3u), way), other) < 0.0 ? -1.0 : 1.0;
        return float4(way / max(length(way), 1e-30), side);
    }
    uint* at = vertices + h.tangent + 4u * i;
    return float4(asfloat(at[0]), asfloat(at[1]), asfloat(at[2]), asfloat(at[3]));
}

// The corners' shares w = n / s of a place in a picture of `size`, and what they change by from this pixel to the next: n and
// s are linear in the place.
PER_PIXEL float3 sharesAt(Corners t, float2 place, float2 size, out float3 wx, out float3 wy) {
    const float3 to = float3(place / size * float2(2.0, -2.0) + float2(-1.0, 1.0), 1.0);
    const float3 n = float3(dot(t.bc, to), dot(t.ca, to), dot(t.ab, to));
    const float s = 1.0 / (n.x + n.y + n.z);
    const float3 nx = float3(t.bc.x, t.ca.x, t.ab.x) * (2.0 / size.x), ny = float3(t.bc.y, t.ca.y, t.ab.y) * (-2.0 / size.y);
    const float3 w = n * s;
    wx = (nx - w * (nx.x + nx.y + nx.z)) * s, wy = (ny - w * (ny.x + ny.y + ny.z)) * s;
    return w;
}
// Past a few images a pixel the smallest copy is read whatever the number.
PER_PIXEL float2 imageBy(SurfaceImage m, float2 by) { return clamp(float2(dot(m.u.xy, by), dot(m.v.xy, by)), -8.0, 8.0); }

// Which of a pixel's four samples see the triangle, where an image cuts holes into its surface. Seen from near, a sample
// sees it where the image's alpha is over the threshold; where a sample covers many texels, the image also says how much of
// them is no hole (pictures.h, Kind::Cut), and so large a share of the samples sees it. Of the sixteen
// samples of a block of four pixels exactly that share, and which ones another draw, triangle and block has at random, so
// that what lies behind shows through several layers by as much as it should.
PER_PIXEL uint cutCover(Look d, DrawRec* draws, Corners t, uint2 pixel, float2 size, uint draw, uint triangle) {
    static const float2 kSamples[4] = {float2(0.375, 0.125), float2(0.875, 0.375), float2(0.125, 0.625), float2(0.625, 0.875)};
    SurfaceImage* entry = (SurfaceImage*)draws + (d.meta.x >> kFirstImageFrom);
    const ImageHead head = *(ImageHead*)entry;
    const SurfaceImage m = entry[countbits(d.meta.x >> 2 & kImageKinds)];  // the last kind
    const uint set = m.bits & 1u;
    const float2 a = cornerUv(head, t.vertices, t.at.x, set), b = cornerUv(head, t.vertices, t.at.y, set) - a,
                 c = cornerUv(head, t.vertices, t.at.z, set) - a;
    float3 wx, wy;
    sharesAt(t, float2(pixel) + 0.5, size, wx, wy);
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
        const float3 w = t.shares(float2(pixel) + kSamples[s], size);
        const float2 over = nonuniform(m.image).SampleGrad(nonuniform(m.sampler), imageAt(m, a + b * w.y + c * w.z), dx, dy).rg;
        const float some = (float((s ^ turn & 3u) * 4u + (block ^ turn >> 2)) + 0.5) / 16.0;
        if (lerp(over.r, over.g, far) >= lerp(m.strength, some, far)) cover |= 1u << s;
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

// `d` gets what its images say at `p`, in pixels of a picture of `size`; params.z the share of the light from all
// sides that does not arrive. True where an image leans the surface: `normal` is then its normal in the scene.
PER_PIXEL bool wearImages(inout Look d, Placed place, DrawRec* draws, Corners t, float2 p, float2 size, out float3 normal) {
    float3 wx, wy, w = sharesAt(t, p, size, wx, wy);
    const float3 past = w;
    w = max(w, 0.0);  // a pixel's centre may lie outside of what it sees
    w /= max(w.x + w.y + w.z, 1e-30);
    normal = 0.0;

    SurfaceImage* entry = (SurfaceImage*)draws + (d.meta.x >> kFirstImageFrom);
    const ImageHead head = *(ImageHead*)entry;
    if ((head.more & kShowsSky) != 0u) {  // past its edge a face of the box goes on to where the next one's points lie the same way
        const SurfaceImage m = entry[1];
        d.base.rgb = toLight(d.emission.rgb * skyAlong(m, t.point(past), t.point(wx), t.point(wy)));  // radiance, as it was stated
        return false;
    }
    if (head.list != 0u) {
        const float3 n = head.value == 0u ? float3(t.pa[head.stride], t.pb[head.stride], t.pc[head.stride])
                                          : float3(asfloat(t.vertices[head.value + head.stride * t.at.x]), asfloat(t.vertices[head.value + head.stride * t.at.y]),
                                                   asfloat(t.vertices[head.value + head.stride * t.at.z]));
        const ScaleColours scale = { draws, head.list };
        // From the first corner's on, so that a triangle whose corners have one number has that very number all over.
        const float2 more = n.yz - n.x;
        d.base.rgb = scale.at(n.x + dot(more, w.yz), float2(dot(more, wx.yz), dot(more, wy.yz)));
    } else if (head.value != 0u) {
        const float3 n = float3(asfloat(t.vertices[head.value + head.stride * t.at.x]), asfloat(t.vertices[head.value + head.stride * t.at.y]),
                                asfloat(t.vertices[head.value + head.stride * t.at.z]));
        const float at = saturate(dot(n, w) * head.scale + head.shift) * 255.0;
        const uint i = min(uint(at), 254u);  // tier1_geometry.slang's colours: 256, four to a record
        d.base.rgb = lerp(draws[d.meta.w + (i >> 2)].mvp[i & 3u].rgb, draws[d.meta.w + (i + 1u >> 2)].mvp[i + 1u & 3u].rgb, at - float(i));
    }
    if (head.color != 0u) {
        const float4 c = cornerColour(t.vertices + head.color, t.at.x) * w.x + cornerColour(t.vertices + head.color, t.at.y) * w.y +
                         cornerColour(t.vertices + head.color, t.at.z) * w.z;
        d.base.rgb *= c.rgb;
        if ((d.meta.x & 1u) != 0u) d.base.a *= c.a;
    }
    bool leans = false;
    uint have = 2u;
    float2 uv = 0.0, ux = 0.0, uy = 0.0;
    for (uint kinds = d.meta.x >> 2 & kImageKinds & ~kCutKind; kinds != 0u; kinds &= kinds - 1u) {
        const SurfaceImage m = *++entry;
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
                const float4 a = cornerTangent(head, t.vertices, t.at.x), b = cornerTangent(head, t.vertices, t.at.y),
                             e = cornerTangent(head, t.vertices, t.at.z);
                // In the scene, so that a surface that is stretched unevenly leans as far as another.
                const float3 upright = t.normal(w), on = a.xyz * w.x + b.xyz * w.y + e.xyz * w.z;
                const float3 up = normalize(place.normal(upright));
                float3 along = place.way(on);
                along -= up * dot(up, along);
                along /= max(length(along), 1e-30);
                const float side = a.w * place.side;
                // The image's two ways, by u and v: it leans along them, however it lies.
                const float2 right = m.u.xy / max(length(m.u.xy), 1e-30), upwards = m.v.xy / -max(length(m.v.xy), 1e-30);
                const float2 by = (right * lean.x + upwards * lean.y) * m.strength;
                normal = along * by.x + cross(up, along) * (side * by.y) + up * lean.z;
                // Where a pixel covers many of the image's normals their mean is short by as much as they differ, and
                // the surface as much rougher (Toksvig). A little is left out: 8 bits do not hold a length of one.
                const float2 texels = texelsOf(m);
                const float covers = max(length(dx * texels), length(dy * texels));
                const float r = clamp(length(lean) + 0.01, 0.1, 1.0), held = saturate(d.emission.w), rough = held * held;
                const float wider = min(2.0 * (1.0 - r) / r * m.strength * m.strength * saturate(covers - 1.0), 0.18);  // as widthInPixel's
                if (wider > 0.0) d.emission.w = sqrt(sqrt(min(rough * rough + wider, 1.0)));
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
            default: break;
        }
    }
    if ((head.more & kLinesFollow) != 0u) {  // a formula's, whose u and v are one set
        const SurfaceLines l = *(SurfaceLines*)((SurfaceImage*)draws + (d.meta.x >> kFirstImageFrom) + 1 + countbits(d.meta.x >> 2 & kImageKinds));
        const float2 a = cornerUv(head, t.vertices, t.at.x, 0u), b = cornerUv(head, t.vertices, t.at.y, 0u) - a,
                     c = cornerUv(head, t.vertices, t.at.z, 0u) - a;
        // Lines run on past the triangle's edge, or they would break where two meet. Where a triangle is seen so much from
        // the side that this leads far, they are too close to be seen.
        const float2 at = (a + b * past.y + c * past.z) * l.every + l.from;
        const float2 dx = (b * wx.y + c * wx.z) * l.every, dy = (b * wy.y + c * wy.z) * l.every;
        const float along = linesCover(at.x, float2(dx.x, dy.x), l.width), across = linesCover(at.y, float2(dx.y, dy.y), l.width);
        d.base.rgb = lerp(d.base.rgb, l.color, (along + across - along * across) * l.opacity);
    }
    if (lookTurnsAtPixel(d.meta.x)) d.base.rgb = toLight(d.base.rgb);  // whole now
    return leans;
}
