// Issue #343 in the battery's fixed set (the plan's #343 item, ruling 3): on the L4's driver a copy read bytes from
// before a write the specification orders ahead of it. The form that read wrong: command buffer A ends [a copy or fill;
// a barrier; the writer], and B, next in the same submission, reads A's write with its barrier for that read after its
// first command; only on the first use of the buffers (cpp/gpu/tests/battery/vk_copy_order_test.cpp has the bare
// cases). Here the same shapes go through the layer, each on a device of its own, so that every buffer is new (the
// backend recycles freed memory by kind and size, and a recycled buffer is not a first use). What each checks is bytes
// against what the CPU knows they must be, or Derived against Oracle for the generator's graphs; none needs a
// particular driver to fail.
//
// The boundaries between command buffers a Vulkan submission holds (device_vk.cpp's header) each have a case: list to
// list (the minimal graph, the three graphs), a segment's end to the next segment's lists in one submission, and the
// head's upload batch to the first list.
#include "differential.h"

#include "../../src/derive.h"

#include <cstdio>
#include <cstring>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;

constexpr uint32_t kRuns = 4;       // a device each
constexpr uint32_t kWords = 256;    // the generator's byte slot: 16 x 16 words
constexpr uint64_t kBytes = kWords * 4;

// A word per run, so that a run that reads an earlier run's bytes (or a recycled buffer's) is wrong too.
uint32_t wordOf(uint32_t run) { return 0x34300000u + 0x01010101u * (run + 1); }

// How many words of `got` are not `want`, and the first one's index and value.
std::string wrongWords(const std::vector<uint8_t>& got, uint32_t want) {
    const auto w = words(got);
    uint32_t wrong = 0, first = 0, firstValue = 0;
    for (uint32_t i = 0; i < w.size(); ++i)
        if (w[i] != want) {
            if (!wrong) first = i, firstValue = w[i];
            ++wrong;
        }
    if (!wrong && w.size() == kWords) return {};
    char s[160];
    std::snprintf(s, sizeof s, "%u of %zu words wrong (word %u is %08x, want %08x)", wrong, w.size(), first, firstValue,
                  want);
    return s;
}

// A read checked: false when right, else a test failure naming it.
bool readWrong(const std::vector<uint8_t>& got, uint32_t want, const std::string& what) {
    const std::string w = wrongWords(got, want);
    if (w.empty()) return false;
    ADD_FAILURE() << what << ": " << w;
    return true;
}

// Fills and copies: a fill writes the run's word over the whole slot, a copy the whole slot.
RecordFn copiesAndFills(const PassGraph& g, uint32_t word) {
    return [&g, word](List& l, uint32_t p, Frame&) {
        if (g.passes[p].kind == PassKind::Fill) return l.fill(p, 0, kBytes, word);
        return l.copy(p, 0, 0, kBytes);
    };
}

// Registered expectations, as the bare cases print them (vk_copy_order_test.cpp): each case ends with one line of the
// table, its runs read wrong, and the verdict registered for it on the L4's driver (the executor "vulkan") for the
// lowering without the fix and with it; on every other executor every case is expected right. Which lowering this
// build has is read from the lowering itself: whether the minimal graph's second list records its barrier with a
// source naming more than the transfer stage (issue #343's rule, derive.cpp's computeSrc).
bool fixInLowering() {
    Builder b;
    const uint32_t S0 = b.scratch(kBytes), S1 = b.scratch(kBytes), R2 = b.readback(kBytes), R3 = b.readback(kBytes);
    b.fill(S0), b.copy(S0, S1), b.copy(S0, R2), b.copy(S1, R3);
    b.lists({2});
    const PassGraph g = b.build();
    const auto d = detail::derive(g, detail::Api::Vulkan);
    std::vector<detail::Command> cmds;
    detail::lowerList(cmds, g, *d, 1, SyncMode::Derived, Mutation::None, std::vector<detail::Seed>(g.slots.size()));
    for (const detail::Command& c : cmds)
        if (c.kind == detail::Command::Barrier) return c.barrier.dep.srcStages != kStageCopy;
    return false;
}

