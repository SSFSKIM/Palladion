// An upload refused for want of staging memory fails the submission it would have ridden (C1 K2.i; rhi.h, writeBuffer):
// the device's next submit, every submission that call makes, runs nothing and completes as a failed submission, and
// the device goes on. Each case refuses an upload ahead of work that would write a marker (a compute pass, or a copy
// on the copy queue): the marker is not written, the submission fails, and the next one runs and writes it. The
// refusal is injected (palladion/rhi/testing.h), never provoked by exhausting memory, and the shader is benign: before
// the rule, these cases fail by the marker being written, not by a fault.
#include "battery.h"
#include "palladion/rhi/testing.h"
#include "palladion/shaders/pld_rhi_battery_shaders.h"

#include <chrono>
#include <cstdio>
#include <memory>
#include <cstring>
#include <functional>
#include <future>
#include <string>
#include <vector>

namespace battery {
namespace {

namespace sh = palladion::rhi::battery;
namespace hook = palladion::rhi::testing;

constexpr uint32_t kMarker = 0x5a5a1234u, kWords = 64, kSide = 64;
constexpr uint64_t kLarge = 5ull << 20;  // over the smallest staging chunk (4 MiB): it needs a chunk of its own
constexpr uint32_t kLargeWidth = 1024, kLargeHeight = kLarge / (kLargeWidth * 4);  // an RGBA8 texture of kLarge bytes

class Refused : public ::testing::Test {
protected:
    NegativeDevice nd;
    Device* d = nullptr;
    BindGroupLayout* l[3] = {};
    ShaderModule* mod = nullptr;
    ComputePipeline *words = nullptr, *texels = nullptr;
    Buffer *uniforms = nullptr, *marker = nullptr, *markerSource = nullptr;
    BindGroup *ug = nullptr, *mg = nullptr;
    std::vector<std::function<void()>> cleanup;

    template <class T>
    T* keep(T* x) {
        if (x) cleanup.push_back([this, x] { d->destroy(x); });
        return x;
    }
    BindGroup* group(BindGroupLayout* layout, const BindGroupEntry& e, const char* label) {
        return keep(d->createBindGroup({layout, {&e, 1}, label}));
    }
    ComputePipeline* pipeline(const char* entry) {
        ComputePipelineDesc cd;
        cd.compute = {mod, entry};
        cd.bindGroupLayouts = l;  // the Metal code declares every group of the module
        cd.label = entry;
        return keep(d->createComputePipeline(cd));
    }

    void SetUp() override {
        if (!device()) GTEST_SKIP() << "no device here";
        ASSERT_TRUE(nd.create());
        d = nd.dev.get();
        const ShaderSource& src = sh::exemption();
        for (uint32_t g = 0; g < 3; ++g) l[g] = keep(createBindGroupLayout(*d, src, g));
        mod = keep(createShaderModule(*d, src));
        ASSERT_TRUE(l[0] && l[1] && l[2] && mod);
        words = pipeline("csWriteWords");
        texels = pipeline("csWriteTexels");
        uniforms = keep(d->createBuffer({16, kBufUniform | kBufCopyDst, "refused.uniforms"}));
        marker = keep(d->createBuffer({kWords * 4, kBufStorage | kBufCopySrc | kBufCopyDst, "refused.marker"}));
        markerSource = keep(d->createBuffer({kWords * 4, kBufCopySrc | kBufCopyDst, "refused.marker-source"}));
        ASSERT_TRUE(words && texels && uniforms && marker && markerSource);
        const uint32_t u[4] = {0, kMarker, 0, 0};  // from word (or column) 0, the marker
        d->writeBuffer(uniforms, 0, u, 16);
        const std::vector<uint32_t> zeros(kWords, 0), markers(kWords, kMarker);
        d->writeBuffer(marker, 0, zeros.data(), kWords * 4);
        d->writeBuffer(markerSource, 0, markers.data(), kWords * 4);
        ug = group(l[0], bindBuffer(0, uniforms), "refused.uniforms");
        mg = group(l[1], bindBuffer(0, marker), "refused.marker");
        ASSERT_TRUE(ug && mg);
        d->wait(d->submit(d->beginCommands()));
        ASSERT_EQ(marked(), 0u);
        ASSERT_EQ(d->errorCount(), 0u);
    }
    void TearDown() override {
        if (!d) return;
        if (HasFailure())  // the device's own words, for a count that is off
            for (const std::string& m : nd.messages) std::fprintf(stderr, "[refused] %s\n", m.c_str());
        if (const SubmitSerial last = d->lastSubmitted()) d->settle(last);
        for (auto it = cleanup.rbegin(); it != cleanup.rend(); ++it) (*it)();
    }

