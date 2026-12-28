// What a sum of light holds beside the light, by places of eight by eight pixels (cpp/render/traced/src/traced.cpp has the same).
// The includer has palladion/light_colour.slang.
#pragma once
static const uint kDispatches = 4u;      // that a node's samples are made in
static const uint kGroupsAcross = 256u;  // of each of them
// So many of a pixel's samples a thread follows. A place that gets more is that many pieces, each a group's: the last places to be good
// are few, and would leave most of a card with nothing to do. A piece is summed by itself and the pieces one after another, so
// which of the two ways a place goes changes no byte.
static const uint kPiece = 32u, kPieces = 64u;
// Where paths are followed in waves (traced.slang, ASKS): so many groups of samples a round, and the most rounds.
static const uint kRoundOf = 1u << 14, kRounds = 64u;
// What of a sample is looked at to say by how much a sum may be off: light, and what is shown beside it in display-linear light.
float brightness(float3 light, float3 shown) { return lightLuminance(light) + dot(shown, float3(0.2126, 0.7152, 0.0722)); }
// A sum over a pixel's samples, whose quarters take turns.
struct Quarters {
    float4 of[4];          // what is shown as written
};
// The same of light, with how many samples have met some. Where a quarter of a pixel holds a line of light thinner than itself, as a wire
// does that mirrors a lamp, what is seen is the look of each place, and their mean: the line is held to white before it is averaged with
// the dark beside it. So the samples on such places are summed apart as well, by their luminance: those whose first surface has more than
// kGlint of light that no chance is in, its own and what its lamps would bring with nothing in their way. By what a sample found it
// can't be told: light that is met by chance looks the same. Nor where a sample has come by a see-through thing: whether it met or passed
// that was chance too, and the look is of both together.
static const float kGlint = 1.0;
struct Lights {
    float4 of[4];
    float2 glints[4];      // the luminance of these samples, and how many there are
    float v[112];          // DIAGNOSTIC, never lands: what a fit wants to know (cpp/render/source/src/sums.cpp has the layout)
    uint id[4];
};
struct Patch {
    float off;             // by how many codes of 255 a pixel here may be off, the root of the mean square; 0: by none
    float round;           // and what it goes by: more, where a place beside it is off by more than twice as much
    uint samples;          // that each of its pixels has
};
struct State {
    float level;           // to how many codes the next node's samples bring the places that are further off
    float worst;           // of the places that are off at all, one in a thousand is by more than this
    float whole;           // and the root of the mean square over these
    float samples;         // that a pixel has, in the mean
    uint places;           // how many are off at all
    uint parts;            // nodes so far
    uint pad[2];
};
struct After { float worst, samples; };  // as they were after a node: these come after a State, one for each
// Places by how far off they are: so many bins to a doubling, from a 32nd of a code on.
static const uint kBins = 256u, kBinsEach = 16u;
uint binOf(float off) { return uint(clamp((log2(off) + 5.0) * float(kBinsEach), 0.0, float(kBins - 1u))); }
float binTop(uint bin) { return exp2(float(bin + 1u) / float(kBinsEach) - 5.0); }
struct More {              // samples for a place: all that it gets, or a piece of them
    uint place, first, count;
    uint piece;            // where they are summed, counted from 1; 0: in the sum itself
};
struct Pieces { uint first, count; };  // of a place, in a row; no count: it is in no pieces
// What a piece found of its 64 pixels: all the pieces' squares, then their light, then what is shown.
Lights* pieceLight(float2* pieces) { return (Lights*)(pieces + kPieces * 64u); }
Quarters* pieceShown(float2* pieces) { return (Quarters*)(pieceLight(pieces) + kPieces * 64u); }
struct Work {
    uint count;            // of More
    uint pieces;           // and of those that have a piece, how many were asked for
    uint samples[2];       // of all pixels, summed as below
    uint4 groups[kRounds];  // three words of each indirect dispatch
    uint off[kBins];       // how many places are so far off
};