void tableLine(const std::string& name, uint32_t wrong, uint32_t runs, bool wrongWithoutTheFixOnTheL4) {
    const bool l4 = testkit::executor() == "vulkan", fixed = fixInLowering();
    const bool expectWrong = l4 && !fixed && wrongWithoutTheFixOnTheL4;
    std::printf("[copy-order-343] %s: %-44s %s %u/%u, expected %s (%s, %s): %s\n", testkit::executor().c_str(),
                name.c_str(), wrong ? "wrong" : "right", wrong, runs, expectWrong ? "wrong" : "right",
                fixed ? "the lowering with the fix" : "the lowering without the fix",
                l4 ? "registered for the L4" : "right on every executor but the L4", (wrong != 0) == expectWrong ? "match" : "MISS");
}

// The minimal graph, as #343's first seed lowers on Vulkan (one segment, one submission):
//   list 0: fill S0; copy S0 -> S1                 A = [fill; barrier; copy]          (the writer last)
//   list 1: copy S0 -> R2; copy S1 -> R3           B = [copy; barrier; copy]          (the barrier after B's first)
TEST(CopyOrder343, MinimalGraphOnNewMemory) {
    {  // compares bytes a fill or copy writes with the CPU's
        PLD_GPU_OPEN(probe, testkit::options());
        PLD_GPU_COMPARES_KERNEL_BYTES(*probe);
    }
    Builder b;
    const uint32_t S0 = b.scratch(kBytes), S1 = b.scratch(kBytes), R2 = b.readback(kBytes), R3 = b.readback(kBytes);
    b.fill(S0);
    b.copy(S0, S1);
    b.copy(S0, R2);
    b.copy(S1, R3);
    b.lists({2});
    const PassGraph g = b.build();
    uint32_t wrongRuns = 0;
    for (uint32_t run = 0; run < kRuns; ++run) {
        PLD_GPU_OPEN(d, testkit::options());
        const uint32_t word = wordOf(run);
        bool bad = false;
        const Captures out = runGraph(*d, g, copiesAndFills(g, word), {R2, R3});
        ASSERT_EQ(out.size(), 2u) << "run " << run;
        bad |= readWrong(out[0], word, "run " + std::to_string(run) + ", R2 (S0 read in list 1, needing no barrier)");
        bad |= readWrong(out[1], word, "run " + std::to_string(run) + ", R3 (S1, written last in list 0, read in list 1)");
        wrongRuns += bad;
        EXPECT_TRUE(testkit::noErrors(*d));
    }
    tableLine("the minimal graph", wrongRuns, kRuns, true);
}

// The same across a segment's end: two segments of one graph submitted together, so that the first segment's end (its
// Readback slot's host barrier) lies between A and B in one submission.
//   segment 0, list 0: fill S0; copy S0 -> R1; copy S0 -> S1     A = [fill; barrier; copy; copy]   then its end
//   segment 1, list 1: copy S0 -> R2; copy S1 -> R3              B = [copy; barrier; copy]
TEST(CopyOrder343, AcrossASegmentsEndOnNewMemory) {
    {  // compares bytes a fill or copy writes with the CPU's
        PLD_GPU_OPEN(probe, testkit::options());
        PLD_GPU_COMPARES_KERNEL_BYTES(*probe);
    }
    Builder b;
    const uint32_t S0 = b.scratch(kBytes), S1 = b.scratch(kBytes), R1 = b.readback(kBytes), R2 = b.readback(kBytes),
                   R3 = b.readback(kBytes);
    b.fill(S0);
    b.copy(S0, R1);
    b.copy(S0, S1);
    b.copy(S0, R2);
    b.copy(S1, R3);
    b.lists({3}).segments({1});
    const PassGraph g = b.build();
    ASSERT_EQ(g.segments.size(), 2u);
    uint32_t wrongRuns = 0;
    for (uint32_t run = 0; run < kRuns; ++run) {
        PLD_GPU_OPEN(d, testkit::options());
        const uint32_t word = wordOf(run);
        bool bad = false;
        auto f = testkit::admit(*d, g);
        ASSERT_TRUE(f);
        auto r = d->record(f, g);
        ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        auto captured = Captured::on(r, {R1, R2, R3});
        const RecordFn record = copiesAndFills(g, word);
        for (uint32_t l = 0; l < g.lists.size(); ++l) {
            List* list = r->list(l);
            for (uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount; ++p)
                ASSERT_TRUE(record(*list, p, *f)) << r->refusal();
            ASSERT_TRUE(list->end()) << r->refusal();
        }
        const SegmentRef refs[2] = {{r, 0}, {r, 1}};
        const Serial serial = d->submit(refs);
        ASSERT_NE(serial, 0u) << r->refusal();
        d->wait(serial);
        const Captures out = captured->get();
        f->release();
        ASSERT_EQ(out.size(), 3u);
        bad |= readWrong(out[0], word, "run " + std::to_string(run) + ", R1");
        bad |= readWrong(out[1], word, "run " + std::to_string(run) + ", R2");
        bad |= readWrong(out[2], word, "run " + std::to_string(run) + ", R3 (S1, written last before the end)");
        wrongRuns += bad;
        EXPECT_TRUE(testkit::noErrors(*d));
    }
    tableLine("across a segment's end, one submission", wrongRuns, kRuns, false);
}

