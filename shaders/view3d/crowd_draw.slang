// Copies of flat pictures drawn (cpp's crowd.h): each as one quad that covers its whole way through a slice of the shutter.
//
// At a pixel the way of the picture under it is a straight stretch in the picture's own coordinates. How much of that stretch
// lies in the picture, softened by the pixel's square, is worked out in closed form, and the picture is read once along it by
// the sampler's anisotropic filter. The sampler's own tent over a texel of b pixels spreads by b b / 4 and the pixel's
// square by 1 / 12, so across its way a read is 0.577 of a pixel wide.
//
// The slices lie beside one another in one target, an instance each. All passes have one vertex shader, so that a copy's
// depth is the same number in all of them.
#include "crowd_over.slang"
struct Push {
    CrowdHead* head;
    float* copies;
    uint batch, flags;                          // the batch to draw, or kWhole; kNearest...
    float2* about;                              // what hides, by squares (crowdSquare)
    DescriptorHandle<Texture2DMS<float, 4>> solids;  // it itself where nothing moves
    DescriptorHandle<Texture2D<float2>> then;   // and else: for each slice two depths, of its halves; then of what parts the crowd, for two slices each
    DescriptorHandle<Texture2D<float4>> low;    // what the coarse layer adds up to; in fsShut the target
    DescriptorHandle<Texture2D<float2>> parts;  // where nothing moves, in x the depths of what stands in the crowd and lets it through; none above 0: nothing
};
[[vk::push_constant]] ConstantBuffer<Push> gPush;
static const uint kWhole = 0xFFFFFFFFu;
static const uint kNearest = 1u;  // draw what has weight alone
static const uint kCoarse = 2u;   // the coarse layer's copies
static const uint kUnderLow = 4u;  // there are coarse copies
static const uint kBoth = 8u;      // of the copies some are light and some are shown as they are
static const uint kParted = 16u;   // Push::parts is there
static const uint kHides = 32u;    // something solid is there
static const float kWeight = 0.5;     // the opacity from which on a copy parts what lies before it from what lies behind
static const float kLeast = 4.0;      // and the least it has to be on the picture, px
static const float kAcross = 0.577;

CrowdFound* found() { return crowdFound(gPush.head); }
CrowdWear* wears() { return crowdWears(gPush.head); }
static const uint kFlagDisplay = 2u;  // of a look: shown as it is

struct Varying {
    precise float4 at : SV_Position;
    float3 q0 : FROM;                     // (x, y, 1) over the distance, x and y the shares of the copy's two sides: as its slice opens
    float3 q1 : TO;                       // and as it closes: planes over the pixels
    nointerpolation float4 by : BY;       // CrowdHead's words of a copy
    nointerpolation float3 beside : BESIDE;
    nointerpolation float3 glow : GLOW;
    nointerpolation uint2 what : WHAT;    // its draw; its slice, or in the coarse layer its level
};
float2 onto(float3 p) { return p.xy / p.z * gPush.head->focal + gPush.head->middle; }
// Rows by which a pixel (x, y, 1) is taken to q.
float3x3 back(Leaf l) {
    const float3 a = cross(l.up, l.corner), b = cross(l.corner, l.across), c = cross(l.across, l.up);
    float volume = dot(l.across, a);
    const float least = 1e-3 * length(c) * length(l.corner);  // seen from its edge
    if (abs(volume) < least) volume = volume < 0 ? -least : least;
    const float3x3 m = float3x3(a / volume, b / volume, c / volume);
    float3x3 o;
    [ForceUnroll] for (uint i = 0; i < 3; ++i) o[i] = float3(m[i].xy / gPush.head->focal, m[i].z - dot(m[i].xy, gPush.head->middle) / gPush.head->focal);
    return o;
}

