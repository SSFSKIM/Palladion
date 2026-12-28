// What engine.strands works with for a frame, and what it puts out (cpp's strands.h): the bodies of strands as they stand while the shutter is open,
// the lamps, and the light that lies in each body's cells for this frame.
#pragma once
#include "body.slang"

struct StrandLamp {  // cpp/render/light's LampRecord
    float3 at; uint kind;    // of a sun the way to it
    float3 x; float size;    // of a rectangle, from its middle to its sides; of a ball x is the way that its cone goes, and y the cone's rim
    float3 y; uint flags;
    float3 light; float less;
};
static const uint STRAND_SUN = 1u, STRAND_RECTANGLE = 2u, STRAND_BALL = 5u;  // kind; 0 is a sun without a width
static const uint STRAND_TWO_SIDED = 1u, STRAND_CONE = 2u, STRAND_CASTS = 1u << 31u;  // flags
static const uint kStrandLamps = 8u, kStrandWays = kWays;
static const uint kProbes = 8u;  // along each side of a body's cube: places that say from where a sky reaches it
static const uint kOwnMoment = 1u << 4u;  // of the shutter's moments (rays::kMoments), the one that light is asked at

struct StrandsHead {             // of the frame
    uint bodies, lamps;
    uint width, height;
    float perspective; float tryKnee, tryBow, tryFloor;  // TRIAL
    StrandLamp lamp[kStrandLamps];
    float4 ways[kStrandWays];    // wayOf(k, kWays)
};
struct StrandsBody {
    float4 picture[3][3];        // from the rows' space to (x z, y z, z) px at the shutter's opening, middle and close; z: how far along the view
    float4 scene[3], own[3];     // from the rows' space to the scene, and back; at the middle
    float3 eye; float scale;     // in the rows' space: the eye, or the way towards it where lines of sight are parallel; and how long a unit of it is
    float3 overhead; float roughness;
    float3 horizon; float tilt;  // the sky's
    float3 ground; float specular;
    float3 sent; float opacity;  // what comes from all sides whatever stands there: a fill and what surfaces send on
    float4 sentAlong[3];         // and how much more of it from x, y and z
    float3 color; float width;   // the rows' numbers are times these
    BodyHead* head;
    uint* list;
    PointNear* near;
    Answer* answers;
    uint* look;
    float* places;
    [MayBeNull] float* looks;
    uint placeAt, widthAt, colorAt, encoded;
    uint strands, each, lamps, volumes;  // lamps: a bit for each that lights it; volumes: the first of its own in the light's picture
    uint first, firstGroup;      // of its strands among all bodies', and of their groups of 64
    float pixel;                 // px of the picture that a unit of the scene is at a distance of 1, or at any where lines of sight are parallel
    float drawn;                 // px: strands are drawn at least so wide, and so many fewer
    float spread, pad1;          // px: and what each covers is spread over so many at least
    DescriptorHandle<Texture2D<float4>> cells;
};
// What the passes find for a body.
struct StrandsWork {
    uint wanted, pad;                  // cells that something seen lies in or beside
    uint groups[3], pad1;              // of 64 of them
    uint seen[kGrid * kGrid * kGrid / 4u];     // of each cell, how much of the light that it sends comes to the eye, a byte: 1 at least where any does
    uint beside[kGrid * kGrid * kGrid / 32u];  // a bit for each
    uint open[2u * kProbes * kProbes * kProbes];  // from which of the ways the sky reaches there
    uint pad5[2];
    float3 from; float cell; float3 least; uint pad2; float3 most; uint pad3; float3 per; uint pad4;  // BodyHead's
};
// And beside it a list of the wanted cells, room for all of kListed: the cell as the body's list has it, and its place in that.
static const uint kListed = kGrid * kGrid * kGrid;
// A point that is drawn: its row in 22 bits, over them how far on from it to the next, in 512ths, and POINT_LAST where no piece goes on from it; and a half, how
// many of the strands of that width are drawn (strandsKept), and the body from bit 16 on.
struct PointOf { uint row, body; };
static const uint POINT_LAST = 1u << 31u, POINT_ON = 22u;
// ---- the product ----
struct StrandsDrawn {
    uint points, room;                  // how many there are, and how many have room
    float least, most;                  // one over the distance: of the farthest and the nearest
    uint pointGroups[3], pad0;          // of 64 points
    uint pieceGroups[3], pad1;          // of 128
};
struct StrandPoint {
    float2 opens, middle, shuts;        // px of the picture
    float near;                         // one over the distance along the view, in the middle
    uint goes;                          // two halves: near at the opening and at the close, over that, less 1
    uint wide;                          // two halves: px, and which share of that it covers; 0: nothing of it is seen
    uint2 light;                        // three halves; and how it lies over the strand's width (lay.slang), two bytes
    uint on;                            // 1: a piece goes from here to the next
};