// The head: a staged upload into a new resident range, read in the same submission by the first list. A resident range
// is read only by address (no slot names it, so no copy can read it), so its reader is a kernel; two forms of the
// first list:
//   kernel first: list 0 = [kernel U -> R2]                                the upload's reader as the list's first command
//   B's form:     list 0 = [fill F; copy F -> R1; kernel U -> R2]          [fill; barrier; copy; kernel]: a command
//                                                                          needing no barrier, then an in-list barrier
// The head is [upload copy; the upload barrier] in both.
void uploadReadByTheFirstList(bool kernelFirst) {
    {  // compares bytes a fill or copy writes with the CPU's
        PLD_GPU_OPEN(probe, testkit::options());
        PLD_GPU_COMPARES_KERNEL_BYTES(*probe);
    }
    Builder b;
    uint32_t F = ~0u, R1 = ~0u;
    if (!kernelFirst) F = b.scratch(kBytes), R1 = b.readback(kBytes);
    const uint32_t R2 = b.readback(kBytes);
    if (!kernelFirst) b.fill(F), b.copy(F, R1);
    b.compute({{R2, W, kStageCompute}});
    const PassGraph g = b.build();
    std::vector<uint32_t> captures;
    if (!kernelFirst) captures.push_back(R1);
    captures.push_back(R2);
    uint32_t wrongRuns = 0;
    for (uint32_t run = 0; run < kRuns; ++run) {
        PLD_GPU_OPEN(d, testkit::options());
        Kernels k(*d);
        auto scaleAdd = k.compute(shaders::basics(), "csScaleAdd");
        ASSERT_TRUE(scaleAdd);
        const uint32_t word = wordOf(run), uploaded = ~word;
        bool bad = false;
        auto range = d->allocate(d->residentBudget(), kBytes, "copy-order-343 upload");
        ASSERT_EQ(range->state(), RangeState::Allocated) << range->refusal();
        {
            auto st = d->stage(range);
            ASSERT_EQ(st->bytes().size(), kBytes);
            for (uint32_t i = 0; i < kWords; ++i) std::memcpy(st->bytes().data() + i * 4, &uploaded, 4);
            ASSERT_TRUE(st->commit());
        }
        auto f = testkit::admit(*d, g);
        ASSERT_TRUE(f);
        auto r = d->record(f, g);
        ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        auto captured = Captured::on(r, captures);
        const Pin pin = r->pin(range);
        ASSERT_TRUE(pin.ok());
        List* l = r->list(0);
        const RecordFn record = copiesAndFills(g, word);
        for (uint32_t p = 0; p < g.passes.size(); ++p) {
            if (g.passes[p].kind != PassKind::Compute) {
                ASSERT_TRUE(record(*l, p, *f)) << r->refusal();
                continue;
            }
            PassEncoder* e = l->compute(p);
            ASSERT_TRUE(e) << r->refusal();
            WritePush w;
            w.dst = e->address(0), w.src = pin.address, w.n = kWords, w.scale = 1, w.salt = 0;
            e->dispatch(scaleAdd.get(), &w, sizeof w, (kWords + 63) / 64);
            e->end();
        }
        ASSERT_TRUE(l->end()) << r->refusal();
        const SegmentRef ref{r, 0};
        const Serial serial = d->submit({&ref, 1});
        ASSERT_NE(serial, 0u) << r->refusal();
        d->wait(serial);
        const Captures out = captured->get();
        f->release();
        ASSERT_EQ(out.size(), captures.size()) << "run " << run;
        if (!kernelFirst) bad |= readWrong(out[0], word, "run " + std::to_string(run) + ", R1");
        bad |= readWrong(out.back(), uploaded, "run " + std::to_string(run) + ", R2 (the upload, read by the first list)");
        wrongRuns += bad;
        EXPECT_TRUE(testkit::noErrors(*d));
        range->retire();
    }
    tableLine(kernelFirst ? "an upload read by the first list's first command" : "an upload read after an in-list barrier",
              wrongRuns, kRuns, false);
}

