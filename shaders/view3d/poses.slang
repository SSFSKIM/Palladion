// Where the things that one view of a frame shows are at any other moment of the shutter (view3d::Poses, prepare.h). The view
// stands in the middle; every triangle of a thing moves as the thing does, so a place of the view needs its thing and its
// depth there, and nothing is drawn at another moment.
//
// Two ways to ask: where a place of the view is then (`goes`), and which place of the view is somewhere then (`comes`). The
// second asks for the depth *in the view*: with it the answer is two linear equations, whatever the thing's turn, and the view
// can be read there to see whether that is the depth it has. So nothing has to be guessed at the other moment, and a turn that
// ends as it began is no special case.
#pragma once

// What is added to (x, y, 1, depth), times w, of p = (x, y, depth, 1): x' = (x + dot(x, p)) / (1 + dot(w, p)), px of the view.
struct PoseRows { float4 x, y, w, depth; };

// What the stream of a view in the middle begins with (shutter_step::put_poses): then a word for each draw, its set; at
// `rows` bytes from here the poses, at `ends` the DrawEnds of those that change their shape.
struct Posed {
    uint rows, ends;
    float tolerance;  // px between ways that count as one
    uint draws;
    uint2 size;       // the view's, margin and all
    float range;      // draw_code.slang's
    uint target;      // of its textures the width and, 16 bits up, the height
};
// Of what bends, by the pixel and the layer of the view: from here to where it is when the shutter opens and when it closes, px,
// and its depths there, each over the one here. Six halves.
struct Ways { uint3 packed; };
// Where such a point is, from here: `from` at -1, when the shutter opens, 0 at 0 and `to` at 1, when it closes, along a parabola.
float2 onWay(float2 from, float2 to, float by) { return 0.5 * by * (to - from + by * (to + from)); }
uint* setsOf(Posed* p) { return (uint*)(p + 1); }
PoseRows* rowsOf(Posed* p) { return (PoseRows*)(uint64_t(p) + p->rows); }

// What a pixel shows, by how it moves: where its poses begin, and 24 bits up how many it has. Things that move as one have one.
// Without poses:
static const uint kNothing = 0u;          // the empty background
static const uint kAtRest = 1u << 24u;    // a surface that holds still before a camera that does
static const uint kBending = 255u << 24u;   // and which of those that change their shape: its points go each their own way (shape.slang)
uint posesIn(uint set) { return set >> 24u; }
bool bends(uint set) { return set >= kBending; }
// Whether its places go nearly straight and evenly from the shutter's opening to its close, so that the two ends tell. (A turn of
// nine degrees leaves 0.8 px at 1000 px from its axis.)
bool goesStraight(uint set) { return posesIn(set) <= 3u; }

// A thing's surface goes on from one of its samples to the next where their depths differ by less than one object's own would
// (things that hold still together before a moving camera are one, a cube and the ground that it stands on).
bool goesOn(float away, float other) { return abs(away - other) <= 0.02 * max(away, other); }  // distances, or one over them

// A pixel as a view keeps it for this: the raster's depth of its nearest surface as a float's bits, but for the last four, which
// say which of the pixel's four samples that surface's thing has; and the set.
uint2 keepShown(float depth, uint samples, uint set) { return uint2((asuint(depth) & ~15u) | samples, set); }
float shownDepth(uint2 kept) { return asfloat(kept.x & ~15u); }

PoseRows poseAt(PoseRows* rows, uint set, float t) {
    const uint n = posesIn(set);
    const float on = saturate(t) * float(n - 1u);
    const uint k = min(uint(on), n - 2u);
    const float f = on - float(k);
    const PoseRows a = rows[(set & 0xffffffu) + k], b = rows[(set & 0xffffffu) + k + 1u];
    PoseRows r;
    r.x = lerp(a.x, b.x, f);
    r.y = lerp(a.y, b.y, f);
    r.w = lerp(a.w, b.w, f);
    r.depth = lerp(a.depth, b.depth, f);
    return r;
}
// Then: the place, and the raster's depth there (nearer is more).
float3 goes(PoseRows r, float2 at, float depth) {
    const float4 p = float4(at, depth, 1.0);
    const float w = max(1.0 + dot(r.w, p), 1e-3);  // behind the camera there: far off
    return float3(at.x + dot(r.x, p), at.y + dot(r.y, p), depth + dot(r.depth, p)) / w;
}
static const float kNoPlace = -1e6;
// The place of the view that is at `there` then, if the view has its thing in the depth `depth` there.
float2 comes(PoseRows r, float2 there, float depth) {
    const float2 a = float2(1.0 + r.x.x - there.x * r.w.x, r.x.y - there.x * r.w.y);
    const float2 b = float2(r.y.x - there.y * r.w.x, 1.0 + r.y.y - there.y * r.w.y);
    const float w = 1.0 + r.w.z * depth + r.w.w;
    const float2 c = float2(there.x * w - r.x.z * depth - r.x.w, there.y * w - r.y.z * depth - r.y.w);
    const float det = a.x * b.y - a.y * b.x;
    if (abs(det) < 1e-6) return float2(kNoPlace);  // seen edge-on then
    const float2 at = float2(c.x * b.y - a.y * c.y, a.x * c.y - c.x * b.x) / det;
    return dot(r.w.xy, at) + w > 1e-3 ? at : float2(kNoPlace);
}
