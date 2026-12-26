// Things summed up in cells (cpp/render/cells abi.h says what they are): the records of the tree.
#pragma once

struct Head {
    uint items, growth, leaves, cells, pairs, root, room, leafRoom;
};
struct Leaf {
    uint first, count;  // items in the order
    uint cell;
};
struct Cell {
    uint first, count;  // leaves, from 0
    uint body, name;
};
struct Pair {
    uint left, right;   // numbers
    uint first, last;   // cells
};

static const uint kBlock = 1024;     // items that one group takes
static const uint kGrowths = 8;      // sizes that are tried, each twice the one before
static const uint kSharedSteps = 3;  // bits of a key that one pass of sums upward takes
static const uint kLevels = 22;
static const uint kRuns = kGrowths + 4;  // words of a block in `runs`: how many leaves of each size begin there, where its own two begin, its items
static const uint64_t kNoKey = ~uint64_t(0);  // of an item that is left out: it comes after all others

uint upTo(uint many, uint of) { return (many + of - 1) / of; }
int sharedBits(uint64_t a, uint64_t b) {
    const uint64_t d = a ^ b;
    const uint high = uint(d >> 32), low = uint(d);
    return high != 0 ? 31 - int(firstbithigh(high)) : low != 0 ? 63 - int(firstbithigh(low)) : 64;
}
uint hash(uint a) { a ^= a >> 16; a *= 0x7feb352du; a ^= a >> 15; a *= 0x846ca68bu; a ^= a >> 16; return a; }
void setArgs(uint* args, uint which, uint groups) { args[4 * which] = groups, args[4 * which + 1] = 1, args[4 * which + 2] = 1, args[4 * which + 3] = 0; }
