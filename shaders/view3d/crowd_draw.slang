// Copies of flat pictures drawn (cpp's crowd.h): each as one quad that covers its whole way through a slice of the shutter.
//
// At a pixel the way of the picture under it is a straight stretch in the picture's own coordinates. How much of that stretch
// lies in the picture, softened by the pixel's square, is worked out in closed form, and the picture is read once along it by
// the sampler's anisotropic filter. The sampler's own tent over a texel of b pixels spreads by b b / 4 and the pixel's
// square by 1 / 12, so across its way a read is 0.577 of a pixel wide.
//
// The slices lie beside one another in one target, an instance each. All passes have one vertex shader, so that a copy's
// depth is the same number in all of them.
//
// CROWD_MARKS: some of the copies show what their author's shader answered for texels of theirs (crowd_marks.slang), whose tent is
// one of the sampler's.
import palladion.gpu.push;
#include "crowd_over.slang"
#include "crowd_colour.slang"
#include "crowd_behind.slang"
#ifdef CROWD_MARKS
#include "crowd_tiles.h.slang"
#endif
struct Push {
    CrowdHead* head;
    float* copies;
    uint batch, flags;                          // the batch to draw, or kWhole; kNearest...
    [MayBeNull] uint* light;                    // engine.crowd.light's; not read with kNearest
    [MayBeNull] SolidTile* tiles;               // what stands there (CrowdBehind); not read without kHides
    [MayBeNull] SolidAsked* asked;
    [MayBeNull] SolidPixel* solid;
    [MayBeNull] VeilPixel* veil;
    [MayBeNull] float2* about;                  // how near the opaque cards are, by squares (crowdSquare); not read without kCards
#ifdef CROWD_MARKS
    CrowdTiles* marks;                          // the texels of the copies that a shader paints,
    uint4* answers;                             // and what it says of each (Answer::packed)
#endif
    DescriptorHandle<Texture2D<float2>> then;   // and at each pixel, for each slice of its halves
    DescriptorHandle<Texture2D<float4>> low;    // what the coarse layer adds up to; in fsShut the target
};
[[vk::push_constant]] ConstantBuffer<Push> gPush;
static const uint kWhole = 0xFFFFFFFFu;
static const uint kNearest = 1u;  // draw what has weight alone
static const uint kCoarse = 2u;   // the coarse layer's copies
static const uint kUnderLow = 4u;  // there are coarse copies
static const uint kBoth = 8u;      // of the copies some are light and some are shown as they are
static const uint kParted = 16u;   // some of what stands there lets them through
static const uint kHides = 32u;    // Push::tiles and the others are there
static const uint kCards = 64u;    // Push::about and `then` are
static const float kWeight = 0.5;     // the opacity from which on a copy parts what lies before it from what lies behind
static const float kLeast = 4.0;      // and the least it has to be on the picture, px
static const float kAcross = 0.577;

CrowdFound* found() { return crowdFound(gPush.head); }
CrowdWear* wears() { return crowdWears(gPush.head); }
CrowdBehind behind() { return { gPush.tiles, gPush.asked, gPush.solid, gPush.veil }; }
static const uint kFlagDisplay = 2u;  // of a look: shown as it is

