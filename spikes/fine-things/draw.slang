// A body of fine things as a picture: its strands' points placed and lit, their pieces put in tiles of eight pixels, the nearest first,
// and there laid one behind the other by the exact share of each pixel that each covers.
#include "body.slang"
struct Way { float3 eye; float tan_; float3 right; float cover; float3 up; uint tilesX; float3 ahead; uint slots; float3 eye1; uint kept; float3 right1; float wider; float3 up1; float ramp; float3 ahead1; uint tilesY; float nearest, farthest; };
ConstantBuffer<Way> w;   // the camera at the opening and at the close; how many strands are drawn and by how much wider
struct Point { float3 at; float width; float2 moves; uint2 colour; };  // px, px and the distance; px over the shutter; halves: its light and how much of its width it covers
RWStructuredBuffer<Point> gPointOut;
StructuredBuffer<Point> gPoint;
RWStructuredBuffer<uint> gPairs;      // how many
RWStructuredBuffer<uint2> gKeyOut;    // tile << 17 | how far, and the piece
StructuredBuffer<uint2> gKey;
RWStructuredBuffer<uint> gArgs;
StructuredBuffer<float4> gGround;     // the light of what is behind, and how far it is
RWStructuredBuffer<float4> gGroundOut, gPicture;

float2 onto(float3 p, float3 eye, float3 right, float3 up, float3 ahead, out float far) {
    const float3 q = p - eye;
    far = dot(q, ahead);
    return float2(dot(q, right), -dot(q, up)) / max(far, 1e-6) * (.5 * float(g.height) / w.tan_) + .5 * float2(g.width, g.height);
}
// How much of strand s is there: all of those that are kept, but the last of them come and go little by little.
float share(uint s) { return saturate((float(w.kept) - float(s)) / max(w.ramp * float(w.kept), 1.0)); }

[shader("compute")]
[numthreads(64, 1, 1)]
void csPoints(uint3 t : SV_DispatchThreadID) {
    const uint i = t.x + g.row, s = i / g.points, k = i % g.points;
    if (s >= w.kept) return;
    const float4 p = gP[i];
    Point o = (Point)0;
    float far, far1;
    o.at.xy = onto(p.xyz, w.eye, w.right, w.up, w.ahead, far);
    o.moves = onto(p.xyz, w.eye1, w.right1, w.up1, w.ahead1, far1) - o.at.xy;
    o.at.z = far;
    o.width = 2.0 * p.w * w.wider * share(s) * (.5 * float(g.height) / w.tan_) / max(far, 1e-6);
    const float3 v = normalize(w.eye - p.xyz);
    // Behind so much of the body that nothing of it is seen.
    if (far <= 0.0 || through(p.xyz, v, 1.0, 1e6) < .004) { o.width = 0.0; gPointOut[i] = o; return; }
    const float3 a = gP[k > 0u ? i - 1u : i].xyz, b = gP[k + 1u < g.points ? i + 1u : i].xyz;
    const Near about = { gNear[i], gFit[i], i, i, 0.0, 2.0 };
    const float3 light = strandLit(p.xyz, normalize(b - a), v, colourAt(s, float(k) / float(g.points - 1u)), about, 3u, (g.part & 8u) != 0u ? w.wider * share(s) : 1.0);
    // One that stands for many covers as much as they do, spread over as much of the picture as lies between it and the next that is drawn.
    const float all = cellAt(p.xyz, 0.0).all, px = (.5 * float(g.height) / w.tan_) / far, own = o.width;
    const float between = sqrt(w.wider * 2.0 * p.w * gGrid.cell / max(all, 1e-4)) * px;
    o.width = max(own, min(between, w.cover));
    o.colour = uint2(f32tof16(light.x) | f32tof16(light.y) << 16, f32tof16(light.z) | f32tof16(own / o.width) << 16);
    gPointOut[i] = o;
}

