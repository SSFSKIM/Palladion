#include "symcheck_witness.h"

#include <algorithm>

namespace palladion::gpu::symwitness {

using namespace symharness;

std::string judge(const Config& c, Mutation m, Scenario scenario, int kind) {
    std::string why;
    {
        Harness h(c, 1, true);
        scenario(h);
        const sc::Program p = h.program();
        const auto v = sc::check(p);
        if (!v.empty()) why += std::string(nameOf(c)) + " unmutated has findings:\n" + firstFindings(c, 0, p, v);
    }
    Config mc = c;
    mc.mutation = m;
    Harness h(mc, 1, true);
    scenario(h);
    const sc::Program p = h.program();
    const auto v = sc::check(p);
    const bool found =
        std::any_of(v.begin(), v.end(), [&](const sc::Violation& x) { return kind < 0 || int(x.kind) == kind; });
    if (!found) why += std::string(nameOf(c)) + " under " + mutationName(m) + " has no finding:\n" + sc::describe(p);
    return why;
}

namespace {

// The passes of one list: a write, then its reader.
void inList(Harness& h) {
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, W, kStageCompute}});
    b.compute({{s, R, kStageCompute}});
    auto f = h.admit();
    auto r = h.record(f, b.build());
    h.submit({{r, 0}});
    h.completeAll();
}
// A reader in a later list of the same segment, and one in a later segment submitted on its own.
void earlierList(Harness& h) {
    Builder b;
    const uint32_t s = b.scratch(), t = b.scratch();
    b.compute({{s, W, kStageCompute}, {t, W, kStageCompute}});
    b.render({{s, R, kStageVertex}});
    b.compute({{t, R, kStageCompute}});
    auto f = h.admit();
    auto r = h.record(f, b.lists({1, 2}).segments({2}).build());
    h.submit({{r, 0}});
    h.submit({{r, 1}});
    h.completeAll();
}

// Two frames in flight whose recordings use the same bytes and the same image of the queue's memory (gpu.h): the second's
// writes meet the first's reads and writes.
void queueMemory(Harness& h) {
    std::vector<std::shared_ptr<Recording>> keep;
    for (int i = 0; i < 2; ++i) {
        Builder b;
        const uint32_t s = b.scratch(), x = b.texture(kTexStorage | kTexSampled, Format::RGBA8Unorm, 8, 8);
        b.compute({{s, W, kStageCompute}});
        b.compute({{s, R, kStageCompute}, {x, W, kStageCompute}});
        b.render({{x, R, kStageFragment}});
        auto f = h.admit();
        keep.push_back(h.record(f, b.build()));
        f->release();
    }
    for (const auto& r : keep) h.submit({{r, 0}});
    h.completeAll();
}

// Slots of one graph in the same bytes, one after another (gpu.h, "Slots that share memory"): the second is written at a stage
// that waits for nothing the first was read at. A barrier stands between them, so they share.
void sharedMemory(Harness& h) {
    Builder b;
    const uint32_t s = b.scratch(1024), other = b.scratch(), t = b.scratch(1024);
    b.compute({{s, W, kStageCompute}, {other, W, kStageCompute}});
    b.render({{s, R, kStageFragment}});
    b.compute({{other, R, kStageCompute}});
    b.compute({{other, RW, kStageCompute}});
    b.fill(t);
    b.compute({{t, R, kStageCompute}});
    auto f = h.admit();
    auto r = h.record(f, b.build());
    h.submit({{r, 0}});
    h.completeAll();
}

}  // namespace

std::string run(Mutation m) {
    if (m == Mutation::SharedMemory) {
        Config v = kVulkan, a = kMetal;
        v.share = a.share = true;
        return judge(v, m, sharedMemory) + judge(a, m, sharedMemory);
    }
    if (m == Mutation::QueueMemory) {
        Config v = kVulkan, a = kMetal;
        v.queue = a.queue = true;
        return judge(v, m, queueMemory) + judge(a, m, queueMemory);
    }
    const Scenario s = m == Mutation::InList ? inList : m == Mutation::EarlierList ? earlierList : nullptr;
    if (!s) return std::string("no witness here for the mutation ") + mutationName(m);
    constexpr int kRAW = int(sc::Violation::ReadAfterWrite);
    return judge(kVulkan, m, s, kRAW) + judge(kMetal, m, s, kRAW);
}

}  // namespace palladion::gpu::symwitness
