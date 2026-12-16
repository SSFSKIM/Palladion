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

}  // namespace

std::string run(Mutation m) {
    const Scenario s = m == Mutation::InList ? inList : m == Mutation::EarlierList ? earlierList : nullptr;
    if (!s) return std::string("no witness here for the mutation ") + mutationName(m);
    constexpr int kRAW = int(sc::Violation::ReadAfterWrite);
    return judge(kVulkan, m, s, kRAW) + judge(kMetal, m, s, kRAW);
}

}  // namespace palladion::gpu::symwitness