TEST(CopyOrder343, AnUploadReadByTheFirstListsFirstCommandOnNewMemory) { uploadReadByTheFirstList(true); }
TEST(CopyOrder343, AnUploadReadAfterAnInListBarrierOnNewMemory) { uploadReadByTheFirstList(false); }

// The 570 driver's shape (graph 27/0 of the fresh window; the bare row VkCopyOrder.IWOneCopyBetween is its minimal
// form): in one list, an image-to-buffer copy into X, then a buffer-to-buffer copy that needs no barrier, then the
// barrier, then a copy out of X. On 570.211.01 the copy out of X read X's earlier bytes when that barrier's source named
// only the transfer stage. T is written in list 0 (bytes to a texture); X is new memory, filled with a sentinel first,
// as the bare row's target is. The copy between reads a stream slot (written by the host before the submission, so no
// barrier orders it), as the bare row's copy between reads a buffer its leading barrier already ordered.
//   list 0: fill B0; copy B0 -> T
//   list 1: fill X (sentinel); copy T -> X; copy S -> R1; copy X -> R2
//           as lowered: [fill; barrier; copy T -> X; copy S -> R1; barrier; copy X -> R2]
TEST(CopyOrder343, AnImageCopyThenAnUnbarrieredCopyThenTheBarrierOnNewMemory) {
    constexpr uint32_t kSide = 16;  // kSide * kSide words: kBytes
    Builder b;
    const uint32_t B0 = b.scratch(kBytes), S = b.stream(kBytes), X = b.scratch(kBytes), R1 = b.readback(kBytes),
                   R2 = b.readback(kBytes);
    const uint32_t T = b.texture(kTexCopySrc | kTexCopyDst, Format::R32Uint, kSide, kSide);
    b.fill(B0);       // 0
    b.copy(B0, T);    // 1
    b.fill(X);        // 2
    b.copy(T, X);     // 3: the image-to-buffer copy into X
    b.copy(S, R1);    // 4: needs no barrier
    b.copy(X, R2);    // 5: behind the barrier the rule widens
    b.lists({2});
    const PassGraph g = b.build();
    {  // The shape as the Vulkan lowering records it (the bare row's): the image-to-buffer copy into X (3), the next
       // command the unbarriered copy (4), then the barrier before the copy out of X (5). Each barrier of the list had
       // a derived source of the transfer stage alone, which the rule widens with the compute stage and shader writes.
        const auto dv = detail::derive(g, detail::Api::Vulkan);
        std::vector<detail::Command> cmds;
        detail::lowerList(cmds, g, *dv, 1, SyncMode::Derived, Mutation::None, std::vector<detail::Seed>(g.slots.size()));
        std::string shape;
        for (const detail::Command& c : cmds)
            shape += c.kind == detail::Command::Barrier ? "B" : c.kind == detail::Command::Pass ? std::to_string(c.pass) : "?";
        ASSERT_EQ(shape, "2B34B5") << "list 1 is not the 570 shape as lowered";
        for (const detail::Command& c : cmds) {
            if (c.kind != detail::Command::Barrier) continue;
            EXPECT_TRUE(c.barrier.widened) << "a barrier of the shape whose derived source was not the transfer stage alone";
            EXPECT_EQ(c.barrier.dep.srcStages, kStageCopy | kStageCompute);
            EXPECT_EQ(c.barrier.dep.srcAccess, detail::kAccCopyWrite | detail::kAccShaderWrite);
        }
        if (::testing::Test::HasFailure()) return;
    }
    {  // compares bytes a fill or copy writes with the CPU's
        PLD_GPU_OPEN(probe, testkit::options());
        PLD_GPU_COMPARES_KERNEL_BYTES(*probe);
    }
    uint32_t wrongRuns = 0;
    for (uint32_t run = 0; run < kRuns; ++run) {
        PLD_GPU_OPEN(d, testkit::options());
        const uint32_t word = wordOf(run), streamed = ~word, sentinel = 0x5E5E0000u + run;
        const Captures out = runGraph(
            *d, g,
            [&](List& l, uint32_t p, Frame&) {
                switch (p) {
                    case 0: return l.fill(p, 0, kBytes, word);
                    case 2: return l.fill(p, 0, kBytes, sentinel);
                    case 1: case 3: return l.copy(p, 0, 0, 0);  // texture copies: the whole level
                    default: return l.copy(p, 0, 0, kBytes);
                }
            },
            {R1, R2}, {},
            [&](Frame& f) {
                auto s = f.stream(g.slots[S].key, kBytes).bytes;
                for (uint32_t i = 0; i < kWords; ++i) std::memcpy(s.data() + i * 4, &streamed, 4);
            });
        ASSERT_EQ(out.size(), 2u) << "run " << run;
        bool bad = readWrong(out[0], streamed, "run " + std::to_string(run) + ", R1 (the stream, the copy between)");
        bad |= readWrong(out[1], word, "run " + std::to_string(run) + ", R2 (X, copied from the image, read after the "
                                       "barrier; the sentinel is X's fill)");
        wrongRuns += bad;
        EXPECT_TRUE(testkit::noErrors(*d));
    }
    // Registered right on the L4 (615.71.10) without the fix (the bare row's verdict there); wrong on 570.211.01.
    tableLine("an image copy, an unbarriered copy, the barrier", wrongRuns, kRuns, false);
}

