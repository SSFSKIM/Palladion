// Native indexed draws (gpu.h, PassEncoder::drawIndexed) against vertex pull, the form the 3D view draws by today: the
// same mesh, packed as the view packs one (six floats a vertex, then uint32 indices at a byte offset into the same
// ResidentUsage::Index range), drawn both ways into targets of their own, must give the same words. And the index fetch
// is ordered after the range's upload when the upload rides the same submission and the fetch is its first command.
// On a device that runs no kernels (the trace executors) the flows run and nothing drawn is compared.
#include "battery.h"

#include <algorithm>
#include <cstdio>
#include <set>
#include <utility>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;

struct IndexedPush {
    uint64_t vertices = 0, indices = 0;
    uint32_t vertexCount = 0, pull = 0;  // pull 1: vertex pull; 0: native
};
static_assert(sizeof(IndexedPush) == push::indexed::gIndexed::size &&
              alignof(IndexedPush) == push::indexed::gIndexed::alignment);
static_assert(offsetof(IndexedPush, pull) == push::indexed::gIndexed::offset::pull);

constexpr uint32_t kSize = 64;  // the targets' width and height

struct Mesh {
    std::vector<float> vertices;  // position xyz, normal xyz
    std::vector<uint32_t> indices;
    uint64_t indexOffset() const { return vertices.size() * sizeof(float); }
    uint64_t bytes() const { return indexOffset() + indices.size() * sizeof(uint32_t); }
    uint32_t vertexCount() const { return uint32_t(vertices.size() / 6); }
};

// A smooth surface: an n x n grid of vertices over most of the target, each corner shared by up to six triangles.
Mesh smoothGrid(uint32_t n) {
    Mesh m;
    for (uint32_t j = 0; j < n; ++j)
        for (uint32_t i = 0; i < n; ++i) {
            const float x = -0.9f + 1.8f * float(i) / float(n - 1), y = -0.9f + 1.8f * float(j) / float(n - 1);
            const float z = 0.1f + 0.8f * float((i * 7 + j * 13) % 29) / 29.0f;
            const float nx = float((i * 3 + j * 5) % 11) / 11.0f;
            m.vertices.insert(m.vertices.end(), {x, y, z, nx, 0.0f, 1.0f});
        }
    for (uint32_t j = 0; j + 1 < n; ++j)
        for (uint32_t i = 0; i + 1 < n; ++i) {
            const uint32_t a = j * n + i, b = a + 1, c = a + n, d = c + 1;
            m.indices.insert(m.indices.end(), {a, b, c, c, b, d});
        }
    return m;
}

// Flat-shaded triangles as the view splits them: three vertices of their own each, identity indices (no reuse), and
// overlapping, so the depth test and the draw's primitive order decide what each pixel holds.
Mesh flatTriangles(uint32_t count, uint32_t seed) {
    Mesh m;
    uint32_t s = seed;
    const auto next = [&] {
        s = s * 1664525u + 1013904223u;
        return float(s >> 8) / float(1u << 24);
    };
    for (uint32_t t = 0; t < count; ++t) {
        const float cx = next() * 1.6f - 0.8f, cy = next() * 1.6f - 0.8f, nx = next();
        for (int k = 0; k < 3; ++k) {
            m.vertices.insert(m.vertices.end(),
                              {cx + next() * 0.5f - 0.25f, cy + next() * 0.5f - 0.25f, 0.05f + next() * 0.9f, nx, 0.0f, 1.0f});
            m.indices.push_back(uint32_t(m.indices.size()));
        }
    }
    return m;
}

// A smooth n x n grid whose triangles a round orders, turns and thins as its own: a quarter of them left out, the rest
// in a shuffled order, each with a rotated corner order (which vertex leads, and so which vertex's id the fragment
// writes). No two rounds' indices agree, so a draw that fetched another round's indices would not draw this round's
// image. The index count is the same every round.
Mesh shuffledGrid(uint32_t n, uint32_t round) {
    Mesh m = smoothGrid(n);
    const uint32_t triangles = uint32_t(m.indices.size() / 3), kept = triangles - triangles / 4;
    uint32_t s = round * 2654435761u + 12345u;
    const auto next = [&] { return s = s * 1664525u + 1013904223u, s >> 8; };
    std::vector<uint32_t> order(triangles);
    for (uint32_t t = 0; t < triangles; ++t) order[t] = t;
    for (uint32_t t = triangles - 1; t > 0; --t) std::swap(order[t], order[next() % (t + 1)]);
    std::vector<uint32_t> indices;
    indices.reserve(size_t(kept) * 3);
    for (uint32_t k = 0; k < kept; ++k) {
        const uint32_t* tri = &m.indices[size_t(order[k]) * 3];
        const uint32_t turn = next() % 3;
        for (uint32_t c = 0; c < 3; ++c) indices.push_back(tri[(c + turn) % 3]);
    }
    m.indices = std::move(indices);
    return m;
}

