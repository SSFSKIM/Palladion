// Copies of opaque flat pictures that are small in the picture (cpp's crowd.h), where something moves. Which of them is before
// which is asked at each place and moment, by the depth of a raster: tiles that lie edge to edge let nothing through, and of two
// that cross each other each one is seen where it is the nearer.
//
// A pixel of a slice of the shutter has eight samples: the four places of the view's own, in each half of the slice, each at a
// moment of its own. So a picture of one place and moment lies beside seven others in the target, an instance each, and a frame
// has 32 moments. crowdCardsSum makes of them what engine.crowd lays behind its own copies, and what hides those.
import palladion.gpu.push;
#include "crowd_over.slang"
#include "crowd_colour.slang"
#include "crowd_behind.slang"
struct Push {
    CrowdHead* head;
    float* copies;
    uint* light;           // engine.crowd.light's
    uint slice, flags;     // kSolids...
    [MayBeNull] SolidTile* tiles;  // what stands there (CrowdBehind), with kSolids
    [MayBeNull] SolidAsked* asked;
    [MayBeNull] SolidPixel* solid;
};
[[vk::push_constant]] ConstantBuffer<Push> gDraw;
struct SumPush {
    CrowdHead* head;
    float2* about;         // of each 8 x 8 pixels the least and the most of what `then` has, by crowdSquare; then crowdTouched's
    uint slice, flags;
    [MayBeNull] SolidAsked* asked;                // with kParted
    [MayBeNull] VeilPixel* veil;
    DescriptorHandle<Texture2D<float4>> colour;
    DescriptorHandle<Texture2D<float>> depth;
    DescriptorHandle<Texture2D<float4>> low;
    DescriptorHandle<RWTexture2D<float2>> then;   // for each slice how near they are in its halves, 0 where they aren't: laid as `light` is
    DescriptorHandle<RWTexture2D<float4>> light, shown, under, underShown;
};
[[vk::push_constant]] ConstantBuffer<SumPush> gSum;
static const uint kSolids = 1u;    // something stands there
static const uint kUnderLow = 2u;  // there are coarse copies
static const uint kBoth = 4u;      // some of the frame's copies are light and some are shown as they are
static const uint kParted = 8u;    // something among them lets others through
static const uint kFlagDisplay = 2u;  // of a look: shown as it is

static const uint kMomentOf[4] = { 0u, 2u, 3u, 1u };  // of a half's four, by the places: each place looks at even distances of time
uint2 tileAt(uint sample) { return uint2(sample & 3u, sample >> 2); }
float nearOf(CrowdHead* head, float depth) { return (depth - head->depth.x) / head->depth.y; }  // one over the distance