static const uint kTile = 8u;
[shader("compute")]
[numthreads(64, 1, 1)]
void csPieces(uint3 t : SV_DispatchThreadID) {
    const uint i = t.x + g.row, k = i % g.points;
    if (i / g.points >= w.kept || k + 1u >= g.points) return;
    const Point a = gPoint[i], b = gPoint[i + 1u];
    const float wide = max(a.width, b.width);
    if (!(wide > 0.0)) return;
    const float2 u = b.at.xy - a.at.xy;
    const float size = length(u);
    const float2 n = size > 1e-6 ? float2(-u.y, u.x) / size : float2(1, 0);
    const float2 lo = min(min(a.at.xy, b.at.xy), min(a.at.xy + a.moves, b.at.xy + b.moves)) - .5 * wide - .5, hi = max(max(a.at.xy, b.at.xy), max(a.at.xy + a.moves, b.at.xy + b.moves)) + .5 * wide + .5;
    if (any(hi < 0.0) || any(lo >= float2(g.width, g.height))) return;
    const int2 from = int2(clamp(floor(lo / float(kTile)), 0.0, float2(w.tilesX, w.tilesY) - 1.0)), to = int2(clamp(floor(hi / float(kTile)), 0.0, float2(w.tilesX, w.tilesY) - 1.0));
    const float2 moves = .5 * (a.moves + b.moves), middle = .5 * (a.at.xy + b.at.xy) + .5 * moves;
    const float reach = .5 * wide + .5 * (abs(n.x) + abs(n.y)) + .5 * abs(dot(moves, n)), side = .5 * float(kTile) * (abs(n.x) + abs(n.y));
    for (int y = from.y; y <= to.y; ++y) for (int x = from.x; x <= to.x; ++x) {
        const float2 c = (float2(x, y) + .5) * float(kTile);
        if (abs(dot(c - middle, n)) > reach + side) continue;
        const float along = size > 1e-6 ? saturate(dot(c - .5 * moves - a.at.xy, u) / (size * size)) : .5;
        const float far = lerp(a.at.z, b.at.z, along);
        const uint depth = uint(saturate((far - w.nearest) / (w.farthest - w.nearest)) * 131071.0);
        const uint at = gPairs[0];
        uint slot;
        InterlockedAdd(gPairs[0], 1u, slot);
        if (slot < g.most) gKeyOut[slot] = uint2((uint(y) * w.tilesX + uint(x)) << 17 | depth, i);
    }
}
[shader("compute")]
[numthreads(1, 1, 1)]
void csArgs() {
    const uint n = min(gPairs[0], g.most);
    gArgs[0] = (n + 1023u) / 1024u, gArgs[1] = 1u, gArgs[2] = 1u, gArgs[3] = n;
}

