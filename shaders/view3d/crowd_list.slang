// Which copies of flat pictures a frame shows, how each is drawn, in what order, and where it is within the shutter (cpp's
// crowd.h). Its passes: crowdKeys, 64 rows of one draw a group; the sort (crowd_sort.slang); crowdWrite, 64 copies a group;
// crowdArguments; and of what hides them crowdNearFar and crowdWider.
#include "scene_types.slang"
#include "crowd.h.slang"
struct Lit { StepUniforms* step; DrawRec* draws; };  // what shading.slang asks of what it calls SHADED
static const uint kFold = 32768;  // workgroups along x
static const uint kNoOwn = 0xFFFFFFFFu;

struct Push {
    CrowdHead* head;
    CrowdPose* poses;   // of the draws, draw after draw
    Lit* lit;           // and after it the draws
    CrowdPair* pairs;
    float* copies;      // crowdStride words each, in the order of the pairs
    uint base, end;
};
[[vk::push_constant]] ConstantBuffer<Push> gPush;
#define SHADED gPush.lit
#include "shading.slang"
CrowdDraw* draws() { return (CrowdDraw*)(gPush.lit + 1); }
CrowdFound* found() { return crowdFound(gPush.head); }

uint drawOfUnit(uint unit) {
    uint d = 0;
    for (uint n = gPush.head->draws; n > 1;) {
        const uint half = n / 2;
        if (draws()[d + half].firstUnit <= unit) { d += half; n -= half; }
        else n = half;
    }
    return d;
}