struct Varying {
    float4 at : SV_Position;
    float2 uv : UV;                       // the shares of the copy's two sides
    nointerpolation float3 tint : TINT;
    nointerpolation float3 by : BY;
    nointerpolation float3 beside : BESIDE;
    nointerpolation float3 glow : GLOW;
    nointerpolation uint2 what : WHAT;    // its draw, and which sample's picture
};
[shader("vertex")]
Varying vsCards(uint vertex : SV_VertexID, uint sample : SV_InstanceID) {
    CrowdHead* head = gDraw.head;
    const uint i = crowdFound(head)->fine + crowdFound(head)->coarse + vertex / 3, c = vertex % 3;
    float* words = gDraw.copies + i * crowdStride(head->poses) + 9 * head->poses;
    const float t = 0.5 * (float(sample >> 2) + (float(kMomentOf[sample & 3u]) + 0.5) / 4.0);  // of the slice
    Leaf from = leafAt(gDraw.copies, head->poses, i, gDraw.slice), to = leafAt(gDraw.copies, head->poses, i, gDraw.slice + 1);
    if (gDraw.slice != 0u && crowdLeapOf(asuint(words[4])) == gDraw.slice) {  // nobody knows when: in the middle
        if (t < 0.5) to = from;
        else from = to;
    }
    const Leaf now = { lerp(from.corner, to.corner, t), lerp(from.across, to.across, t), lerp(from.up, to.up, t) };
    Varying o;
    o.uv = float2(c == 1 ? 2.0 : 0.0, c == 2 ? 2.0 : 0.0);  // one triangle, half of which is the copy: hundreds of thousands are a few pixels large
    const float3 p = now.corner + now.across * o.uv.x + now.up * o.uv.y;
    const float2 size = float2(head->size), all = size * float2(4, 2);
    const float2 onto = p.xy * head->focal + p.z * (head->middle + 0.5 - kCrowdPlaces[sample & 3u] + size * float2(tileAt(sample)));  // px, times p.z
    o.at = float4((2.0 * onto / all - p.z) * float2(1, -1), head->depth.x * p.z + head->depth.y, p.z);
    o.tint = float3At(words), o.glow = float3At(words + 8);
    o.by = 1.0, o.beside = 0.0;
    if ((asuint(words[4]) & kCrowdShown) == 0u) {
        // As it is at the moment, between those that it was asked at: but where it shows its other side in between, as at the one
        // that has the side which is seen.
        uint* light = crowdCardLight(head, gDraw.light, asuint(words[5]));
        const uint parts = light[0];
        const float f = min(t * float(parts), float(parts) - 1e-3), into = frac(f);
        const uint n = gDraw.slice * parts + uint(f);
        const Leaf a = { lerp(from.corner, to.corner, floor(f) / float(parts)), lerp(from.across, to.across, floor(f) / float(parts)), lerp(from.up, to.up, floor(f) / float(parts)) };
        const Leaf b = { lerp(from.corner, to.corner, ceil(f) / float(parts)), lerp(from.across, to.across, ceil(f) / float(parts)), lerp(from.up, to.up, ceil(f) / float(parts)) };
        const float mine = areaOf(now), first = areaOf(a), last = areaOf(b);
        uint* at = light + 1 + kCrowdLightEach * n;
        const CrowdSent sent = mixOf(crowdSentAt(at), crowdSentAt(at + kCrowdLightEach), first * last >= 0.0 ? into : mine * last > 0.0 ? 1.0 : 0.0);
        o.by = sent.by, o.beside = sent.beside;
    }
    o.what = uint2(crowdDrawOf(asuint(words[4])), sample);
    return o;
}
[shader("fragment")]
float4 fsCards(Varying i) : SV_Target0 {
    CrowdHead* head = gDraw.head;
    CrowdWear* d = crowdWears(head) + i.what.x;
    const uint flags = d->flags;
    float4 c = 1.0;
    float3 gives = 1.0;
    const float2 x = ddx(i.uv), y = ddy(i.uv);
    const int2 at = int2(i.at.xy) - int2(head->size * tileAt(i.what.y));
    if ((flags & kCrowdPicture) != 0) c = float4(nonuniform(d->picture).SampleGrad(nonuniform(d->read), pictureAt(d->u, d->v, i.uv), pictureBy(d->u, d->v, x), pictureBy(d->u, d->v, y)).rgb, 1);
    if ((flags & kCrowdGlow) != 0) gives = nonuniform(d->glow).SampleGrad(nonuniform(d->readGlow), pictureAt(d->u2, d->v2, i.uv), pictureBy(d->u2, d->v2, x), pictureBy(d->u2, d->v2, y)).rgb;
    if (any(i.uv > 1.0 + 1e-6)) discard;  // past it; two that lie edge to edge let nothing through
    if (any(at < 0) || any(at >= int2(head->size))) discard;  // the picture beside it
    if ((gDraw.flags & kSolids) != 0u) {
        const float near = nearOf(head, i.at.z);
        if (near <= gDraw.tiles[crowdTile(head, uint2(at))].most &&
            near <= standsThere({ gDraw.tiles, gDraw.asked, gDraw.solid, nullptr }, head, uint2(at)).near(2u * gDraw.slice + (i.what.y >> 2), i.what.y & 3u)) discard;
    }
    return float4(min(crowdSends(flags, c, gives, i.tint, i.by, i.beside, i.glow), 65504.0), (flags & kFlagDisplay) != 0 ? 2.0 : 1.0);
}

