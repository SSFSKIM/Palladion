// Sums over a tree of cells, from its leaves up, in one order whatever device runs it: a leaf's items one after another, a cell's
// leaves, and then the pairs by levels, those whose cells share the most first. The includer says what a cell holds:
//   struct Sum                      what is summed up
//   Sum none()                      the sum of nothing
//   Sum itemOf(uint k, float times) of the k-th item in the order, which stands for so many
//   Sum join(Sum a, Sum b)
//   Sum* sumsOf()                   where they go, by number
//   static const uint kMostSummed   items of a leaf that are looked at: of more, evenly so many
#pragma once
#include "work.slang"

[shader("compute")]
[numthreads(64, 1, 1)]
void csLeafSums(uint3 id: SV_DispatchThreadID) {
    Work* w = g.work;
    if (id.x >= w->head->leaves) return;
    const Leaf l = w->leaves[id.x];
    const uint looked = min(l.count, kMostSummed);
    const float times = float(l.count) / float(looked);
    Sum all = none();
    for (uint k = 0; k < looked; ++k) all = join(all, itemOf(l.first + (looked == l.count ? k : uint(uint64_t(k) * l.count / looked)), times));
    sumsOf()[2 * w->room + id.x] = all;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csCellSums(uint3 id: SV_DispatchThreadID) {
    Work* w = g.work;
    if (id.x >= w->head->cells) return;
    const Cell c = w->cells[id.x];
    Sum all = none();
    for (uint k = 0; k < c.count; ++k) all = join(all, sumsOf()[2 * w->room + c.first + k]);
    sumsOf()[w->room + id.x] = all;
}

// A pair of a level may stand on pairs of the same one, up to kSharedSteps deep: it sums those itself.
bool besides(Work* w, uint number) { return number < w->room && uint(w->levels[number]) == g.pass_; }
Sum pairBelow(Work* w, uint number) { return join(sumsOf()[w->pairs[number].left], sumsOf()[w->pairs[number].right]); }
Sum pairOf(Work* w, uint number) {
    const uint l = w->pairs[number].left, r = w->pairs[number].right;
    Sum a, b;
    if (besides(w, l)) a = pairBelow(w, l); else a = sumsOf()[l];
    if (besides(w, r)) b = pairBelow(w, r); else b = sumsOf()[r];
    return join(a, b);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csPairSums(uint3 id: SV_DispatchThreadID) {
    Work* w = g.work;
    const uint first = w->levelStarts[g.pass_], end = g.pass_ + 1 < kLevels ? w->levelStarts[g.pass_ + 1] : w->head->pairs;
    if (first + id.x >= end) return;
    const uint number = w->levelOrder[first + id.x], l = w->pairs[number].left, r = w->pairs[number].right;
    Sum a, b;
    if (besides(w, l)) a = pairOf(w, l); else a = sumsOf()[l];
    if (besides(w, r)) b = pairOf(w, r); else b = sumsOf()[r];
    sumsOf()[number] = join(a, b);
}