// ---- the order: eight bits a pass, as cpp/render/cells has it ---------------------------------------------------------
RWStructuredBuffer<uint> gCounts;     // by block of 1024, 256 words; behind the last, one a digit
static const uint kBlocks = 8192u;
groupshared uint gsCount[256], gsSum[512], gsMask[256 * 8], gsTo[256];
StructuredBuffer<uint> gMany;
[shader("compute")]
[numthreads(256, 1, 1)]
void csCount(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    gsCount[lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    for (uint k = 0; k < 4u; ++k) {
        const uint i = group.x * 1024u + k * 256u + lane;
        if (i < gMany[3]) InterlockedAdd(gsCount[gKey[i].x >> g.part & 255u], 1u);
    }
    GroupMemoryBarrierWithGroupSync();
    gCounts[group.x * 256u + lane] = gsCount[lane];
}
uint before(uint lane, uint own) {
    gsSum[lane] = own;
    uint half_ = 0u;
    for (uint by = 1u; by < 256u; by *= 2u) {
        GroupMemoryBarrierWithGroupSync();
        const uint v = gsSum[half_ + lane] + (lane >= by ? gsSum[half_ + lane - by] : 0u);
        half_ ^= 256u;
        gsSum[half_ + lane] = v;
    }
    GroupMemoryBarrierWithGroupSync();
    return gsSum[half_ + lane] - own;
}
[shader("compute")]
[numthreads(256, 1, 1)]
void csBefore(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint blocks = (gMany[3] + 1023u) / 1024u, part = (blocks + 255u) / 256u, first = lane * part, end = min(first + part, blocks);
    uint own = 0u;
    for (uint b = first; b < end; ++b) own += gCounts[b * 256u + group.x];
    uint sum = before(lane, own);
    if (lane == 255u) gCounts[kBlocks * 256u + group.x] = sum + own;
    for (uint b = first; b < end; ++b) { const uint of = gCounts[b * 256u + group.x]; gCounts[b * 256u + group.x] = sum; sum += of; }
}
[shader("compute")]
[numthreads(256, 1, 1)]
void csPlace(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    gsTo[lane] = before(lane, gCounts[kBlocks * 256u + lane]) + gCounts[group.x * 256u + lane];
    for (uint k = 0; k < 4u; ++k) {
        for (uint j = 0; j < 8u; ++j) gsMask[8u * lane + j] = 0u;
        GroupMemoryBarrierWithGroupSync();
        const uint i = group.x * 1024u + k * 256u + lane;
        const bool there = i < gMany[3];
        uint2 key = 0u;
        uint digit = 0u;
        if (there) { key = gKey[i], digit = key.x >> g.part & 255u; InterlockedOr(gsMask[8u * digit + lane / 32u], 1u << (lane & 31u)); }
        GroupMemoryBarrierWithGroupSync();
        if (there) {
            uint to = gsTo[digit] + countbits(gsMask[8u * digit + lane / 32u] & ((1u << (lane & 31u)) - 1u));
            for (uint j = 0; j < lane / 32u; ++j) to += countbits(gsMask[8u * digit + j]);
            gKeyOut[to] = key;
        }
        GroupMemoryBarrierWithGroupSync();
        uint had = 0u;
        for (uint j = 0; j < 8u; ++j) had += countbits(gsMask[8u * lane + j]);
        gsTo[lane] += had;
    }
}
RWStructuredBuffer<uint2> gRangeOut;  // of each tile, from where to where its pieces are
StructuredBuffer<uint2> gRange;
[shader("compute")]
[numthreads(64, 1, 1)]
void csRanges(uint3 t : SV_DispatchThreadID) {
    const uint n = gMany[3];
    if (t.x >= n) return;
    const uint tile = gKey[t.x].x >> 17;
    if (t.x == 0u || gKey[t.x - 1u].x >> 17 != tile) gRangeOut[tile].x = t.x;
    if (t.x + 1u == n || gKey[t.x + 1u].x >> 17 != tile) gRangeOut[tile].y = t.x + 1u;
}

// ---- the picture --------------------------------------------------------------------------------------------------------
// The integral up to x of what a pixel shows of a line's cross-section: the pixel's square seen along the line is as wide as two boxes,
// a and b, laid over one another. From 0 to 1.
float upTo(float x, float a, float b) {
    const float lo = min(a, b), hi = max(max(a, b), 1e-4), out_ = .5 * (hi + lo), in_ = .5 * (hi - lo), c = abs(x);
    float r;
    if (c >= out_) r = .5;
    else if (c <= in_) r = c / hi;
    else { const float d = out_ - c; r = .5 - .5 * d * d / (hi * max(lo, 1e-6)); }
    return x < 0.0 ? .5 - r : .5 + r;
}
groupshared uint gsOpen;
static const uint kSlots = 4u;
[shader("compute")]
[numthreads(kTile, kTile, 1)]
void csTiles(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint index : SV_GroupIndex) {
    const uint2 p = group.xy * kTile + lane.xy;
    const uint2 range = gRange[group.y * w.tilesX + group.x];
    const bool inside = p.x < g.width && p.y < g.height;
    const float4 ground = inside ? gGround[p.y * g.width + p.x] : 0.0;
    const float2 c = float2(p) + .5;
    const uint slots = w.slots;
    float left[kSlots] = { 1.0, 1.0, 1.0, 1.0 };
    float3 sum = 0.0;
    float most = 1.0;
    for (uint i = range.x; i < range.y; ++i) {
        if (((i - range.x) & 15u) == 15u) {
            GroupMemoryBarrierWithGroupSync();
            if (index == 0u) gsOpen = 0u;
            GroupMemoryBarrierWithGroupSync();
            if (inside && most > .003) InterlockedOr(gsOpen, 1u);
            GroupMemoryBarrierWithGroupSync();
            if (gsOpen == 0u) break;
        }
        const uint piece = gKey[i].y;
        const Point a = gPoint[piece], b = gPoint[piece + 1u];
        const float2 moves = .5 * (a.moves + b.moves);
        const float2 u = b.at.xy - a.at.xy;
        const float size = max(length(u), 1e-4);
        const float2 way = u / size, n = float2(-way.y, way.x);
        const float smear = abs(dot(moves, n)) / float(slots), smearAlong = abs(dot(moves, way)) / float(slots);
        // The pixel's square and the way gone in a slot, seen along the line: three boxes, of which the two smaller go as one.
        const float2 square = float2(max(abs(n.x), abs(n.y)), min(abs(n.x), abs(n.y)));
        const float big = max(square.x, smear), rest = sqrt(square.y * square.y + min(square.x, smear) * min(square.x, smear));
        const float bigAlong = max(square.x, smearAlong), restAlong = sqrt(square.y * square.y + min(square.x, smearAlong) * min(square.x, smearAlong));
        const float covers0 = f16tof32(a.colour.y >> 16), covers1 = f16tof32(b.colour.y >> 16);
        most = 0.0;
        for (uint k = 0; k < slots; ++k) {
            const float2 q = c - a.at.xy - moves * ((float(k) + .5) / float(slots));
            const float d = dot(q, n), l = dot(q, way), f = saturate(l / size);
            const float wide = lerp(a.width, b.width, f);
            const float cover = (upTo(d + .5 * wide, big, rest) - upTo(d - .5 * wide, big, rest)) * (upTo(l, bigAlong, restAlong) - upTo(l - size, bigAlong, restAlong)) * lerp(covers0, covers1, f);
            if (cover > 0.0 && lerp(a.at.z, b.at.z, f) < ground.w) {
                const float3 light = lerp(float3(f16tof32(a.colour.x), f16tof32(a.colour.x >> 16), f16tof32(a.colour.y)), float3(f16tof32(b.colour.x), f16tof32(b.colour.x >> 16), f16tof32(b.colour.y)), f);
                const float has = left[k] * min(cover, 1.0);
                sum += light * has, left[k] -= has;
            }
            most = max(most, left[k]);
        }
    }
    if (!inside) return;
    float open_ = 0.0;
    for (uint k = 0; k < slots; ++k) open_ += left[k];
    gPicture[p.y * g.width + p.x] = float4((sum + ground.rgb * open_) / float(slots), 1.0 - open_ / float(slots) * (ground.w < 1e5 ? 0.0 : 1.0));
}

// The solids by themselves, a ray a pixel.
[shader("compute")]
[numthreads(8, 8, 1)]
void csGround(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.width || t.y >= g.height) return;
    const float2 at = (float2(t.xy) + .5) / float2(g.width, g.height) * 2.0 - 1.0;
    const float3 d = normalize(w.ahead + w.right * (at.x * w.tan_ * float(g.width) / float(g.height)) - w.up * (at.y * w.tan_));
    const Meets m = solid(w.eye, d, 1e6);
    gGroundOut[t.y * g.width + t.x] = m.any ? float4((g.part & 64u) != 0u ? 0.0 : solidLit(w.eye + d * m.far, m.normal), m.far * dot(d, w.ahead)) : float4(0, 0, 0, 1e6);
}