[shader("vertex")]
Varying vsCrowd(uint vertex : SV_VertexID, uint instance : SV_InstanceID) {
    CrowdHead* head = gPush.head;
    const bool coarse = (gPush.flags & kCoarse) != 0;
    const uint i = vertex / 6 + (coarse ? found()->fine : gPush.batch == kWhole ? 0 : found()->first[gPush.batch]);
    float* words = gPush.copies + i * crowdStride(head->poses) + 9 * head->poses;
    Varying o = {};
    o.at = float4(0, 0, -1, 1);
    o.by = float4(words[0], words[1], words[2], words[3]);
    o.beside = float3At(words + 4), o.glow = float3At(words + 8);
    o.what = uint2(asuint(words[7]) & ~kCrowdShown, coarse ? (i - found()->fine) * kCrowdLevels / found()->coarse : instance);
    // Of the coarse layer's levels the k-th holds the copies from k N / kCrowdLevels on (crowdArguments).
    if (coarse) for (const uint n = found()->coarse; (o.what.y + 1) * n / kCrowdLevels <= i - found()->fine;) ++o.what.y;
    const uint last = head->poses - 1, p0 = coarse ? 0 : min(instance, last), p1 = coarse ? last : min(instance + 1, last);
    const Leaf from = leafAt(gPush.copies, head->poses, i, p0), to = leafAt(gPush.copies, head->poses, i, p1);
    if ((gPush.flags & kNearest) != 0) {
        const float side = max(dot(from.across, from.across), dot(from.up, from.up)) * head->focal * head->focal;
        if (o.by.w * wears()[o.what.x].most < kWeight || side < kLeast * kLeast * from.corner.z * from.corner.z) return o;
    }
    // A rectangle round all of it: along its way where that is the longer, else along its longer side.
    float2 p[8];
    float nearest = 1e30, farthest = -1e30;
    [ForceUnroll] for (uint q = 0; q < 8; ++q) {
        const Leaf l = q < 4 ? from : to;
        const float3 x = l.corner + ((q & 1) != 0 ? l.across : 0.0) + ((q & 2) != 0 ? l.up : 0.0);
        nearest = min(nearest, x.z), farthest = max(farthest, x.z);
        p[q] = onto(x);
    }
    if (!(farthest > head->near)) return o;
    const float2 size = float2(head->size), reach = 0.7 * (coarse ? float(head->coarse) : 1.0);
    const float2 a = p[1] - p[0], b = p[2] - p[0], way = 0.5 * (p[4] + p[7] - p[0] - p[3]);
    const float aa = dot(a, a), bb = dot(b, b), ww = dot(way, way);
    const float2 d = ww > max(aa, bb) ? way : aa > bb ? a : b;
    const float length = sqrt(dot(d, d));
    float2 u = length < 1e-3 ? float2(1, 0) : d / length, lo = 1e30, hi = -1e30, least = 1e30, most = -1e30;
    [ForceUnroll] for (uint q = 0; q < 8; ++q) {
        const float2 x = float2(dot(p[q], u), dot(p[q], float2(-u.y, u.x)));
        lo = min(lo, x), hi = max(hi, x), least = min(least, p[q]), most = max(most, p[q]);
    }
    // One that leaves the picture, which others lie beside, is cut to it; one that reaches behind the camera may be anywhere.
    const bool behind = nearest <= head->near;
    if (behind || any(least - 1.5 * reach < 0.0) || any(most + 1.5 * reach > size)) {
        u = float2(1, 0);
        lo = behind ? 0.0 : clamp(least, reach, size + reach), hi = behind ? size : clamp(most, -reach, size - reach);
        if (behind) lo += reach, hi -= reach;
    }
    lo -= reach, hi += reach;
    if (any(hi <= lo)) return o;
    const uint c = vertex % 6, e = c < 3 ? c : c == 3 ? 2 : c == 4 ? 1 : 3;
    const float2 x = float2((e & 1) != 0 ? hi.x : lo.x, (e & 2) != 0 ? hi.y : lo.y), at = u * x.x + float2(-u.y, u.x) * x.y;
    o.q0 = mul(back(from), float3(at, 1)), o.q1 = mul(back(to), float3(at, 1));
    // Its place in the target.
    const uint2 beside = coarse ? head->lowBeside : head->beside, one = coarse ? head->low * head->coarse : head->size;
    const float2 place = (at + float2(one * uint2(o.what.y % beside.x, o.what.y / beside.x))) / float2(one * beside);
    o.at = float4(place * float2(2, -2) + float2(-1, 1), 0.5 * (o.q0.z + o.q1.z) * head->near, 1);
    if (behind) o.at.z = clamp(o.at.z, 0.0, 1.0);
    return o;
}

// ---- how much of a stretch lies in the picture
float halfSquare(float x) { x = max(x, 0.0); return 0.5 * x * x; }
// The integral of a step at 0, softened over s, up to c.
float ramp(float c, float s) { return c >= 0.5 * s ? c : c <= -0.5 * s ? 0.0 : halfSquare(c + 0.5 * s) / s; }
// The share of the time from 0 to 1 that lies before c, softened over s.
float upTo(float c, float s) {
    c = clamp(c, -1.0 - s, 2.0 + s);
    return ramp(c, s) - ramp(c - 1.0, s);
}
// How much of a width w round x lies between 0 and 1.
float inside(float x, float w) { return (saturate(x + 0.5 * w) - saturate(x - 0.5 * w)) / w; }

