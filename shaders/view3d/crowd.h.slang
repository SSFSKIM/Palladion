// Many copies of flat pictures (cpp's crowd.h, which has the same records): what their passes hand each other.
//
// The product of engine.crowd.list begins with a CrowdHead, a CrowdFound and a CrowdWear for each draw.
//
// Places are in the camera's space: right, down and ahead of it, in the scene's units, at so many poses of the shutter,
// evenly from its opening to its close. A slice of the shutter lies between two of them.
#pragma once
#include "surface_image.slang"
static const uint kCrowdPoses = 5;     // the most: four slices
static const uint kCrowdBatches = 4;   // behind what is nearest and has weight
static const uint kCrowdLevels = 16;   // depths of the coarse layer
static const uint kCrowdBins = 256;    // of the copies' areas, in their order
static const uint kCrowdLook = 12;     // words of a copy after its poses: what the picture's colours are times, how much of the picture shows; what comes
                                       // to them wherever it shows, its draw and kCrowdShown; what its other picture is times, and its row
static const uint kCrowdShown = 0x80000000u;  // it is shown light

struct CrowdHead {
    uint draws, rows, slices, poses;   // rows: the room for copies, 64 a unit; poses: slices + 1, or 1 where nothing moves
    uint2 size, beside;                // of the picture; how many slices lie beside one another in the targets, and below
    float focal, near;                 // px: x / z times it, from `middle`
    float2 middle;
    float2 depth;                      // of what hides: x + y / z is the raster's depth at a distance
    uint2 margin;                      // where the frame begins in the picture that has it where nothing moves
    uint coarse, units;                // px a side of a texel of the coarse layer; 0: no copy goes there
    uint2 low, lowBeside;              // that layer's size, and its levels beside one another
    float dense;                       // so many screens they cover before they are drawn in parts
    uint holds;                        // kHolds...
    float own, ownShown;               // the opacity of those of light, about, and of those that are shown as they are
    uint pad, pad2;
    float4 scene[3];                   // the camera's space in the middle of the shutter to the scene's (StepUniforms)
    DescriptorHandle<SamplerState> between, unused;
};
static const uint kHoldsLight = 1u, kHoldsShown = 2u, kHoldsSecond = 4u;  // copies of either kind of light; a second slab
struct CrowdDraw {
    uint* which;                       // which child each row shows (rows.h), at the first step
    float* matrices;                   // where each stands
    float* values;                     // what each has of its look
    uint whichStride, matrixStride;    // words from a step to the next
    uint rows, child, rowSteps;
    uint firstUnit, units, firstPose;
    uint own[4];                       // copies.slang's
    uint2 pad;
    float4 base, emission, params;     // the look's
};
struct CrowdWear {                     // what the copies of a draw show
    float4 u, v;                       // the picture's place of a place on the copy: x, y times its shares of the two sides, and z; w: its size in texels
    float4 u2, v2;                     // of the picture that it gives off
    float most, soft;                  // of the picture that says how much shows: the largest, and the texels under which it has nothing finer
    uint flags;                        // the look's, and kCrowd...
    uint pad;
    DescriptorHandle<Texture2D<float4>> picture, glow;
    DescriptorHandle<SamplerState> read, readGlow;
};
static const uint kCrowdPicture = 1u << 28, kCrowdGlow = 1u << 29, kCrowdSame = 1u << 30, kCrowdOneSided = 1u << 31;  // it has one, another for what it gives off, the same
struct CrowdPose {                     // of a draw at a pose
    float4 over[3];                    // from the space that rows' matrices lead to, to the camera's
    float4 corner, across, up;         // the copy's in the space before them
};
struct CrowdFound {                    // after the head
    uint4 all;                         // indirect draws: of every sharp copy,
    uint4 behind[kCrowdBatches];       // of a batch of them,
    uint4 shut[kCrowdBatches];         // of what closes full pixels before it,
    uint4 low;                         // and of every one of the coarse layer
    uint fine, coarse, heavy;          // how many there are, and of the first those with weight
    uint brightest;                    // a float: the largest of what any of them shows
    uint first[kCrowdBatches];         // where a batch begins
    float2 levels[kCrowdLevels];       // the nearest and the farthest distance of a level's copies; of an empty one the last's
    uint area[kCrowdBins];
};
struct CrowdPair { uint key, row; };   // a key: 0 for a copy drawn sharp, 1 in the coarse layer, 3 for none, over the distance's bits
static const uint kCrowdNone = 0xFFFFFFFFu;
CrowdFound* crowdFound(CrowdHead* head) { return (CrowdFound*)(head + 1); }
CrowdWear* crowdWears(CrowdHead* head) { return (CrowdWear*)(crowdFound(head) + 1); }
float distanceOf(uint key) { return asfloat((key & 0x3FFFFFFFu) << 1); }
// What hides copies, of each 8 x 8 pixels of the frame the least and the most depth, for a slice after another.
uint2 crowdSquares(CrowdHead* head) { return (head->size + 7u) / 8u; }
uint crowdSquare(CrowdHead* head, uint2 square, uint slice) { const uint2 n = crowdSquares(head); return (slice * n.y + square.y) * n.x + square.x; }
uint crowdStride(uint poses) { return 9 * poses + kCrowdLook; }

float3 float3At(float* at) { return float3(at[0], at[1], at[2]); }
struct Leaf { float3 corner, across, up; };
Leaf leafAt(float* copies, uint poses, uint i, uint pose) {
    float* at = copies + i * crowdStride(poses) + 9 * pose;
    Leaf l;
    l.corner = float3At(at), l.across = float3At(at + 3), l.up = float3At(at + 6);
    return l;
}
