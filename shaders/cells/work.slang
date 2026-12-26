// What the kernels that make the order, the tree and the sums are told (cpp/render/cells abi.h).
#pragma once
#include "cells.slang"

// A row of the pass's own holds this one (graph::PassTemplate::table).
struct Work {
    // The order.
    uint* items;          // how many keys there are
    uint* args;           // of dispatches that go by it, four words each: Args
    uint64_t* keys;       // as they came, and in turn with
    uint64_t* keysOther;  // these
    uint* order;
    uint* orderOther;
    uint* counts;         // 256 words a block, then a word a digit
    // The tree.
    Head* head;
    Leaf* leaves;
    Cell* cells;
    Pair* pairs;
    uint64_t* cellKeys;
    uint* runs;           // kRuns words a block
    // The pairs by how many bits their cells share, the most first: an order of its own.
    uint64_t* levels;     // by pair
    uint* levelOrder;
    uint* levelStarts;    // kLevels words
    // What a user of sums.slang brings: its items in their order, their sums, and what it makes of them.
    void* things;
    void* sums;
    void* packed;
    uint bits;            // three times this many say where in its body an item lies
    uint room, leafRoom;
    uint blocks;          // the most there can be
};
struct Push {
    Work* work;
    uint pass_;    // of the order: which eight bits, from 0; of the sums upward: which level
    uint swapped;  // the order lies in `keysOther` and `orderOther` before this pass
};
[[vk::push_constant]] ConstantBuffer<Push> g;

// Where in `args` each dispatch's are.
static const uint kArgsBlocks = 0, kArgsLeaves = 1, kArgsCells = 2, kArgsAll = 3, kArgsLevels = 4;  // all: pairs, cells and leaves