// ---- light in the cells ----
// Volumes as `cells` has them, of one level. For each lamp two: the light that has come round (rgb), and what of the lamp's own comes from beyond kNear (a);
// and the mean of its ways, with the mean square of their part along the strands. Then four for what comes from all sides: what has come round, its ways, what
// comes by itself from beyond kNear, and its ways.
static const uint kVolumesDown = 16384u / kVolume.y;
uint2 lightTexel(uint3 cell, uint volume) { return texelOf(cell, volume % kVolumesDown) + uint2(volume / kVolumesDown * kVolume.x, 0u); }
struct LightAt {  // the two slices that a place lies between, for all volumes
    float2 a, b;
    float f;
};
LightAt lightAt(float3 at) {
    const float side = float(kGrid);
    at = clamp(at, 0.5, side - 0.5);
    const float z = at.z - 0.5, low = min(floor(z), side - 2.0);
    const uint k = uint(low);
    LightAt o;
    o.a = float2(texelOf(uint3(0u, 0u, k), 0u)) + at.xy, o.b = float2(texelOf(uint3(0u, 0u, k + 1u), 0u)) + at.xy, o.f = z - low;
    return o;
}
float4 lightIn(DescriptorHandle<Texture2D<float4>> t, DescriptorHandle<SamplerState> s, float2 perTexel, LightAt at, uint volume) {
    const float2 from = float2(uint2(volume / kVolumesDown * kVolume.x, volume % kVolumesDown * kVolume.y));
    return lerp(t.SampleLevel(s, (at.a + from) * perTexel, 0.0), t.SampleLevel(s, (at.b + from) * perTexel, 0.0), at.f);
}

float3 mapped(float4 rows[3], float3 p) { return float3(dot(rows[0].xyz, p) + rows[0].w, dot(rows[1].xyz, p) + rows[1].w, dot(rows[2].xyz, p) + rows[2].w); }
float3 turned3(float4 rows[3], float3 d) { return float3(dot(rows[0].xyz, d), dot(rows[1].xyz, d), dot(rows[2].xyz, d)); }
uint bitOf(uint3 cell) { return cell.x + kGrid * (cell.y + kGrid * cell.z); }
uint seenIn(StrandsWork* w, uint bit) { return w->seen[bit >> 2] >> 8u * (bit & 3u) & 255u; }
float seenAt(StrandsWork* w, float3 at) { return float(seenIn(w, bitOf(uint3(clamp(at, 0.0, float(kGrid) - 1.0))))) / 255.0; }  // in cells
float skyLuma(float3 c) { return dot(c, float3(0.2627, 0.6780, 0.0593)); }

// A strand that is `px` wide stands for itself where that is at least `least`; of the thinner ones only as many are drawn as are that wide together, the first
// of the rows, whose order is any. `at`: which part of all strands come before it. How much wider it is drawn, 0 where it is not: the last quarter come and go
// little by little, less of it as nearly all are drawn.
// `kept`, that much of the least width: strandsKept, times deepShare.
float strandsKept(float px, float least) { return min(px / max(least, 1e-6), 1.0); }
// Of what lies deep, so that little of its light comes to the eye, as many as `seen` says, and those wider: a small part of so little errs by nothing that shows.
float deepShare(StrandsHead* h, float seen) { return seen > 0.0 ? clamp(seen / h->tryKnee, h->tryFloor, 1.0) : 0.0; }
float strandWider(float at, float kept) {
    const float ramp = min(0.25, 1.0 / max(kept, 1e-6) - 1.0);
    const float share = ramp > 1e-4 ? saturate((kept - at) / (ramp * kept)) : at < kept ? 1.0 : 0.0;
    return share / (kept * (1.0 - 0.5 * ramp));
}