// The three graphs of the generator that read wrong on the L4 (seeds 670, 796 and 975 of gpu-fuzz, found in the
// warmed run at the capture named), each alone, first on a device of its own, Derived against Oracle. Found by its
// capture's index in the seed's graphs as the differential runs them (seedGraphs, under the battery's options), so the
// case names the graph the record names.
TEST(CopyOrder343, TheThreeGraphsOnNewMemory) {
    std::string why;
    auto probe = testkit::open(testkit::options(), &why);
    testkit::Drained drained(probe);
    if (!probe) {
        if (testkit::required()) FAIL() << "no device: " << why;
        GTEST_SKIP() << "no device: " << why;
    }
    GenOptions go;
    go.vertexWrites = vertexStores(*probe);
    go.oneList = !testkit::exclusion(*probe, "leadingBarrier").empty();
    probe.reset();
    const struct {
        uint32_t seed, capture;
    } found[] = {{670, 1}, {796, 17}, {975, 15}};
    for (const auto& [seed, capture] : found) {
        uint32_t dropped = 0;
        std::vector<GenGraph> graphs = seedGraphs(seed, go, dropped);
        uint32_t at = 0, graph = ~0u;
        for (uint32_t gi = 0; gi < graphs.size() && graph == ~0u; ++gi) {
            if (capture < at + graphs[gi].captures.size()) graph = gi;
            at += uint32_t(graphs[gi].captures.size());
        }
        ASSERT_NE(graph, ~0u) << "seed " << seed << " has no capture " << capture;
        std::printf("[gpu-battery] %s: #343's seed %u, capture %u: graph %u (%zu passes, %zu lists)\n",
                    testkit::executor().c_str(), seed, capture, graph, graphs[graph].g.passes.size(),
                    graphs[graph].g.lists.size());
        std::vector<GenGraph> alone;
        alone.push_back(std::move(graphs[graph]));
        PackOptions po;
        po.packSeed = seed;
        const testkit::Case c = [&](Device& d) {
            Captures flat;
            for (const auto& gc : runPacks(d, alone, po)) flat.insert(flat.end(), gc.begin(), gc.end());
            return flat;
        };
        constexpr uint32_t kGraphRuns = 2;
        uint32_t wrongRuns = 0;
        for (uint32_t run = 0; run < kGraphRuns; ++run) {
            const auto same = testkit::derivedEqualsOracle(c);
            if (!same) ++wrongRuns, ADD_FAILURE() << "seed " << seed << ", graph " << graph << ", run " << run << ": " << same.message();
        }
        tableLine("seed " + std::to_string(seed) + "'s graph " + std::to_string(graph), wrongRuns, kGraphRuns, true);
    }
}

}  // namespace
}  // namespace palladion::gpu::battery