struct Part {
    float cover, when;      // and at which time from 0 to 1 its middle is
    float early;            // how much of its time there it has before the slice's middle
    float2 at, along, across;  // the place to read, and the read's two sides, as shares of the copy's sides
};
// `x`, `y`: how the place changes from a pixel to the next ones. `texel`: a texel's sides.
Part stretch(float2 a, float2 b, float2 x, float2 y, float2 texel) {
    Part o = {};
    const float2 d = b - a, f = max(sqrt(x * x + y * y), 1e-6), far = abs(d) / f;
    float2 way = d;
    o.when = o.early = 0.5;
    if (max(far.x, far.y) < 0.1) {
        const float2 m = 0.5 * (a + b);
        o.cover = inside(m.x, f.x) * inside(m.y, f.y);
    } else {
        // First by the side that it crosses the faster.
        const bool swap = far.y > far.x;
        const float2 A = swap ? a.yx : a, D = swap ? d.yx : d, F = swap ? f.yx : f;
        const float c0 = -A.x / D.x, c1 = (1.0 - A.x) / D.x, soft = F.x / abs(D.x), in0 = min(c0, c1), in1 = max(c0, c1);
        const float share = upTo(in1, soft) - upTo(in0, soft);
        if (share <= 0.0) return o;
        float t0 = saturate(in0), t1 = saturate(in1);
        const float m = A.y + D.y * 0.5 * (t0 + t1), w = sqrt(F.y * F.y + D.y * D.y * (t1 - t0) * (t1 - t0));
        o.cover = share * inside(m, w);
        if (abs(D.y) > 1e-9) {
            const float e0 = -A.y / D.y, e1 = (1.0 - A.y) / D.y, s0 = max(t0, min(e0, e1)), s1 = min(t1, max(e0, e1));
            if (s1 > s0) t0 = s0, t1 = s1;
            else t0 = t1 = clamp(0.5 * (e0 + e1), t0, t1);
        }
        o.when = 0.5 * (t0 + t1);
        o.early = saturate((0.5 - t0) / max(t1 - t0, 1e-6));
        way = d * (t1 - t0);
    }
    if (o.cover <= 0.0) return o;
    o.at = saturate(a + d * o.when);
    // The pixel's square and the stretch as one ellipse, in texels, where the sampler's filter is round.
    x /= texel, y /= texel, way /= texel;
    const float xx = x.x * x.x + y.x * y.x + way.x * way.x, xy = x.x * x.y + y.x * y.y + way.x * way.y, yy = x.y * x.y + y.y * y.y + way.y * way.y;
    const float h = 0.5 * (xx + yy), k = sqrt(max(0.25 * (xx - yy) * (xx - yy) + xy * xy, 0.0)), l1 = h + k, l2 = max(h - k, 1e-12);
    const float2 e = abs(xy) > 1e-9 * h ? normalize(float2(l1 - yy, xy)) : xx >= yy ? float2(1, 0) : float2(0, 1);
    const float wide = max(kAcross * sqrt(l2), 1.0);
    o.across = float2(-e.y, e.x) * wide * texel;
    o.along = e * max(sqrt(max(l1 - l2, 0.0)), wide) * texel;
    return o;
}

// ---- what hides a copy
float rasterDepth(float distance) { return gPush.head->depth.x + gPush.head->depth.y / distance; }
int2 hidingPixel(float2 at) { return clamp(int2(floor(at)), 0, int2(gPush.head->size) - 1); }
bool still() { return gPush.head->poses < 2; }
// 1: before all that is solid thereabouts, 0: behind it all, -1: that has to be asked.
int seenAtOnce(float2 at, float nearest, float farthest, uint slice) {
    if ((gPush.flags & kHides) == 0) return 1;
    const float2 about = gPush.about[crowdSquare(gPush.head, uint2(hidingPixel(at)) / 8, slice)];
    return rasterDepth(farthest) > about.y ? 1 : rasterDepth(nearest) <= about.x ? 0 : -1;
}
float seen(float2 at, float distance, uint slice, float early) {
    CrowdHead* head = gPush.head;
    const float d = rasterDepth(distance);
    if (!still()) {
        const float2 then = gPush.then.Load(int3(hidingPixel(at) + int2(head->size * uint2(slice & 1, slice >> 1)), 0));
        return (d > then.x ? early : 0.0) + (d > then.y ? 1.0 - early : 0.0);
    }
    float n = 0;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) n += d > gPush.solids.Load(hidingPixel(at) + int2(head->margin), s) ? 0.25 : 0.0;
    return n;
}
// The depth of what parts the crowd at a pixel.
float partsAt(float2 at, uint slice) {
    CrowdHead* head = gPush.head;
    if (still()) return gPush.parts.Load(int3(hidingPixel(at) + int2(head->margin), 0)).x;
    return gPush.then.Load(int3(hidingPixel(at) + int2(head->size * uint2(slice >> 1, 2)), 0))[slice & 1];
}