struct Varying {
    precise float4 at : SV_Position;
    float3 q0 : FROM;                     // (x, y, 1) over the distance, x and y the shares of the copy's two sides: as its slice opens
    float3 q1 : TO;                       // and as it closes: planes over the pixels
    nointerpolation float4 tint : TINT;   // what its colour is times as it is stated, and how much of it shows; both kCrowdLook's
    nointerpolation float3 by : BY;       // and then as light, in this slice, and what it sends besides
    nointerpolation float3 beside : BESIDE;
    nointerpolation float3 glow : GLOW;   // what the picture that it gives off is times
    nointerpolation uint4 what : WHAT;    // its draw; its slice, or in the coarse layer its level; which piece it is, and the bits of a square's side
#ifdef CROWD_MARKS
    nointerpolation uint3 tile : TILE;    // its first texel, and how many there are along its two sides; none of one that no shader paints
#endif
};
#ifdef CROWD_MARKS
// The tile of a copy, by which of those seen it is: they are in that order. Nothing where it has none.
uint3 tileOfCopy(uint copy) {
    const uint n = gPush.marks->tiles;
    const CrowdTile* all = crowdTiles(gPush.marks);
    if (n == 0) return 0;
    // Before it lie no more than there are copies before it, and no fewer than would be if all that have none came first.
    const uint seen = found()->seen;
    uint least = copy + n > seen ? copy + n - seen : 0, most = min(copy, n - 1);
    while (least < most) {
        const uint middle = (least + most + 1) / 2;
        if (all[middle].at.x <= copy) least = middle;
        else most = middle - 1;
    }
    const CrowdTile t = all[least];
    return t.at.x == copy ? uint3(t.first, tileSize(t)) : 0;
}
struct Answered {
    float4 light;  // times how much of what lies behind it covers, and that
    bool asIs;
};
uint4 answerAt(uint3 tile, uint2 at) { return gPush.answers[tile.x + at.y * tile.y + at.x]; }
float coversOf(uint4 a) { return (a.x >> 29 & 1u) != 0 ? float(a.x & 0xFFFFu) / 65535.0 : 1.0; }
// Between four texels, where a place (tileShare the other way round) lies among them.
float4 answersAt(uint3 tile, float2 p) {
    const float2 last = float2(tile.yz - 1), x = clamp(select(tile.yz < 3, 0.0, p * float2(max(tile.yz, 2) - 2) + 0.5), 0.0, last);
    const uint2 a = uint2(x), b = min(a + 1, tile.yz - 1);
    const float2 f = x - float2(a);
    float4 sum = 0.0;
    [ForceUnroll] for (uint k = 0; k < 4; ++k) {
        const uint2 at = uint2((k & 1) != 0 ? b.x : a.x, (k & 2) != 0 ? b.y : a.y);
        const uint4 v = answerAt(tile, at);
        const float by = ((k & 1) != 0 ? f.x : 1.0 - f.x) * ((k & 2) != 0 ? f.y : 1.0 - f.y) * coversOf(v);
        sum += by * float4(asfloat(v.yzw), 1.0);
    }
    return sum;
}
// Along a stretch, which is `along` long: each texel of it once, but of a long one so many places.
static const float kMostPlaces = 8.0;
Answered answeredAlong(uint3 tile, float2 at, float2 along) {
    const uint2 inner = max(tile.yz, 3) - 2;
    const uint n = uint(clamp(ceil(length(along * float2(inner)) - 0.25), 1.0, kMostPlaces));
    Answered o;
    o.light = 0.0;
    for (uint k = 0; k < n; ++k) o.light += answersAt(tile, saturate(at + along * ((float(k) + 0.5) / float(n) - 0.5)));
    o.light /= float(n);
    // Of a drawing's colour and of light there is no middle: the nearest texel says which.
    o.asIs = answerAt(tile, min(uint2(at * float2(tile.yz)), tile.yz - 1)).x >> 30 == 3u;
    return o;
}
#endif
// Rows by which a pixel (x, y, 1) is taken to q.
float3x3 back(Leaf l) {
    const float3 a = cross(l.up, l.corner), b = cross(l.corner, l.across), c = cross(l.across, l.up);
    float volume = dot(l.across, a);
    const float least = max(1e-3 * length(c) * length(l.corner), 1e-30);  // seen from its edge
    if (abs(volume) < least) volume = volume < 0 ? -least : least;
    const float3x3 m = float3x3(a / volume, b / volume, c / volume);
    float3x3 o;
    [ForceUnroll] for (uint i = 0; i < 3; ++i) o[i] = float3(m[i].xy / gPush.head->focal, m[i].z - dot(m[i].xy, gPush.head->middle) / gPush.head->focal);
    return o;
}

// One that comes up from nothing, or goes, is a thousandth of its size as it does.
Leaf notNothing(Leaf l, Leaf other) {
    const float3 n = cross(l.across, l.up);
    if (dot(n, n) > 0.0) return l;
    l.corner += 0.5 * (l.across + l.up - 1e-3 * (other.across + other.up));
    l.across = 1e-3 * other.across, l.up = 1e-3 * other.up;
    return l;
}