struct Stands { float3 x, y, z, at; };  // a matrix by columns
Stands stands(CrowdDraw d, uint row, uint step) {
    float4* r = (float4*)(d.matrices + step * d.matrixStride + 12 * row);
    const float4 a = r[0], b = r[1], c = r[2];
    Stands s;
    s.x = float3(a.x, b.x, c.x), s.y = float3(a.y, b.y, c.y), s.z = float3(a.z, b.z, c.z), s.at = float3(a.w, b.w, c.w);
    return s;
}
// Between two of its places, or beyond them: it goes straight on, and turns evenly.
Stands between(Stands a, Stands b, float f) {
    Stands o;
    o.at = lerp(a.at, b.at, f), o.x = lerp(a.x, b.x, f), o.y = lerp(a.y, b.y, f), o.z = lerp(a.z, b.z, f);
    // The turn from the one to the other, r, times how much it grows, s.
    const float3 u = cross(a.y, a.z), v = cross(a.z, a.x), w = cross(a.x, a.y);
    const float volume = dot(a.x, u);
    const float large = length(a.x) * length(a.y) * length(a.z);
    if (!(abs(volume) > 1e-6 * large)) return o;
    float3 r[3];  // rows
    [ForceUnroll] for (uint k = 0; k < 3; ++k) r[k] = (u * b.x[k] + v * b.y[k] + w * b.z[k]) / volume;
    const float grown = dot(r[0], cross(r[1], r[2]));
    if (!(grown > 1e-6)) return o;
    const float s = pow(grown, 1.0 / 3.0);
    [ForceUnroll] for (uint k = 0; k < 3; ++k) r[k] /= s;
    if (abs(dot(r[0], r[1])) + abs(dot(r[1], r[2])) + abs(dot(r[2], r[0])) > 1e-2 || abs(dot(r[0], r[0]) - 1) + abs(dot(r[1], r[1]) - 1) > 1e-2) return o;  // it is no turn
    const float3 axis = 0.5 * float3(r[2].y - r[1].z, r[0].z - r[2].x, r[1].x - r[0].y);
    const float sine = length(axis), cosine = 0.5 * (r[0].x + r[1].y + r[2].z - 1);
    if (sine < 1e-3) return o;  // straight is then within a millionth of its size
    const float angle = atan2(sine, cosine) * f, si = sin(angle), co = cos(angle), by = pow(s, f);
    const float3 n = axis / sine;
    o.x = by * (a.x * co + cross(n, a.x) * si + n * (dot(n, a.x) * (1 - co)));
    o.y = by * (a.y * co + cross(n, a.y) * si + n * (dot(n, a.y) * (1 - co)));
    o.z = by * (a.z * co + cross(n, a.z) * si + n * (dot(n, a.z) * (1 - co)));
    return o;
}
// The rows are known at steps that each stand in the middle of their share of the shutter.
Leaf leafOf(CrowdDraw d, uint row, uint pose) {
    CrowdHead* head = gPush.head;
    Stands s = stands(d, row, 0);
    if (d.rowSteps > 1) {
        const float at = float(pose) / float(max(head->poses - 1, 1u)) * float(d.rowSteps) - 0.5;
        const uint k = uint(clamp(floor(at), 0.0, float(d.rowSteps - 2)));
        s = between(stands(d, row, k), stands(d, row, k + 1), at - float(k));
    }
    const CrowdPose p = gPush.poses[d.firstPose + pose];
    float3 v[3];
    const float3 from[3] = {p.corner.xyz, p.across.xyz, p.up.xyz};
    [ForceUnroll] for (uint k = 0; k < 3; ++k) {
        const float3 q = s.x * from[k].x + s.y * from[k].y + s.z * from[k].z + (k == 0 ? s.at : 0.0);
        v[k] = float3(dot(p.over[0].xyz, q), dot(p.over[1].xyz, q), dot(p.over[2].xyz, q)) + (k == 0 ? float3(p.over[0].w, p.over[1].w, p.over[2].w) : 0.0);
    }
    Leaf l;
    l.corner = v[0], l.across = v[1], l.up = v[2];
    return l;
}
bool thereAlways(CrowdDraw d, uint row) {
    for (uint s = 0; s < d.rowSteps; ++s)
        if (d.which[s * d.whichStride + row] != d.child) return false;
    return true;
}
// copies.slang's `looked`, and what it finds.
bool lookOf(CrowdDraw d, uint row, out Look look) {
    look = {};
    look.base = d.base, look.emission = d.emission, look.params = d.params;
    bool all = true;
    for (uint k = 0; k < 4; ++k)
        for (uint j = 0; d.own[k] != kNoOwn && j < (k % 3 == 0 ? 3 : 1); ++j) {
            const float v = d.values[d.own[k] + (k % 3 == 0 ? 3 * row + j : row)];
            all = all && (asuint(v) & 0x7F800000u) != 0x7F800000u;
            if (k == 0) look.base[j] = v;
            else if (k == 1) look.params.x = v;
            else if (k == 2) look.emission.w = v;
            else look.emission[j] = v;
        }
    return all;
}
float2 onto(float3 p) { return p.xy / p.z * gPush.head->focal + gPush.head->middle; }