float2 pictureAt(float4 u, float4 v, float2 p) { return float2(dot(u.xy, p) + u.z, dot(v.xy, p) + v.z); }
float2 pictureBy(float4 u, float4 v, float2 p) { return float2(dot(u.xy, p), dot(v.xy, p)); }
struct Shown {
    float4 light;    // times how much of the pixel it covers, and that
    float touched;   // how much of the pixel it stands on
    float own;       // its opacity there
    bool asIs;       // it is shown as it is, and else light
    bool under;      // it stands behind what parts the crowd
};
Shown shown(Varying i, float2 at, bool hides) {
    Shown r = {};
    CrowdHead* head = gPush.head;
    CrowdWear* d = wears() + i.what.x;
    if (!(i.q0.z > 0 && i.q1.z > 0)) return r;
    const float z0 = 1 / i.q0.z, z1 = 1 / i.q1.z;
    const int known = hides ? seenAtOnce(at, min(z0, z1), max(z0, z1), i.what.y) : 1;
    if (known == 0) return r;
    const float3 m = 0.5 * (i.q0 + i.q1), mx = ddx(m), my = ddy(m);
    const float2 uv = m.xy / m.z, x = (mx.xy - uv * mx.z) / m.z, y = (my.xy - uv * my.z) / m.z;
    const uint flags = d->flags;
    const float2 texel = 1.0 / max(float2(d->u.w, d->v.w), 1.0);
    const Part s = stretch(i.q0.xy * z0, i.q1.xy * z1, x, y, texel);
    if (s.cover <= 0.0) return r;
    float4 c = 1.0;
    if ((flags & kCrowdPicture) != 0)
        c = nonuniform(d->picture).SampleGrad(nonuniform(d->read), pictureAt(d->u, d->v, s.at), pictureBy(d->u, d->v, s.along), pictureBy(d->u, d->v, s.across));
    float3 light = c.rgb * i.by.rgb + c.a * i.beside;
    if ((flags & kCrowdGlow) != 0)
        light += c.a * i.glow * nonuniform(d->glow).SampleGrad(nonuniform(d->readGlow), pictureAt(d->u2, d->v2, s.at), pictureBy(d->u2, d->v2, s.along), pictureBy(d->u2, d->v2, s.across)).rgb;
    // Of one that stands still, of how much of the pixel its light is all there is: where its opacity changes over the pixel, less.
    const float vary = ddx(c.a) * ddx(c.a) + ddy(c.a) * ddy(c.a);
    r.touched = s.cover * c.a * c.a / max(c.a * c.a + vary / 12.0, 1e-12);
    float4 o = float4(light, c.a) * (s.cover * i.by.w);
    r.own = c.a * i.by.w;
    const float distance = lerp(z0, z1, s.when);
    if (known < 0) {
        const float n = seen(at, distance, i.what.y, s.early);
        o *= n, r.touched *= n;
    }
    float parts = 0;
    if ((gPush.flags & kParted) != 0) {
        const float d = partsAt(at, i.what.y);
        r.under = rasterDepth(distance) < d;
        if (r.under) parts = crowdDistance(head, d);
    }
    if ((gPush.flags & kUnderLow) != 0 && o.a > 0) {
        const float4 before = crowdLowBetween(head, gPush.low, at, parts, distance);
        o.rgb = o.rgb * before.a + before.rgb * o.a;
    }
    r.asIs = (flags & kFlagDisplay) != 0;
    r.light = min(o, 65504.0);
    return r;
}
// The pixel of its slice that a fragment is, px of the picture.
float2 ownPlace(Varying i, bool coarse) {
    CrowdHead* head = gPush.head;
    const uint2 beside = coarse ? head->lowBeside : head->beside, one = coarse ? head->low : head->size;
    return (i.at.xy - float2(one * uint2(i.what.y % beside.x, i.what.y / beside.x))) * (coarse ? float(head->coarse) : 1.0);
}

