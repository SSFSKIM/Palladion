// The upload staging pool on the device (C1 K2.h; rhi.h, SyncCounters::stagingBytesHeld; the policy without a GPU is
// tests/staging_test.cpp): equal frames and frames of two sizes in turn allocate and free nothing once warm, at 1, 2
// and 3 frames in flight; a slowly growing frame adds chunks in the log of its ratio; the pool gives back a burst's
// chunks while later frames are in flight, and every frame still reads what it uploaded; and a staging allocation that
// fails refuses that upload, counted, and fails the submission it would have ridden (refused_test.cpp: which one, and
// that it runs nothing), with the device going on.
#include "battery.h"
#include "palladion/rhi/frames.h"
#include "palladion/rhi/testing.h"
#include "palladion/shaders/pld_rhi_battery_shaders.h"

#include <atomic>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace battery {
namespace {

namespace sh = palladion::rhi::battery;
namespace hook = palladion::rhi::testing;

constexpr uint64_t MiB = 1ull << 20;
constexpr uint32_t kWidth = 256, kHeight = 1024, kRowBytes = kWidth * 4;  // an upload is bytesPerRow x kHeight
constexpr SubmitSerial kIdleSubmissions = 64;  // src/staging.h: "recent"
constexpr uint64_t kFloorBytes = 16 * MiB;     // src/staging.h: the floor

struct Pool {
    uint64_t allocated = 0, freed = 0, held = 0;
    uint64_t chunks() const { return allocated - freed; }
};
Pool pool(Device& d) {
    const SyncCounters k = d.syncCounters();
    return {k.stagingChunks, k.stagingChunksFreed, k.stagingBytesHeld};
}

// A device of its own (the counters start at 0) with a frame that uploads one texture of its slot (rows of
// `bytesPerRow`, of which the texture keeps kRowBytes), spins on the GPU (so the frames stay in flight: the GPU, not
// the upload, is the bottleneck), and reads the texture back; a frame's bytes are checked when it retires.
class Frames {
public:
    explicit Frames(uint32_t slots, uint32_t spin) : slots_(slots) {
        dev_ = makeDevice({});
        if (!dev_) return;
        Device& d = *dev_;
        const ShaderSource& src = sh::inflight();
        lg_ = createBindGroupLayout(d, src, 0);
        lp_ = createBindGroupLayout(d, src, 1);
        mod_ = createShaderModule(d, src);
        BindGroupLayout* ls[] = {lg_, lp_};
        ComputePipelineDesc gd;
        gd.compute = {mod_, "csGeometry"};
        gd.bindGroupLayouts = ls;  // the Metal code declares both groups
        spinPipe_ = d.createComputePipeline(gd);
        u_ = d.createBuffer({16, kBufUniform | kBufCopyDst, "staging.spin"});
        geom_ = d.createBuffer({1024 * 4, kBufStorage, "staging.geometry"});
        if (!(lg_ && lp_ && mod_ && spinPipe_ && u_ && geom_)) return;
        const uint32_t u[4] = {0, spin, 0, 0};
        d.writeBuffer(u_, 0, u, 16);
        d.wait(d.submit(d.beginCommands()));  // the tests count from here (Vulkan staged this in a 4 MiB chunk)
        const BindGroupEntry ge[] = {bindBuffer(0, u_), bindBuffer(1, geom_)};
        group_ = d.createBindGroup({lg_, ge, "staging.spin"});
        for (uint32_t k = 0; k < slots; ++k) {
            Slot s;
            s.tex = d.createTexture({Format::RGBA8Unorm, kWidth, kHeight, 1, kTexCopyDst | kTexCopySrc, "staging.upload"});
            s.readback = d.createBuffer({uint64_t(kRowBytes) * kHeight, kBufReadback | kBufCopyDst, "staging.readback"});
            if (!s.tex || !s.readback) return;
            s.bytes = static_cast<const uint8_t*>(d.mapRead(s.readback));
            slots_v_.push_back(s);
        }
        ok_ = group_ && s_ok();
    }
    ~Frames() {
        if (!dev_) return;
        Device& d = *dev_;
        if (const SubmitSerial last = d.lastSubmitted()) d.settle(last);
        for (Slot& s : slots_v_) {
            d.destroy(s.readback);
            d.destroy(s.tex);
        }
        if (group_) d.destroy(group_);
        for (Buffer* b : {u_, geom_})
            if (b) d.destroy(b);
        if (spinPipe_) d.destroy(spinPipe_);
        if (mod_) d.destroy(mod_);
        for (BindGroupLayout* l : {lg_, lp_})
            if (l) d.destroy(l);
    }
    bool ok() const { return ok_; }
    Device& dev() { return *dev_; }