[numthreads(64, 1, 1)]
void crowdKeys(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint unit = gPush.base + group.y * kFold + group.x;
    if (unit >= gPush.end) return;
    CrowdPair* to = gPush.pairs + 64 * unit + thread.x;
    to->key = kCrowdNone, to->row = 64 * unit + thread.x;
    const uint index = drawOfUnit(unit);
    const CrowdDraw d = draws()[index];
    const CrowdWear wear = crowdWears(gPush.head)[index];
    const uint row = (unit - d.firstUnit) * 64 + thread.x;
    if (row >= d.rows || !thereAlways(d, row)) return;
    Look look;
    if (!lookOf(d, row, look)) return;
    const CrowdHead head = *gPush.head;
    // Where it is over the whole shutter, and how far what is on it goes.
    float2 lo = 1e30, hi = -1e30, first[4], shift = 0;
    float nearest = 1e30, farthest = -1e30, size = 0, area = 0;
    bool finite = true;
    for (uint k = 0; k < head.poses; ++k) {
        const Leaf l = leafOf(d, row, k);
        float2 at[4];
        for (uint c = 0; c < 4; ++c) {
            const float3 p = l.corner + ((c & 1) != 0 ? l.across : 0.0) + ((c & 2) != 0 ? l.up : 0.0);
            nearest = min(nearest, p.z), farthest = max(farthest, p.z);
            finite = finite && (asuint(p.x + p.y + p.z) & 0x7F800000u) != 0x7F800000u;
            at[c] = onto(p);
            if (k == 0) first[c] = at[c];
            shift = max(shift, abs(at[c] - first[c]));
            lo = min(lo, at[c]), hi = max(hi, at[c]);
        }
        const float2 a = at[1] - at[0], b = at[2] - at[0];
        if (k == head.poses / 2) size = min(length(a) / max(wear.u.w, 1.0), length(b) / max(wear.v.w, 1.0)), area = abs(a.x * b.y - a.y * b.x);
    }
    if (!finite || !(farthest > head.near)) return;
    const bool crosses = nearest <= head.near;  // it reaches behind the camera
    if (crosses) lo = 0.0, hi = float2(head.size), area = float(head.size.x) * float(head.size.y);
    if (any(hi < -1.0) || any(lo > float2(head.size) + 1.0)) return;
    const Leaf middle = leafOf(d, row, head.poses / 2);
    if ((wear.flags & kCrowdOneSided) != 0) {  // corners that run on as the author's do from its front
        const float3 n = cross(middle.across, middle.up);
        if (!(dot(n, middle.corner) < 0)) return;
    }
    const float most = saturate(look.base.w) * wear.most;
    if (!(most * area > 1e-6)) return;
    const float distance = max(middle.corner.z + 0.5 * (middle.across.z + middle.up.z), head.near);
    // To the coarse layer goes what has nothing finer than its texels, whose edges are none, and what stays about where it is.
    const float finest = wear.soft * size;
    const bool coarse = head.coarse != 0 && !crosses && finest >= float(head.coarse) && max(shift.x, shift.y) <= 2 * finest;
    to->key = (coarse ? 1u << 30 : 0) | asuint(distance) >> 1 & 0x3FFFFFFFu;
    if (coarse) InterlockedAdd(found()->coarse, 1u);
    else InterlockedAdd(found()->fine, 1u);
    if (!coarse && most >= 0.5) InterlockedAdd(found()->heavy, 1u);
}

// The light at a copy's middle, which all of it takes: what its picture's colours are times, what comes to them wherever it
// shows, and what the other picture is times. The one place that reads the colours of these copies.
void lightOf(uint flags, Look look, Leaf l, out float3 by, out float3 beside, out float3 glow) {
    by = saturate(look.base.rgb), beside = 0.0, glow = 0.0;
    if ((flags & kFlagDisplay) != 0) return;
    const CrowdHead head = *gPush.head;
    const float3 at = l.corner + 0.5 * (l.across + l.up);
    float3 n = cross(l.across, l.up);
    if (dot(n, at) > 0) n = -n;  // the side that is seen
    const float3 world = float3(dot(head.scene[0], float4(at, 1)), dot(head.scene[1], float4(at, 1)), dot(head.scene[2], float4(at, 1)));
    n = float3(dot(head.scene[0].xyz, n), dot(head.scene[1].xyz, n), dot(head.scene[2].xyz, n));
    const float3 colour = look.base.rgb, given = max(look.emission.rgb, 0.0) * SHADED->step[0].exposure;
    look.base.w = 1;
    holdMaterial(look);
    look.emission.rgb = 0.0, look.meta = 0;
    float3 whole = 0.0, black = 0.0;
    if (any(colour != 0) || look.params.x < 1) {  // the light of a surface goes straight with its colour
        look.base.rgb = colour, whole = sceneRadiance<kLightsDynamic>(look, world, n, true);
        look.base.rgb = 0.0, black = sceneRadiance<kLightsDynamic>(look, world, n, true);
    }
    by = whole - black, beside = black;
    if ((flags & kCrowdSame) != 0) by += given;
    else if ((flags & kCrowdGlow) != 0) glow = given;
    else beside += given;
}