[shader("vertex")]
Varying vsCrowd(uint vertex : SV_VertexID, uint instance : SV_InstanceID) {
    CrowdHead* head = gPush.head;
    const bool coarse = (gPush.flags & kCoarse) != 0;
    const uint i = vertex / 6 + (coarse ? found()->fine : gPush.batch == kWhole ? 0 : found()->first[gPush.batch]);
    float* words = gPush.copies + i * crowdStride(head->poses) + 9 * head->poses;
    Varying o = {};
    o.at = float4(0, 0, -1, 1);
    o.tint = float4(words[0], words[1], words[2], words[3]), o.glow = float3At(words + 8);
    const uint piece = asuint(words[6]);
#ifdef CROWD_MARKS
    o.tile = 0;
    if ((wears()[crowdDrawOf(asuint(words[4]))].flags & kCrowdPainted) != 0) {
        o.tile = tileOfCopy(asuint(words[5]));
        if (o.tile.y == 0) return o;
    }
#endif
    o.what = uint4(crowdDrawOf(asuint(words[4])), coarse ? (i - found()->fine) * kCrowdLevels / found()->coarse : instance, piece, 0);
    // Of the coarse layer's levels the k-th holds the copies from k N / kCrowdLevels on (crowdArguments).
    if (coarse) for (const uint n = found()->coarse; (o.what.y + 1) * n / kCrowdLevels <= i - found()->fine;) ++o.what.y;
    const uint last = head->poses - 1, p0 = coarse ? 0 : min(instance, last), p1 = coarse ? last : min(instance + 1, last);
    Leaf from = leafAt(gPush.copies, head->poses, i, p0), to = p1 == p0 + 1 ? leafAfter(gPush.copies, head->poses, i, p0) : leafAt(gPush.copies, head->poses, i, p1);
    from = notNothing(from, to), to = notNothing(to, from);
    if ((gPush.flags & kNearest) != 0) {
        const float side = max(dot(from.across, from.across), dot(from.up, from.up)) * head->focal * head->focal;
        if (o.tint.w * wears()[o.what.x].most < kWeight || side < kLeast * kLeast * from.corner.z * from.corner.z) return o;
    } else {
        // Its light in its slice; in the coarse layer, which has none, over all of them.
        const uint copy = asuint(words[5]), slices = p1 - p0;
        CrowdSent sent = crowdSent(gPush.light, head->poses, copy, p0);
        if (slices == 1) sent = mixOf(sent, crowdSent(gPush.light, head->poses, copy, p1), lateShare(from, to));
        else for (uint k = p0 + 1; k <= p1; ++k) sent = mixOf(sent, crowdSent(gPush.light, head->poses, copy, k), 1.0 / float(k - p0 + 1));
        o.by = sent.by, o.beside = sent.beside;
    }
    const float2 size = float2(head->size);
    Swept all = sweptOver(head, from, to, 0.7 * (coarse ? float(head->coarse) : 1.0));
    if (piece != 0) {
        o.what.w = crowdCellBits(crowdGrid(head), coarse);
        all = within(all, float2(cellOf(piece) << o.what.w), float(1u << o.what.w));
    }
    if (!all.any) return o;
    const uint c = vertex % 6, e = c < 3 ? c : c == 3 ? 2 : c == 4 ? 1 : 3;
    const float2 at = sweptAt(all, bool2((e & 1) != 0, (e & 2) != 0));
    o.q0 = mul(back(from), float3(at, 1)), o.q1 = mul(back(to), float3(at, 1));
    // Its place in the target.
    const uint2 beside = coarse ? head->lowBeside : head->beside, one = coarse ? head->low * head->coarse : head->size;
    const float2 place = (at + float2(one * uint2(o.what.y % beside.x, o.what.y / beside.x))) / float2(one * beside);
    o.at = float4(place * float2(2, -2) + float2(-1, 1), 0.5 * (o.q0.z + o.q1.z) * head->near, 1);
    if (all.behind) o.at.z = clamp(o.at.z, 0.0, 1.0);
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
int2 hidingPixel(float2 at) { return clamp(int2(floor(at)), 0, int2(gPush.head->size) - 1); }
bool still() { return gPush.head->poses < 2; }
// 1: before all that is solid thereabouts, 0: behind it all, -1: that has to be asked.
int seenAtOnce(float2 at, float nearest, float farthest, uint slice) {
    const uint2 px = uint2(hidingPixel(at));
    float2 about = 0.0;
    if ((gPush.flags & kHides) != 0) {
        const SolidTile tile = gPush.tiles[crowdTile(gPush.head, px)];
        about = float2(tile.least, tile.most);
    }
    if ((gPush.flags & kCards) != 0) about = max(about, gPush.about[crowdSquare(gPush.head, px / 8, slice)]);
    return 1.0 / farthest > about.y ? 1 : 1.0 / nearest <= about.x ? 0 : -1;
}
// `slope`: how one over its distance goes from pixel to pixel, for what is solid is known at places of the pixel: a stroke that lies on a
// floor lies on it at each of them.
// `z0`, `z1`: how far it is as its slice opens and as it closes.
float seen(float2 at, float z0, float z1, uint slice, Part part, float2 slope) {
    CrowdHead* head = gPush.head;
    const int2 px = hidingPixel(at);
    const bool hides = (gPush.flags & kHides) != 0;
    StandsThere there = {};
    if (hides) there = standsThere(behind(), head, uint2(px));
    float n = 0;
    if (still()) {  // the first half of the shutter has all four places
        [ForceUnroll] for (uint m = 0; m < 4; ++m) n += 1.0 / z0 + dot(slope, kCrowdPlaces[placeInEighth(m)] - 0.5) > (hides ? there.near(m) : 0.0) ? 0.25 : 0.0;
        return n;
    }
    // In either half of its stay at the pixel.
    float2 cards = 0.0;
    if ((gPush.flags & kCards) != 0) cards = gPush.then.Load(int3(px + int2(head->size * uint2(slice & 1, slice >> 1)), 0));
    const float half = 0.25 * min(part.cover, 1.0);
    [ForceUnroll] for (uint h = 0; h < 2; ++h) {
        const uint m = 2 * slice + h;
        const float its = 1.0 / lerp(z0, z1, part.when + (h == 0 ? -half : half)) + dot(slope, kCrowdPlaces[placeInEighth(m)] - 0.5);
        if (its > max(hides ? there.near(m) : 0.0, cards[h])) n += h == 0 ? part.early : 1.0 - part.early;
    }
    return n;
}

// A piece is no more of the copy than what lies in its square.
bool mine(Varying i, float2 at) { return i.what.z == 0 || all(uint2(int2(floor(at))) >> i.what.w == cellOf(i.what.z)); }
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
    const float3 m = 0.5 * (i.q0 + i.q1), mx = ddx(m), my = ddy(m);  // before what ends some pixels of four and not others
    if (!(i.q0.z > 0 && i.q1.z > 0) || !mine(i, at)) return r;
    const float z0 = 1 / i.q0.z, z1 = 1 / i.q1.z;
    const int known = hides && (gPush.flags & (kHides | kCards)) != 0 ? seenAtOnce(at, min(z0, z1), max(z0, z1), i.what.y) : 1;
    if (known == 0) return r;
    const float2 uv = m.xy / m.z, x = (mx.xy - uv * mx.z) / m.z, y = (my.xy - uv * my.z) / m.z;
    const uint flags = d->flags;
    float2 texel = 1.0 / max(float2(d->u.w, d->v.w), 1.0);
#ifdef CROWD_MARKS
    const bool painted = i.tile.y != 0;
    if (painted) texel = 1.0 / float2(max(i.tile.yz, 3) - 2);
#endif
    const Part s = stretch(i.q0.xy * z0, i.q1.xy * z1, x, y, texel);
    if (s.cover <= 0.0) return r;
    float4 c = 1.0;
    if ((flags & kCrowdPicture) != 0)
        c = nonuniform(d->picture).SampleGrad(nonuniform(d->read), pictureAt(d->u, d->v, s.at), pictureBy(d->u, d->v, s.along), pictureBy(d->u, d->v, s.across));
    float3 gives = 0.0;
    if ((flags & kCrowdGlow) != 0)
        gives = (nonuniform(d->glow).SampleGrad(nonuniform(d->readGlow), pictureAt(d->u2, d->v2, s.at), pictureBy(d->u2, d->v2, s.along), pictureBy(d->u2, d->v2, s.across)).rgb);
    float3 light = crowdSends(flags, c, gives, i.tint.rgb, i.by, i.beside, i.glow);
    r.asIs = (flags & kFlagDisplay) != 0;
#ifdef CROWD_MARKS
    if (painted) {
        const Answered a = answeredAlong(i.tile, s.at, s.along);
        c = a.light, light = a.light.rgb, r.asIs = a.asIs;
    }
#endif
    // Of one that stands still, of how much of the pixel its light is all there is: where its opacity changes over the pixel, less.
    const float vary = ddx(c.a) * ddx(c.a) + ddy(c.a) * ddy(c.a);
    r.touched = s.cover * c.a * c.a / max(c.a * c.a + vary / 12.0, 1e-12);
    float4 o = float4(light, c.a) * (s.cover * i.tint.w);
    r.own = c.a * i.tint.w;
    const float distance = lerp(z0, z1, s.when);
    if (known < 0) {
        const float n = seen(at, z0, z1, i.what.y, s, float2(mx.z, my.z));
        o *= n, r.touched *= n;
    }
    float parts = 0;
    if ((gPush.flags & kParted) != 0) {
        const float pane = veilsThere(behind(), head, uint2(hidingPixel(at)))[i.what.y];
        r.under = 1.0 / distance < pane;
        if (r.under) parts = 1.0 / pane;
    }
    if ((gPush.flags & kUnderLow) != 0 && o.a > 0) {
        const float4 before = crowdLowBetween(head, gPush.low, at, parts, distance);
        o.rgb = o.rgb * before.a + before.rgb * o.a;
    }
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
    if (any(p < 0.0) || any(p > 1.0) || !mine(i, ownPlace(i, false))) discard;
    float a = i.tint.w;
    if ((d->flags & kCrowdPicture) != 0) a *= nonuniform(d->picture).SampleGrad(nonuniform(d->read), pictureAt(d->u, d->v, p), pictureBy(d->u, d->v, x), pictureBy(d->u, d->v, y)).a;
#ifdef CROWD_MARKS
    if (i.tile.y != 0) a *= answersAt(i.tile, p).a;
#endif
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
    if (gPush.low.Load(int3(int2(i.at.xy), 0)).a * max(asfloat(gPush.light[0]), 1.0) > 0.25 / 3295) discard;
}