// An Index range holding the mesh, its copy committed: it goes at the head of the device's next submission. With
// `publish`, that submission is a flush of its own, waited for.
std::shared_ptr<ResidentRange> uploadMesh(Device& d, const Mesh& m, bool publish) {
    auto range = d.allocate(d.residentBudget(), m.bytes(), "indexed mesh", {}, ResidentUsage::Index);
    EXPECT_EQ(range->state(), RangeState::Allocated) << range->refusal();
    auto st = d.stage(range);
    EXPECT_EQ(st->bytes().size(), m.bytes());
    if (st->bytes().size() != m.bytes()) return nullptr;
    std::memcpy(st->bytes().data(), m.vertices.data(), m.indexOffset());
    std::memcpy(st->bytes().data() + m.indexOffset(), m.indices.data(), m.indices.size() * sizeof(uint32_t));
    EXPECT_TRUE(st->commit());
    if (publish) {
        d.wait(d.flushUploads());
        EXPECT_EQ(range->state(), RangeState::Published);
    }
    return range;
}

enum class Arm { Native, Pull };

// One graph: per arm a render pass into a colour and a depth target of its own (Native's flagged kPassIndexPinned), in
// the order given (the first arm's pass is the graph's first command), then each colour target copied out. The mesh
// is drawn from its `skip`th triangle on, `instances` times. Returns each arm's words.
std::shared_ptr<Pipeline> indexedPipeline(Device& d) {
    return Kernels(d).render(shaders::indexed(), "vsIndexed", "fsIndexed", Format::R32Uint, Format::Depth32Float,
                             CompareOp::Less, true);
}

std::vector<std::vector<uint32_t>> drawArms(Device& d, const std::shared_ptr<ResidentRange>& range, const Mesh& m,
                                            const std::vector<Arm>& arms, uint32_t skip = 0, uint32_t instances = 1,
                                            std::shared_ptr<Pipeline> pipe = nullptr) {
    if (!pipe) pipe = indexedPipeline(d);
    if (!pipe || !range) return {};
    Builder b;
    std::vector<uint32_t> passes, reads;
    std::vector<uint32_t> targets;
    for (Arm a : arms) {
        const uint32_t t = b.texture(kTexColorTarget | kTexCopySrc, Format::R32Uint, kSize, kSize);
        const uint32_t z = b.texture(kTexDepthTarget, Format::Depth32Float, kSize, kSize);
        targets.push_back(t);
        passes.push_back(b.render({{t, W, kStageColorTarget}, {z, W, kStageDepthTarget}},
                                  a == Arm::Native ? uint32_t(kPassIndexPinned) : 0u));
    }
    for (uint32_t t : targets) {
        reads.push_back(b.readback(kSize * kSize * 4));
        b.copy(t, reads.back());
    }
    const PassGraph g = b.build();
    Pin pin;
    RunOptions o;
    o.prepare = [&](Recording& r) -> std::string {
        pin = r.pin(range);
        return pin.ok() ? "" : "the mesh's pin was refused: " + r.refusal();
    };
    const uint64_t offset = m.indexOffset() + uint64_t(skip) * 12;
    const uint32_t count = uint32_t(m.indices.size()) - skip * 3;
    auto out = runGraph(d, g, [&](List& l, uint32_t p, Frame&) {
        const auto it = std::find(passes.begin(), passes.end(), p);
        if (it == passes.end()) return l.copy(p, 0, 0, 0);
        const Arm a = arms[size_t(it - passes.begin())];
        Attachment c, z;
        c.use = 0, z.use = 1, z.clearDepth = 1.0f;
        const Attachment atts[2] = {c, z};
        PassEncoder* e = l.render(p, atts);
        if (!e) return false;
        IndexedPush push;
        push.vertices = pin.address, push.indices = pin.address + offset, push.vertexCount = m.vertexCount();
        push.pull = a == Arm::Pull;
        if (a == Arm::Native)
            e->drawIndexed(pipe.get(), &push, sizeof push, IndexSource::pinned(pin, offset), count, instances);
        else
            e->draw(pipe.get(), &push, sizeof push, count, instances);
        e->end();
        return true;
    }, reads, o);
    std::vector<std::vector<uint32_t>> words_;
    for (const auto& c : out) words_.push_back(words(c));
    return words_;
}