    size_t messages(const std::string& fragment) const {
        size_t n = 0;
        for (const std::string& m : nd.messages) n += m.find(fragment) != std::string::npos;
        return n;
    }
    // A compute pass that writes the marker into every word of `marker`.
    void markIn(CommandEncoder* e) {
        BindGroup* gs[] = {ug, mg};
        ComputePass* c = e->beginComputePass({gs, "refused.mark"});
        ASSERT_NE(c, nullptr);
        c->setPipeline(words);
        c->setBindGroup(0, ug);
        c->setBindGroup(1, mg);
        c->dispatch(1);
        c->end();
    }
    // Reads `src` (a buffer of `bytes`, or a kSide x kSide R32Uint texture) back in a submission of its own.
    std::vector<uint32_t> readBack(Buffer* src, Texture* tex, uint64_t bytes) {
        Buffer* rb = d->createBuffer({bytes, kBufReadback | kBufCopyDst, "refused.readback"});
        CommandEncoder* e = d->beginCommands();
        if (tex)
            e->copyTextureToBuffer(tex, rb, 0, kSide * 4);
        else
            e->copyBufferToBuffer(src, 0, rb, 0, bytes);
        d->wait(d->submit(e));
        std::vector<uint32_t> out(bytes / 4);
        if (const void* p = d->mapRead(rb)) std::memcpy(out.data(), p, bytes);
        d->destroy(rb);
        return out;
    }
    // Words of `marker` that hold the marker.
    uint32_t marked() {
        uint32_t n = 0;
        for (uint32_t w : readBack(marker, nullptr, kWords * 4)) n += w == kMarker;
        return n;
    }
    bool failed(SubmitSerial s) {
        try {
            d->wait(s);
            return false;
        } catch (const SubmissionFailed&) {
            return true;
        }
    }
    // A small texture upload, staged on both backends (Metal writes a buffer in place only with no upload queued and
    // nothing in flight), so the uploads after it are staged too.
    Texture* stageOne() {
        Texture* t = keep(d->createTexture({Format::RGBA8Unorm, 4, 4, 1, kTexCopyDst | kTexCopySrc, "refused.staged"}));
        const std::vector<uint8_t> texels(64, 1);
        d->writeTexture(t, texels.data(), 16);
        return t;
    }
};

// Refused inside an open encoder: that encoder's submission runs nothing (its pass recorded after the refusal, and
// the uploads queued before it, included), fails as a failed submission does, and gives its staging chunk back when
// it completes; the next submission runs.
TEST_F(Refused, ABufferUploadRefusedInAnOpenEncoderRunsNothingOfItsSubmission) {
    Buffer* large = keep(d->createBuffer({kLarge, kBufStorage | kBufCopySrc | kBufCopyDst, "refused.large"}));
    ASSERT_NE(large, nullptr);
    const std::vector<uint8_t> bytes(kLarge, 3);
    CommandEncoder* e = d->beginCommands();
    stageOne();
    hook::failStagingAllocations(*d, 2);  // the large upload's chunk, and the attempt after the idle ones are released
    d->writeBuffer(large, 0, bytes.data(), kLarge);
    EXPECT_EQ(messages("writeBuffer: buffer 'refused.large'"), 1u);
    markIn(e);
    const SubmitSerial s = d->submit(e);
    auto outcome = std::make_shared<std::promise<SubmitOutcome>>();
    std::future<SubmitOutcome> notified = outcome->get_future();
    d->notifyCompleted(s, [outcome](SubmitOutcome o) { outcome->set_value(o); });
    EXPECT_TRUE(failed(s)) << "the submission the refused upload would have ridden did not fail";
    ASSERT_EQ(notified.wait_for(std::chrono::seconds(10)), std::future_status::ready);
    EXPECT_EQ(notified.get(), SubmitOutcome::Failed);
    EXPECT_EQ(marked(), 0u) << "the pass recorded after the refusal ran";
    EXPECT_EQ(d->errorCount(), 2u) << "the refusal and the failed submission";

    // The chunk the failed submission would have read is free again: a small staged upload takes it.
    const uint64_t chunks = d->syncCounters().stagingChunks;
    CommandEncoder* e2 = d->beginCommands();
    stageOne();
    markIn(e2);
    EXPECT_FALSE(failed(d->submit(e2)));
    EXPECT_EQ(d->syncCounters().stagingChunks, chunks) << "a chunk was allocated for an upload the pool held room for";
    EXPECT_EQ(marked(), kWords);
    // And the refused upload, made again, lands.
    d->writeBuffer(large, 0, bytes.data(), kLarge);
    const std::vector<uint32_t> back = readBack(large, nullptr, 256);
    EXPECT_EQ(back[0], 0x03030303u);
    EXPECT_EQ(d->errorCount(), 2u);
}

// Refused with no encoder open: the flag waits for the next submit, whatever later. That submission runs nothing:
// neither its pass writing the marker nor its storage writes into two textures, one with contents of its own (kept
// through the submission, whose tracked layout changes the device still makes) and one made since the last submit
// (whose image has no layout yet). A clean submission after it reads and writes both textures, under validation with
// no error but the refusal and the failure.
TEST_F(Refused, ATextureUploadRefusedWithNoEncoderOpenRunsNothingOfTheNextSubmission) {
    Texture* kept = keep(d->createTexture({Format::R32Uint, kSide, kSide, 1, kTexStorage | kTexCopySrc | kTexCopyDst,
                                           "refused.kept"}));
    ASSERT_NE(kept, nullptr);
    std::vector<uint32_t> contents(kSide * kSide);
    for (uint32_t i = 0; i < contents.size(); ++i) contents[i] = i * 2654435761u;
    d->writeTexture(kept, contents.data(), kSide * 4);
    ASSERT_EQ(readBack(nullptr, kept, contents.size() * 4), contents);

    Texture* fresh = keep(d->createTexture({Format::R32Uint, kSide, kSide, 1, kTexStorage | kTexCopySrc, "refused.fresh"}));
    Texture* large = keep(d->createTexture({Format::RGBA8Unorm, kLargeWidth, kLargeHeight, 1, kTexCopyDst, "refused.large"}));
    Buffer* keptBack = keep(d->createBuffer({contents.size() * 4, kBufReadback | kBufCopyDst, "refused.kept-back"}));
    ASSERT_TRUE(fresh && large && keptBack);
    BindGroup* keptGroup = group(l[2], bindTexture(0, kept), "refused.kept");
    BindGroup* freshGroup = group(l[2], bindTexture(0, fresh), "refused.fresh");
    ASSERT_TRUE(keptGroup && freshGroup);
    // Storage writes of the marker into both textures.
    auto writeTexels = [&](CommandEncoder* e, std::initializer_list<BindGroup*> targets) {
        std::vector<BindGroup*> gs{ug};
        gs.insert(gs.end(), targets);
        ComputePass* c = e->beginComputePass({gs, "refused.texels"});
        ASSERT_NE(c, nullptr);
        c->setPipeline(texels);
        c->setBindGroup(0, ug);
        for (BindGroup* g : targets) {
            c->setBindGroup(2, g);
            c->dispatch(kSide / 8, kSide / 8);
        }
        c->end();
    };

    const std::vector<uint8_t> bytes(kLarge, 5);
    hook::failStagingAllocations(*d, 2);
    d->writeTexture(large, bytes.data(), kLargeWidth * 4);
    EXPECT_EQ(messages("writeTexture: texture 'refused.large'"), 1u);
    // The kept texture read (its layout as before), then written (its layout changed), the fresh one written.
    CommandEncoder* e = d->beginCommands();
    markIn(e);
    e->copyTextureToBuffer(kept, keptBack, 0, kSide * 4);
    writeTexels(e, {freshGroup, keptGroup});
    const SubmitSerial s = d->submit(e);
    EXPECT_TRUE(failed(s)) << "the next submission after the refused upload did not fail";
    EXPECT_EQ(d->mapRead(keptBack), nullptr) << "what the failed submission copied was readable";
    EXPECT_EQ(marked(), 0u) << "the pass of the next submission ran";
    EXPECT_EQ(readBack(nullptr, kept, contents.size() * 4), contents) << "the texture's contents were not kept";
    EXPECT_EQ(d->errorCount(), 3u) << "the refusal, the failed submission and mapRead's refusal of what it wrote";

    // Clean: the kept texture read, then both written and read.
    CommandEncoder* e2 = d->beginCommands();
    e2->copyTextureToBuffer(kept, keptBack, 0, kSide * 4);
    writeTexels(e2, {freshGroup, keptGroup});
    markIn(e2);
    EXPECT_FALSE(failed(d->submit(e2)));
    std::vector<uint32_t> before(contents.size());
    if (const void* p = d->mapRead(keptBack)) std::memcpy(before.data(), p, before.size() * 4);
    EXPECT_EQ(before, contents);
    const std::vector<uint32_t> all(kSide * kSide, kMarker);
    EXPECT_EQ(readBack(nullptr, fresh, all.size() * 4), all);
    EXPECT_EQ(readBack(nullptr, kept, all.size() * 4), all);
    EXPECT_EQ(marked(), kWords);
    EXPECT_EQ(d->errorCount(), 3u) << "a backend error after the failed submission";
}

// The copy queue (Caps::copyQueue on Vulkan; elsewhere a copy encoder runs on the main queue): the uploads of a
// copy-queue encoder run in a main-queue submission of their own that it waits for, and both fail.
TEST_F(Refused, AnUploadRefusedBeforeACopyQueueEncoderFailsBothItsSubmissions) {
    Buffer* large = keep(d->createBuffer({kLarge, kBufStorage | kBufCopySrc | kBufCopyDst, "refused.large"}));
    ASSERT_NE(large, nullptr);
    const std::vector<uint8_t> bytes(kLarge, 7);
    const SubmitSerial before = d->lastSubmitted();
    Texture* queued = stageOne();  // its layout change is the uploads' submission's, on the main queue
    hook::failStagingAllocations(*d, 2);
    d->writeBuffer(large, 0, bytes.data(), kLarge);
    EXPECT_EQ(messages("writeBuffer: buffer 'refused.large'"), 1u);
    CommandEncoder* e = d->beginCommands(Queue::Copy);
    e->copyBufferToBuffer(markerSource, 0, marker, 0, kWords * 4);
    const SubmitSerial s = d->submit(e);
    // At once, while the copy queue's submission may still be pending: the main queue uses the texture whose upload was
    // dropped, which the copy queue's encoder never touched. Its layout change is the uploads' main-queue submission's,
    // which this one follows on its queue; one made on the copy queue would be unordered with it (synchronisation
    // validation reports that).
    Buffer* stagedBack = keep(d->createBuffer({256 * 4, kBufReadback | kBufCopyDst, "refused.staged-back"}));
    CommandEncoder* e1 = d->beginCommands();
    e1->copyTextureToBuffer(queued, stagedBack, 0, 256);
    const SubmitSerial used = d->submit(e1);
    EXPECT_TRUE(failed(s)) << "the copy-queue submission did not fail";
    for (SubmitSerial x = before + 1; x <= s; ++x) EXPECT_TRUE(d->failedBetween(x - 1, x)) << "submission " << x;
    EXPECT_EQ(marked(), 0u) << "the copy ran";
    EXPECT_EQ(d->errorCount(), uint32_t(1 + (s - before))) << "the refusal and each failed submission";
    const uint32_t errors = d->errorCount();
    EXPECT_FALSE(failed(used)) << "the main queue's use of the texture whose upload was dropped";

    CommandEncoder* e2 = d->beginCommands(Queue::Copy);
    stageOne();
    e2->copyBufferToBuffer(markerSource, 0, marker, 0, kWords * 4);
    EXPECT_FALSE(failed(d->submit(e2)));
    EXPECT_EQ(marked(), kWords);
    EXPECT_EQ(d->errorCount(), errors);
}

}  // namespace
}  // namespace battery
