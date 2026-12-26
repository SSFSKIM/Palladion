// The last step of every order of a sample's see-through fragments: of those that touch (tier1_depth.slang) the later draw is in
// front. They come here by their depth, the nearest first; those that touch the nearest of a group make the group, however many
// each other of them touches, and are laid by their draws. Fragments of one draw keep their order by depth: a thin plate
// that is far away has its two faces nearer to each other than that.
//
// Before it: LAY(acc, f), which lays the next one under the others, and FOLLOWS(f), whether one is a part of the one that came before it
// (what is hidden of air, air.slang). tail_test.cpp compiles this text as C++ too.
#pragma once
static const uint kHeld = 4u;  // of more that touch, the front ones are laid as if they were all
struct Held {
    Frag all[4];
    uint draw[4];      // that each is laid by: a part's is that of what it is a part of
    float end;         // the depth that the group ends at
    uint count, last;  // how many; and the place of the one that came last
};
#ifndef HELD
#define HELD inout Held
#endif
#ifndef HELD_ACC
#define HELD_ACC inout Acc
#endif
#ifndef FOLLOWS
#define FOLLOWS(f) false
#endif

// What a fragment may touch, from its depths at a pixel's four samples (kSamplePos4).
float touchingAt(float z0, float z1, float z2, float z3) {
    const float a = z1 - z2, b = z3 - z0;
    return touching(z0, float2(1.2f * a + 0.4f * b, 1.2f * b - 0.4f * a));
}
void holdLast(HELD h, HELD_ACC acc) {
    for (uint k = 0u; k < h.count; ++k) LAY(acc, h.all[k]);
    h.count = 0u;
}
// The next one from the front, and how much further away what touches it may be.
void hold(HELD h, HELD_ACC acc, Frag f, float near) {
    const bool follows = h.count != 0u && FOLLOWS(f);
    if (h.count == 0u || (f.z < h.end && !follows)) {
        holdLast(h, acc);
        h.all[0] = f, h.draw[0] = f.id >> 16, h.end = f.z - near, h.count = 1u, h.last = 0u;
        return;
    }
    const uint draw = follows ? h.draw[h.last] : f.id >> 16;
    uint to = follows ? h.last + 1u : 0u;
    if (!follows)
        while (to < h.count && h.draw[to] >= draw) ++to;
    if (h.count == kHeld) {
        LAY(acc, h.all[0]);
        for (uint k = 1u; k < kHeld; ++k) h.all[k - 1u] = h.all[k], h.draw[k - 1u] = h.draw[k];
        to = to == 0u ? 0u : to - 1u, --h.count;
    }
    for (uint k = h.count; k > to; --k) h.all[k] = h.all[k - 1u], h.draw[k] = h.draw[k - 1u];
    h.all[to] = f, h.draw[to] = draw, h.last = to, ++h.count;
}