// What a pair must show beyond equality: a drawn image, not an empty or uniform one. Returns the words drawn (non-zero)
// and how many distinct values they hold.
std::pair<uint32_t, size_t> expectDrawn(const std::vector<uint32_t>& w, uint32_t minCovered, const char* what) {
    uint32_t covered = 0;
    std::set<uint32_t> values;
    for (uint32_t v : w)
        if (v) ++covered, values.insert(v);
    EXPECT_GE(covered, minCovered) << what << ": too little drawn";
    EXPECT_GE(values.size(), 64u) << what << ": too few distinct words";
    return {covered, values.size()};
}

// The same mesh natively indexed and by vertex pull, word for word: a smooth grid of shared corners drawn twice over
// (two instances) from its sixth triangle on, an offset into the indices beyond the view's own; and flat triangles with
// identity indices, overlapping, whose pixels the depth test and primitive order decide. Each mesh's copy rides the
// submission whose first command is the native draw.
TEST(Indexed, MatchesVertexPullWordForWord) {
    struct Case {
        const char* what;
        Mesh mesh;
        uint32_t skip, instances, minCovered;
    };
    const Case cases[] = {
        {"smooth grid", smoothGrid(33), 5, 2, kSize * kSize / 2},
        {"flat triangles", flatTriangles(300, 7), 0, 1, kSize * kSize / 4},
    };
    bool compared = false;
    for (const Case& c : cases) {
        PLD_GPU_OPEN(d, testkit::options());
        // The largest drawable index value the device reports: Metal's one below its restart sentinel; a Vulkan
        // device's at least 2^24 - 1 (the least maxDrawIndexedIndexValue may be) and capped at Metal's.
        const uint32_t maxIndex = d->facts().limits.maxDrawIndexValue;
        if (d->facts().backend == Backend::Metal) EXPECT_EQ(maxIndex, kMaxDrawIndexValue);
        EXPECT_GE(maxIndex, (1u << 24) - 1);
        EXPECT_LE(maxIndex, kMaxDrawIndexValue);
        auto range = uploadMesh(*d, c.mesh, false);
        const auto w = drawArms(*d, range, c.mesh, {Arm::Native, Arm::Pull}, c.skip, c.instances);
        ASSERT_EQ(w.size(), 2u) << c.what;
        EXPECT_TRUE(testkit::noErrors(*d)) << c.what;
        if (!testkit::runsKernels(*d)) continue;
        compared = true;
        const auto [covered, distinct] = expectDrawn(w[1], c.minCovered, c.what);
        uint32_t differ = 0, first = ~0u;
        for (uint32_t i = 0; i < w[0].size(); ++i)
            if (w[0][i] != w[1][i]) {
                if (!differ) first = i;
                ++differ;
            }
        EXPECT_EQ(differ, 0u) << c.what << ": " << differ << " words differ, the first at pixel " << first;
        // What the run compared, read from the device it ran on: its validation, its largest drawable index value.
        std::printf("[indexed] %s, %s: %s; maxDrawIndexValue %u; %zu words compared, %u drawn, %zu distinct, %u differ\n",
                    testkit::executor().c_str(), c.what, testkit::validationTag(*d).c_str(),
                    d->facts().limits.maxDrawIndexValue, w[0].size(), covered, distinct, differ);
        std::fflush(stdout);
    }
    if (!compared) GTEST_SKIP() << testkit::kRunsNoKernels;  // the flows ran; nothing drawn was compared
}

// The named shape: an Index range's copy at the head of a submission whose first command, on a device of its own (new
// memory), is the native draw that fetches its indices. Its words must be the vertex-pull arm's, drawn on another
// device from a range published beforehand. Registered expectation, for the head with the index stage and for the same
// head with an Index range's upload dependency as a Bytes range's (no INDEX_INPUT, no INDEX_READ): right with it; without
// it, on the Vulkan executors under synchronisation validation, a read-after-write hazard on the index buffer at
// INDEX_INPUT, and the symbolic checker's finding (SymCheckIndexFetch); no misread predicted on any hardware.
TEST(Indexed, AnUploadReadByTheFirstCommandInTheSameSubmission) {
    const Mesh m = smoothGrid(33);
    std::vector<uint32_t> expected;
    {
        PLD_GPU_OPEN(ref, testkit::options());
        auto range = uploadMesh(*ref, m, true);
        const auto w = drawArms(*ref, range, m, {Arm::Pull});
        ASSERT_EQ(w.size(), 1u);
        expected = w[0];
        EXPECT_TRUE(testkit::noErrors(*ref));
    }
    PLD_GPU_OPEN(d, testkit::options());
    auto range = uploadMesh(*d, m, false);
    ASSERT_EQ(range->state(), RangeState::Uploading);
    const auto w = drawArms(*d, range, m, {Arm::Native});
    ASSERT_EQ(w.size(), 1u);
    EXPECT_EQ(range->state(), RangeState::Published);
    EXPECT_TRUE(testkit::noErrors(*d));
    PLD_GPU_COMPARES_KERNEL_BYTES(*d);
    expectDrawn(expected, kSize * kSize / 2, "the vertex-pull reference");
    uint32_t differ = 0;
    for (uint32_t i = 0; i < w[0].size(); ++i) differ += w[0][i] != expected[i];
    EXPECT_EQ(differ, 0u) << "words of the same-submission native draw differ from the vertex pull's";
}

