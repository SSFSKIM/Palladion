// The last step of every order of a sample's see-through fragments: of those that touch (tier1_depth.slang) the later draw is in
// front. They come here by their depth, the nearest first; those that touch the nearest of a group make the group, however many
// each other of them touches, and are laid by their draws. Fragments of one draw keep their order by depth: a thin plate
// that is far away has its two faces nearer to each other than that.
//
// For each, and once more after the last: `leaves` says how many of those held come next, which the caller lays under the others, all in one
// place, since that is much of a kernel; then `hold` takes it. Before this, FOLLOWS(f): whether one is a part of the one that came before it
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
#ifndef FOLLOWS
#define FOLLOWS(f) false
#endif

// What a fragment may touch, from its depths at a pixel's four samples (kSamplePos4).
float touchingAt(float z0, float z1, float z2, float z3) {
    const float a = z1 - z2, b = z3 - z0;
    return touching(z0, float2(1.2f * a + 0.4f * b, 1.2f * b - 0.4f * a));
}
// How many of those held are laid before `f`: all of them, where it touches the nearest no more; one, where there is no room.
uint leaves(HELD h, Frag f) {
    return h.count != 0u && f.z < h.end && !FOLLOWS(f) ? h.count : h.count == kHeld ? 1u : 0u;
}
// Takes the next one from the front, when the first `gone` have left. `near`: how much further away what touches it may be.
void hold(HELD h, uint gone, Frag f, float near) {
    const bool follows = gone != h.count && FOLLOWS(f);
    if (gone == h.count) {
        h.all[0] = f, h.draw[0] = f.id >> 16, h.end = f.z - near, h.count = 1u, h.last = 0u;
        return;
    }
    const uint draw = follows ? h.draw[h.last] : f.id >> 16;
    if (gone != 0u) {
        for (uint k = 1u; k < kHeld; ++k) h.all[k - 1u] = h.all[k], h.draw[k - 1u] = h.draw[k];
        --h.count, h.last = h.last == 0u ? 0u : h.last - 1u;
    }
    uint to = follows ? min(h.last + 1u, h.count) : 0u;
    if (!follows)
        while (to < h.count && h.draw[to] >= draw) ++to;
    for (uint k = h.count; k > to; --k) h.all[k] = h.all[k - 1u], h.draw[k] = h.draw[k - 1u];
    h.all[to] = f, h.draw[to] = draw, h.last = to, ++h.count;
}