bool nothing(Shown c) { return c.light.a <= 0 && all(c.light.rgb <= 0); }
// The targets hold in a what comes through, which is 1 at first and goes down by the share that each copy covers: a half has
// room for little there and none for nearly all. So the blend asks for minus that share.
float4 laid(float3 light, float cover) { return float4(light, -cover); }
// The second slab: of copies of both kinds what is shown as it is, and each kind hides the other; else, over the shutter, the light
// times the opacity of what sent it, and where nothing moves how much of the pixel is not stood on.
void apart(Shown c, out float4 light, out float4 second) {
    const bool both = (gPush.flags & kBoth) != 0;
    light = laid(both && c.asIs ? 0.0 : c.light.rgb, c.light.a);
    second = both ? laid(c.asIs ? c.light.rgb : 0.0, c.light.a) : gPush.head->poses > 1 ? laid(c.light.rgb * c.own, c.light.a) : laid(0.0, c.touched);
}
struct One { float4 light : SV_Target0; };
struct Two { float4 light : SV_Target0; float4 more : SV_Target1; };
struct Four { float4 light : SV_Target0; float4 second : SV_Target1; float4 under : SV_Target2; float4 underSecond : SV_Target3; };
[shader("fragment")]
One fsCrowd(Varying i) {
    const Shown c = shown(i, ownPlace(i, false), true);
    if (nothing(c)) discard;
    One o;
    o.light = laid(c.light.rgb, c.light.a);
    return o;
}
[shader("fragment")]
Two fsCrowdMore(Varying i) {
    const Shown c = shown(i, ownPlace(i, false), true);
    if (nothing(c)) discard;
    Two o;
    apart(c, o.light, o.more);
    return o;
}
// What stands behind a pane goes to a slab of its own, whose every part is under what is before the pane.
[shader("fragment")]
Two fsCrowdParted(Varying i) {
    const Shown c = shown(i, ownPlace(i, false), true);
    if (nothing(c)) discard;
    Two o;
    const float4 light = laid(c.light.rgb, c.light.a);
    o.light = c.under ? 0.0 : light, o.more = c.under ? light : 0.0;
    return o;
}
[shader("fragment")]
Four fsCrowdMoreParted(Varying i) {
    const Shown c = shown(i, ownPlace(i, false), true);
    if (nothing(c)) discard;
    float4 light, second;
    apart(c, light, second);
    Four o;
    o.light = c.under ? 0.0 : light, o.second = c.under ? 0.0 : second, o.under = c.under ? light : 0.0, o.underSecond = c.under ? second : 0.0;
    return o;
}
[shader("fragment")]
One fsLow(Varying i) {
    const Shown c = shown(i, ownPlace(i, true), false);
    if (nothing(c)) discard;
    One o;
    o.light = laid(c.light.rgb, c.light.a);
    return o;
}
// What has weight, first: where a copy is in the middle of its slice, by one read. It leaves its depth.
[shader("fragment")]
void fsNearest(Varying i) {
    const float3 q = 0.5 * (i.q0 + i.q1);
    if (!(q.z > 0)) discard;
    const float2 p = q.xy / q.z;
    CrowdWear* d = wears() + i.what.x;
    const float2 x = ddx(p), y = ddy(p);
    if (any(p < 0.0) || any(p > 1.0)) discard;
    float a = i.by.w;
    if ((d->flags & kCrowdPicture) != 0) a *= nonuniform(d->picture).SampleGrad(nonuniform(d->read), pictureAt(d->u, d->v, p), pictureBy(d->u, d->v, x), pictureBy(d->u, d->v, y)).a;
    if (a < kWeight) discard;
}

struct Full { float4 at : SV_Position; };
[shader("vertex")]
Full vsShut(uint vertex : SV_VertexID) {
    Full o;
    o.at = float4(vertex == 1 ? 3 : -1, vertex == 2 ? 3 : -1, 0, 1);
    return o;
}
// Leaves the depth that nothing lies behind where so little comes through the target that the brightest of the copies would not
// show: a fourth of a code in the darkest place, where a code of sRGB is 1 / 3295 of white.
[shader("fragment")]
void fsShut(Full i) {
    if (gPush.low.Load(int3(int2(i.at.xy), 0)).a * max(asfloat(found()->brightest), 1.0) > 0.25 / 3295) discard;
}