// The named shape again, repeated: a missed ordering of the index fetch after the copy shows only now and then, so one
// pass proves little. Each round allocates a fresh Index range on one warmed device (a kept buffer of an earlier round
// may come back, its old contents in it), uploads that round's own indices (shuffledGrid) in the submission whose first
// command is the native draw, and compares it word for word with the vertex-pull arm of the same graph, which reads the
// same range by its shader after the same copy. Expected: no round mismatched; each round's image differs from the one
// before it (so a fetch of the earlier round's indices could not have matched). On the CPU driver a functional check
// only; on the trace executors the flows run, a few rounds, and nothing drawn is compared.
constexpr uint32_t kRepeatRounds = 400;

TEST(Indexed, RepeatedSameSubmissionUploadsMatchVertexPull) {
    PLD_GPU_OPEN(d, testkit::options());
    const bool kernels = testkit::runsKernels(*d);
    const uint32_t rounds = kernels ? kRepeatRounds : 8;
    auto pipe = indexedPipeline(*d);
    ASSERT_TRUE(pipe);
    uint32_t mismatched = 0, firstMismatch = ~0u, sameAsBefore = 0;
    uint64_t wordsDiffering = 0;
    std::vector<uint32_t> before;
    for (uint32_t r = 0; r < rounds; ++r) {
        const Mesh m = shuffledGrid(33, r);
        auto range = uploadMesh(*d, m, false);
        ASSERT_TRUE(range);
        ASSERT_EQ(range->state(), RangeState::Uploading) << "round " << r;
        const auto w = drawArms(*d, range, m, {Arm::Native, Arm::Pull}, 0, 1, pipe);
        ASSERT_EQ(w.size(), 2u) << "round " << r;
        if (!kernels) continue;
        if (r == 0) expectDrawn(w[1], kSize * kSize / 4, "round 0");
        uint32_t differ = 0;
        for (uint32_t i = 0; i < w[0].size(); ++i) differ += w[0][i] != w[1][i];
        if (differ && !mismatched++) firstMismatch = r;
        wordsDiffering += differ;
        sameAsBefore += w[1] == before;
        before = w[1];
    }
    EXPECT_TRUE(testkit::noErrors(*d));
    if (!kernels) GTEST_SKIP() << testkit::kRunsNoKernels;  // the flows ran; nothing drawn was compared
    std::printf("[indexed] %s, repeated same-submission upload: %s; %u rounds of %u words, %u mismatched (%llu words), "
                "%u drew the round before's image\n",
                testkit::executor().c_str(), testkit::validationTag(*d).c_str(), rounds, kSize * kSize, mismatched,
                (unsigned long long)wordsDiffering, sameAsBefore);
    std::fflush(stdout);
    EXPECT_EQ(mismatched, 0u) << "the first at round " << firstMismatch;
    EXPECT_EQ(sameAsBefore, 0u) << "a round drew the round before's image: a stale fetch could not be told apart";
}

// A range published by an earlier submission, its indices fetched later: the pair agrees there too.
TEST(Indexed, APublishedRangeMatchesVertexPull) {
    PLD_GPU_OPEN(d, testkit::options());
    const Mesh m = smoothGrid(17);
    auto range = uploadMesh(*d, m, true);
    const auto w = drawArms(*d, range, m, {Arm::Pull, Arm::Native});
    ASSERT_EQ(w.size(), 2u);
    EXPECT_TRUE(testkit::noErrors(*d));
    PLD_GPU_COMPARES_KERNEL_BYTES(*d);
    expectDrawn(w[0], kSize * kSize / 2, "published");
    EXPECT_EQ(w[0], w[1]);
}

}  // namespace
}  // namespace palladion::gpu::battery