    // Renders one frame per entry of `bytesPerRow` with the slots in flight; `after(f)` runs once frame f is submitted.
    // Returns the frames whose read-back bytes were not the ones uploaded.
    uint32_t render(const std::vector<uint32_t>& bytesPerRow, const std::function<void(uint32_t)>& after = {}) {
        Device& d = *dev_;
        std::atomic<uint32_t> wrong{0};
        {
            FrameSlots fs(d, slots_);
            std::vector<uint8_t> data;
            for (uint32_t f = 0; f < bytesPerRow.size(); ++f) {
                const uint32_t k = fs.acquire();
                Slot& s = slots_v_[k];
                const uint8_t v = uint8_t(frame_++ * 37 + 11);
                data.assign(uint64_t(bytesPerRow[f]) * kHeight, v);
                d.writeTexture(s.tex, data.data(), bytesPerRow[f]);
                CommandEncoder* enc = d.beginCommands();
                BindGroup* gs[] = {group_};
                ComputePass* c = enc->beginComputePass({gs, "staging.spin"});
                c->setPipeline(spinPipe_);
                c->setBindGroup(0, group_);
                c->dispatch(1);
                c->end();
                enc->copyTextureToBuffer(s.tex, s.readback, 0, kRowBytes);
                fs.release(k, d.submit(enc), [&wrong, v, bytes = s.bytes](SubmitOutcome o) {
                    const uint64_t n = uint64_t(kRowBytes) * kHeight;
                    bool same = o == SubmitOutcome::Completed;
                    for (uint64_t i : {uint64_t(0), n / 2, n - 1}) same = same && bytes[i] == v;
                    if (!same) wrong.fetch_add(1);
                });
                if (after) after(f);
            }
        }
        return wrong.load();
    }

private:
    struct Slot {
        Texture* tex = nullptr;
        Buffer* readback = nullptr;
        const uint8_t* bytes = nullptr;
    };
    bool s_ok() const { return slots_v_.size() == slots_; }
    uint32_t slots_;
    std::unique_ptr<Device> dev_;
    BindGroupLayout *lg_ = nullptr, *lp_ = nullptr;
    ShaderModule* mod_ = nullptr;
    ComputePipeline* spinPipe_ = nullptr;
    Buffer *u_ = nullptr, *geom_ = nullptr;
    BindGroup* group_ = nullptr;
    std::vector<Slot> slots_v_;
    uint32_t frame_ = 0;
    bool ok_ = false;
};

constexpr uint32_t kSpin = 1'000'000;  // a few milliseconds a frame: the GPU stays the bottleneck

class Staging : public ::testing::Test {
protected:
    void SetUp() override {
        if (!device()) GTEST_SKIP() << "no device here";
    }
};

// Equal frames (5 MiB each, above the floor's chunk size) allocate nothing and free nothing once the first frames
// have filled the pipeline, for longer than the pool's window, at 1, 2 and 3 frames in flight; inflight_test's bound
// (a chunk per frame in flight and one) holds.
TEST_F(Staging, EqualFramesAllocateAndFreeNothingOnceWarm) {
    for (uint32_t n = 1; n <= 3; ++n) {
        Frames fr(n, kSpin);
        ASSERT_TRUE(fr.ok());
        const std::string what = std::to_string(n) + " in flight";
        std::vector<Pool> after;
        const Pool base = pool(fr.dev());
        const uint32_t frames = uint32_t(kIdleSubmissions) + 40, warm = n + 2;
        const uint32_t wrong = fr.render(std::vector<uint32_t>(frames, 5 * 1024),
                                         [&](uint32_t) { after.push_back(pool(fr.dev())); });
        EXPECT_EQ(wrong, 0u) << what;
        EXPECT_EQ(after.back().allocated, after[warm].allocated) << what << ": allocated after the first frames";
        EXPECT_EQ(after.back().freed, base.freed) << what;
        EXPECT_LE(after.back().allocated - base.allocated, uint64_t(n) + 1) << what;
        recordObservation("staging.equal-frames." + what,
                          std::to_string(after.back().allocated - base.allocated) + " chunks, " +
                              std::to_string(after.back().held - base.held) + " bytes held");
        EXPECT_EQ(fr.dev().errorCount(), 0u) << what;
    }
}

// Frames of two sizes in turn (5 and 8 MiB: the smaller fits the larger's chunks; 5 and 12 MiB: past the fit limit)
// allocate nothing and free nothing once both have been seen.
TEST_F(Staging, FramesOfTwoSizesInTurnSettle) {
    for (uint32_t big : {8u * 1024, 12u * 1024})
        for (uint32_t n = 1; n <= 3; ++n) {
            Frames fr(n, kSpin);
            ASSERT_TRUE(fr.ok());
            const std::string what = std::to_string(n) + " in flight, 5 and " + std::to_string(big / 1024) + " MiB";
            std::vector<uint32_t> rows;
            for (uint32_t f = 0; f < kIdleSubmissions + 40; ++f) rows.push_back(f % 2 ? big : 5 * 1024);
            std::vector<Pool> after;
            const uint32_t warm = 2 * (n + 2);
            EXPECT_EQ(fr.render(rows, [&](uint32_t) { after.push_back(pool(fr.dev())); }), 0u) << what;
            EXPECT_EQ(after.back().allocated, after[warm].allocated) << what;
            EXPECT_EQ(after.back().freed, after[warm].freed) << what;
            EXPECT_LE(after.back().held, 2 * (uint64_t(n) + 1) * 12 * MiB + kFloorBytes) << what;
            EXPECT_EQ(fr.dev().errorCount(), 0u) << what;
        }
}

// A frame that grows a little each frame (4.1 to 16.4 MiB over 200 frames, 64 KiB a frame, under a size step) adds
// chunks in the log of the ratio (at most a chunk per frame in flight and one, per size it passes through), not one per
// new maximum.
TEST_F(Staging, ASlowRampAddsChunksInTheLogOfItsRatio) {
    constexpr uint32_t n = 3, frames = 200;
    Frames fr(n, 0);
    ASSERT_TRUE(fr.ok());
    std::vector<uint32_t> rows;
    for (uint32_t f = 0; f < frames; ++f) rows.push_back(4200 + (16800 - 4200) * f / (frames - 1) / 4 * 4);
    const Pool base = pool(fr.dev());
    EXPECT_EQ(fr.render(rows), 0u);
    const uint64_t allocated = pool(fr.dev()).allocated - base.allocated;
    constexpr uint64_t sizesPassed = 8 * 2 + 1;  // eight sizes per doubling, over a ratio of 4
    EXPECT_LE(allocated, (n + 1) * sizesPassed);
    recordObservation("staging.ramp.chunks-allocated", std::to_string(allocated) + " over " + std::to_string(frames) +
                                                           " frames");
    EXPECT_EQ(fr.dev().errorCount(), 0u);
}

// The pool gives memory back while the device is busy: a burst of 16 submissions in flight at once (as #277's
// sustained loop) holds 16 chunks; the frames after it, 3 in flight, free the burst's surplus while their own
// submissions are in flight, under validation, and each still reads what it uploaded; smaller uploads then shrink the
// pool to their own chunks, and with no uploads it returns to the floor.
TEST_F(Staging, MemoryReturnsWhileLaterFramesAreInFlight) {
    constexpr uint32_t n = 3;
    Frames fr(n, kSpin / 4);
    ASSERT_TRUE(fr.ok());
    Device& d = fr.dev();
    // The burst: one 12 MiB texture upload per submission (Metal stages every texture upload), no wait between them.
    {
        Texture* target = d.createTexture({Format::RGBA8Unorm, 1024, 3072, 1, kTexCopyDst, "staging.burst"});
        ASSERT_TRUE(target);
        std::vector<uint8_t> data(12 * MiB, 7);
        for (int i = 0; i < 16; ++i) {
            d.writeTexture(target, data.data(), 1024 * 4);
            d.submit(d.beginCommands());
        }
        d.destroy(target);
    }
    const Pool burst = pool(d);
    EXPECT_GE(burst.chunks(), 2u) << "the burst staged its uploads";
    // Frames at 3 in flight, past the window: the burst's chunks idle out and are freed between their submissions.
    uint64_t freedInFlight = 0;
    EXPECT_EQ(fr.render(std::vector<uint32_t>(kIdleSubmissions + 8, 5 * 1024),
                        [&](uint32_t) {
                            if (d.lastSubmitted() && !d.completed(d.lastSubmitted()))
                                freedInFlight = pool(d).freed;  // what was freed with a frame in flight
                        }),
              0u)
        << "frames read what they uploaded while the burst's chunks were freed";
    const Pool steady = pool(d);
    EXPECT_GT(freedInFlight, 0u) << "chunks were freed while later submissions were in flight";
    EXPECT_LE(steady.held, (n + 1) * 5 * MiB + kFloorBytes) << "the burst's surplus is given back";
    // Small uploads: the 5 MiB chunks idle out too.
    EXPECT_EQ(fr.render(std::vector<uint32_t>(kIdleSubmissions + 8, kRowBytes)), 0u);
    const Pool small = pool(d);
    EXPECT_LE(small.held, (n + 1) * 4 * MiB + kFloorBytes) << "shrunk to the small uploads' chunks";
    // No uploads: the floor.
    for (SubmitSerial i = 0; i < kIdleSubmissions + 2; ++i) d.submit(d.beginCommands());
    d.wait(d.lastSubmitted());
    d.submit(d.beginCommands());
    const Pool idle = pool(d);
    EXPECT_LE(idle.held, kFloorBytes) << "the floor";
    recordObservation("staging.returns.bytes-held",
                      "burst " + std::to_string(burst.held) + ", frames " + std::to_string(steady.held) + ", small " +
                          std::to_string(small.held) + ", none " + std::to_string(idle.held));
    EXPECT_EQ(d.errorCount(), 0u);
}

// A staging allocation that fails refuses that upload: counted, and the next submission fails (rhi.h, writeBuffer), with
// the uploads queued for it; the device goes on and a later upload succeeds; with idle chunks in the pool, the pool
// releases them and the second attempt succeeds. The failure is injected (palladion/rhi/testing.h), never provoked by
// exhausting the host's memory.
TEST(StagingFailure, ARefusedUploadFailsItsSubmissionAndTheDeviceGoesOn) {
    if (!device()) GTEST_SKIP() << "no device here";
    NegativeDevice nd;
    ASSERT_TRUE(nd.create());
    Device& d = *nd.dev;
    constexpr uint64_t kSmall = 20 * MiB, kLarge = 41 * MiB;  // a 20 MiB chunk does not hold the large upload
    Texture* tex = d.createTexture({Format::RGBA8Unorm, kWidth, kHeight, 1, kTexCopyDst | kTexCopySrc, "refused.texture"});
    Buffer* buf = d.createBuffer({kLarge, kBufCopySrc | kBufCopyDst, "refused.buffer"});
    ASSERT_TRUE(tex && buf);
    auto messages = [&](const char* fragment) {
        size_t k = 0;
        for (const std::string& m : nd.messages) k += m.find(fragment) != std::string::npos;
        return k;
    };
    // The texture's first byte and the buffer's first byte, read back in one submission (into a buffer of its own: a
    // failed submission's readback stays refused through partial rewrites). Throws SubmissionFailed when it fails.
    auto read = [&]() -> std::pair<int, int> {
        Buffer* rb = d.createBuffer({uint64_t(kRowBytes) * kHeight + 256, kBufReadback | kBufCopyDst, "refused.readback"});
        CommandEncoder* e = d.beginCommands();
        e->copyTextureToBuffer(tex, rb, 0, kRowBytes);
        e->copyBufferToBuffer(buf, 0, rb, uint64_t(kRowBytes) * kHeight, 256);
        const SubmitSerial s = d.submit(e);
        std::pair<int, int> out{-1, -1};
        try {
            d.wait(s);
        } catch (const SubmissionFailed&) {
            d.destroy(rb);
            throw;
        }
        if (const auto* p = static_cast<const uint8_t*>(d.mapRead(rb))) out = {p[0], p[uint64_t(kRowBytes) * kHeight]};
        d.destroy(rb);
        return out;
    };
    std::vector<uint8_t> texels(uint64_t(kRowBytes) * kHeight), words(kLarge);
    // Uploads of value v; the texture's goes first, so the buffer's is staged on Metal too (uploads are queued).
    auto upload = [&](uint8_t v, uint64_t bufferBytes) {
        std::fill(texels.begin(), texels.end(), v);
        std::fill(words.begin(), words.end(), v);
        d.writeTexture(tex, texels.data(), kRowBytes);
        if (bufferBytes) d.writeBuffer(buf, 0, words.data(), bufferBytes);
    };

    // A texture upload with no chunk in the pool: nothing to release, refused at once; the next submission fails.
    hook::failStagingAllocations(d, 1);
    d.writeTexture(tex, texels.data(), kRowBytes);
    EXPECT_EQ(d.errorCount(), 1u);
    EXPECT_EQ(messages("writeTexture: texture 'refused.texture'"), 1u);
    EXPECT_EQ(pool(d).allocated, 0u);
    EXPECT_THROW(d.wait(d.submit(d.beginCommands())), SubmissionFailed);
    EXPECT_EQ(d.errorCount(), 2u) << "the refusal and the failed submission";
    // The device goes on: uploads that can be staged succeed and land (a 4 MiB chunk and a 20 MiB one).
    upload(1, kSmall);
    EXPECT_EQ(read(), std::make_pair(1, 1));
    EXPECT_EQ(pool(d).allocated, 2u);

    // A large buffer upload that no chunk holds: the pool releases its idle 20 MiB chunk, the second attempt fails as
    // well, and the upload is refused. The submission the uploads would have ridden fails, and neither lands: the
    // texture's, staged, was dropped with it.
    hook::failStagingAllocations(d, 2);
    upload(2, kLarge);
    EXPECT_EQ(d.errorCount(), 3u);
    EXPECT_EQ(messages("writeBuffer: buffer 'refused.buffer'"), 1u);
    EXPECT_EQ(pool(d).freed, 1u) << "the idle chunk was released for the second attempt";
    EXPECT_THROW(read(), SubmissionFailed);
    EXPECT_EQ(d.errorCount(), 4u);
    EXPECT_EQ(read(), std::make_pair(1, 1)) << "an upload queued for the failed submission landed";

    // With an idle chunk in the pool, one failure is absorbed: released, and the second attempt succeeds.
    upload(9, kSmall);  // a new 20 MiB chunk, idle once read
    EXPECT_EQ(read(), std::make_pair(9, 9));
    const Pool before = pool(d);
    hook::failStagingAllocations(d, 1);
    upload(3, kLarge);
    EXPECT_EQ(d.errorCount(), 4u) << "no new error";
    EXPECT_EQ(read(), std::make_pair(3, 3));
    EXPECT_EQ(pool(d).freed, before.freed + 1);
    EXPECT_EQ(pool(d).allocated, before.allocated + 1);
    recordObservation("staging.refused.messages", std::to_string(nd.messages.size()));

    d.destroy(buf);
    d.destroy(tex);
}

}  // namespace
}  // namespace battery