[numthreads(64, 1, 1)]
void crowdWrite(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint i = (gPush.base + group.y * kFold + group.x) * 64 + thread.x, fine = found()->fine;
    if (i >= fine + found()->coarse) return;
    const CrowdHead head = *gPush.head;
    const CrowdPair p = gPush.pairs[i];
    const uint index = drawOfUnit(p.row / 64);
    const CrowdDraw d = draws()[index];
    const uint flags = crowdWears(gPush.head)[index].flags, row = p.row - 64 * d.firstUnit;
    float* to = gPush.copies + i * crowdStride(head.poses);
    float2 lo = 1e30, hi = -1e30;
    Leaf middle = {};
    for (uint k = 0; k < head.poses; ++k) {
        const Leaf l = leafOf(d, row, k);
        if (k == head.poses / 2) middle = l;
        [ForceUnroll] for (uint j = 0; j < 3; ++j) to[9 * k + j] = l.corner[j], to[9 * k + 3 + j] = l.across[j], to[9 * k + 6 + j] = l.up[j];
    }
    Look look;
    lookOf(d, row, look);
    float3 by, beside, glow;
    lightOf(flags, look, middle, by, beside, glow);
    to = to + 9 * head.poses;
    [ForceUnroll] for (uint j = 0; j < 3; ++j) to[j] = by[j], to[4 + j] = beside[j], to[8 + j] = glow[j];
    to[3] = saturate(look.base.w);
    const float3 most = max(by, 0.0) + max(beside, 0.0) + max(glow, 0.0);
    InterlockedMax(found()->brightest, asuint(min(max(most.x, max(most.y, most.z)), 65504.0)));
    ((uint*)to)[7] = index | ((flags & kFlagDisplay) != 0 ? kCrowdShown : 0), ((uint*)to)[11] = row;
    if (i >= fine) return;
    // How much of the picture its box takes, for the batches.
    for (uint c = 0; c < 4; ++c) {
        const float3 q = middle.corner + ((c & 1) != 0 ? middle.across : 0.0) + ((c & 2) != 0 ? middle.up : 0.0);
        if (q.z <= head.near) { lo = 0.0, hi = float2(head.size); break; }
        lo = min(lo, onto(q)), hi = max(hi, onto(q));
    }
    const float2 side = max(min(hi, float2(head.size)) - max(lo, 0.0), 0.0);
    InterlockedAdd(found()->area[i * kCrowdBins / fine], min(uint(side.x * side.y / 16), 0xFFFFFFFFu / fine));
}

[numthreads(1, 1, 1)]
void crowdArguments() {
    const CrowdHead head = *gPush.head;
    CrowdFound* f = found();
    const uint fine = f->fine, coarse = f->coarse;
    f->all = uint4(6 * fine, head.slices, 0, 0);
    f->low = uint4(6 * coarse, 1, 0, 0);
    // The nearest that have weight are drawn before all others where there are any. Where all of them together cover the picture
    // several times, those behind are drawn a part at a time, so that what is full by then costs nothing more.
    uint sum = 0;
    for (uint b = 0; b < kCrowdBins; ++b) sum += f->area[b];
    const bool parted = f->heavy != 0, several = float(sum) * 16 > head.dense * float(head.size.x) * float(head.size.y);
    uint begin = 0, bin = 0, so = 0;
    for (uint b = 0; b < kCrowdBatches; ++b) {
        uint end = fine;
        if (several && b + 1 < kCrowdBatches) {
            const uint until = sum >> (kCrowdBatches - 1 - b);  // an eighth, a fourth, a half of the area
            for (; bin < kCrowdBins && so < until; ++bin) so += f->area[bin];
            end = max(begin, (bin * fine + kCrowdBins - 1) / kCrowdBins);
        }
        const bool used = several || b == 0;
        f->first[b] = begin;
        f->behind[b] = uint4(used && parted ? 6 * (end - begin) : 0, head.slices, 0, 0);
        f->shut[b] = uint4(used && parted && several ? 3 : 0, 1, 0, 0);
        begin = used ? end : begin;
    }
    float last = 0.0;
    for (uint k = 0; k < kCrowdLevels; ++k) {
        const uint a = k * coarse / kCrowdLevels, z = (k + 1) * coarse / kCrowdLevels;
        const float from = a < z ? distanceOf(gPush.pairs[fine + a].key) : last;
        last = a < z ? distanceOf(gPush.pairs[fine + z - 1].key) : last;
        f->levels[k] = float2(from, last);
    }
}
