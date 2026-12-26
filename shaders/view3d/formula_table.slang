// What the two kernels of engine.surfaces that ask formulas read of a frame (cpp/render/view3d/src/formula_hits.h), after
// shade.slang and surfaces.slang: a record for each of the view's surfaces given as a formula, in the order of the Meshes that
// Shaded has after the meshes' own; then, in words from the first record, their leaves and what their evaluator reads.
#pragma once
struct FormulaRange {
    float4 range;        // u and v at the first sample of its grid, and at the last
    uint across, down;   // samples
    uint asks;           // which of the frame's kernels answers for it; kKeepsCorners: none
    uint list;           // the list of tiles that this kernel goes through
    uint leaves, stride; // of the first moment, and words from one to the next
    uint moments, moment;  // how many there are; the view's
    uint aux;            // the constants, or the tape
    uint follows;        // whether something on it reads where its hits were moved to
    uint shares;         // of one that is cut by the picture: where its vertices' shares of the range are, in words from its
                         // vertices, and it has one "cell"; 0: a grid
    uint pad;
};
static const uint kKeepsCorners = 0xffffffffu;
static const uint kHitLists = 32u;      // at most: kernels past so many share one
static const uint kHitHead = 4u;        // words of a list's head: an indirect dispatch's three, and how many tiles it has
static const uint kHitAcross = 4096u;   // tiles in a row of groups: a device may take no more than 65,535 a side

struct FormulaTable {
    FormulaRange* all;
    uint first, count;   // of Chunk::mesh, those that are formulas
    // Null where that surface keeps its corners' normals, or is none.
    FormulaRange* of(Chunk c) {
        const uint k = c.mesh - first;
        if (k < count && all[k].asks != kKeepsCorners) return all + k;
        return nullptr;
    }
};