groupshared float gLeast[64], gMost[64];
groupshared uint gTouched[8];
[numthreads(8, 8, 1)]
void crowdCardsSum(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint index : SV_GroupIndex) {
    CrowdHead* head = gSum.head;
    const uint2 size = head->size;
    const uint slice = gSum.slice;
    if (index < 8u) gTouched[index] = 0u;
    GroupMemoryBarrierWithGroupSync();
    uint places = 0u;
    const bool there = all(id.xy < size), parted = (gSum.flags & kParted) != 0u;
    const int2 px = int2(min(id.xy, size - 1)), slab = px + int2(size * uint2(slice & 1u, slice >> 1));
    float2 cards = 0.0;
    float pane = 0.0;
    if (parted) pane = veilsThere({ nullptr, gSum.asked, nullptr, gSum.veil }, head, uint2(px))[slice];
    // Before what parts them and behind it: their light, that of those shown as they are, how many samples, and how far away.
    float3 light[2] = { float3(0), float3(0) }, shown[2] = { float3(0), float3(0) };
    float cover[2] = { 0.0, 0.0 }, far[2] = { 0.0, 0.0 };
    [ForceUnroll] for (uint half = 0; half < 2u; ++half) {
        uint n = 0u;
        float deep = 0.0;
        [ForceUnroll] for (uint s = 0; s < 4u; ++s) {
            const int2 at = px + int2(size * uint2(s, half));
            const float4 c = gSum.colour.Load(int3(at, 0));
            if (c.a <= 0.0) continue;
            places |= 1u << s;
            const float d = nearOf(head, gSum.depth.Load(int3(at, 0)));
            const uint k = parted && d < pane ? 1u : 0u;
            if ((gSum.flags & kBoth) != 0u && c.a > 1.5) shown[k] += c.rgb;
            else light[k] += c.rgb;
            cover[k] += 1.0, far[k] += 1.0 / d, ++n, deep += d;
        }
        if (n >= 2u) cards[half] = deep / float(n);  // their mean: by the nearest they would hide what they pass through too soon
    }
    if (there) {
        [ForceUnroll] for (uint k = 0; k < 2u; ++k) {
            if (k == 1u && !parted) continue;
            float4 l = float4(light[k] / 8.0, 1.0 - cover[k] / 8.0), v = float4(shown[k] / 8.0, l.a);
            if ((gSum.flags & kUnderLow) != 0u && cover[k] > 0.0) {
                const float4 before = crowdLowBetween(head, gSum.low, float2(px) + 0.5, k == 1u ? 1.0 / pane : 0.0, far[k] / cover[k]);
                l.rgb = l.rgb * before.a + before.rgb * (1.0 - l.a);  // never of both kinds
            }
            if (k == 0u) gSum.light[slab] = l;
            else gSum.under[slab] = l;
            if ((gSum.flags & kBoth) == 0u) continue;
            if (k == 0u) gSum.shown[slab] = v;
            else gSum.underShown[slab] = v;
        }
        gSum.then[slab] = cards;
    }
    gLeast[index] = min(cards.x, cards.y), gMost[index] = max(cards.x, cards.y);
    if (there && places != 0u) InterlockedOr(gTouched[id.y & 7u], places << 4u * (id.x & 7u));
    GroupMemoryBarrierWithGroupSync();
    if (index < 8u && all(group.xy < crowdSquares(head))) {
        uint* to = crowdTouched(head, gSum.about) + crowdSquare(head, group.xy, 0) * 8 + index;
        *to = slice == 0u ? gTouched[index] : *to | gTouched[index];
    }
    if (index != 0u) return;
    float2 o = float2(1e30, 0.0);
    for (uint k = 0; k < 64u; ++k) o = float2(min(o.x, gLeast[k]), max(o.y, gMost[k]));
    if (all(group.xy < crowdSquares(head))) gSum.about[crowdSquare(head, group.xy, slice)] = o;
}
