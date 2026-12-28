#pragma once
#include "../common/palladion/opacity_asks.slang"

// What such a node's kernels are given in place of its own values.
struct RayAsks {
    uint64_t values;     // the node's own
    OpacityAsks* lists;
    uint* words;         // how many are handed out, how many an earlier round wanted at most, how many there are, and one that nobody reads; a word for
                         // each asker, where its own begin or 0; and those
    uint phase;          // 1: it writes, 2: it reads
    uint keys, room;     // of askers; and of words, all told
    uint pad;
    uint instances[8];   // of each scene of what is translucent, how many come before its own as the lists count them; a node has one, or many_rays.slang's
};
static const uint kAsksWrite = 1u, kAsksRead = 2u, kNotAsked = ~0u;
static const uint kAsksHead = 4u, kAsksNobody = 3u;
static const uint kNoRoom = 1u << 31;  // in place of where words begin: there was no room for them; below it, by an asker's part, that its own were counted
