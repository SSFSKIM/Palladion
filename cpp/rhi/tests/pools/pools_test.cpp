// The Metal backend manages autorelease pools itself (rhi.h, Device): a C++ caller records, submits, waits and reads
// back frame after frame on a thread with no pool, and nothing the backend or Metal autoreleases on that thread or on
// the backend's own threads (the completion listener's queue, commit-feedback and notify blocks) is left behind.
//
// Frames: 2500, two in flight (FrameSlots), each with an upload, a compute pass, a render pass, a texture and a buffer
// readback, a bind group made and destroyed, and a notification. Two checks on them:
//  * No missing pool: NoThreadMissesAPool runs FramesDoNotGrow and MetalPoolNesting again in child processes with
//    OBJC_DEBUG_MISSING_POOLS=YES (read when the Objective-C runtime starts, so it is set before the child execs),
//    which makes the runtime report every object autoreleased with no pool in place, on any thread; any report fails.
//    Once as the renderer runs, once under the debug layer (MTL_DEBUG_LAYER=1), which autoreleases inside draws. Not
//    under shader validation: its layer autoreleases with no pool in place on Metal's completion thread, in its own
//    commit-feedback block, beyond any code of the backend's. Under the debug layer, RecordingAbandonedAtDestruction
//    is left out (NoThreadMissesAPool says why).
//  * No growth: FramesDoNotGrow compares malloc's bytes in use across every zone (malloc_zone_statistics) after 500
//    frames of warm-up and after the rest, both sampled with every frame retired. An object autoreleased with no pool
//    in place is never released (without the debug switch the runtime makes a pool for the thread that is drained only
//    when the thread exits), so without the backend's pools each frame leaves its encoders and labels behind: about
//    450 bytes a frame here, measured. With them the bytes in use still rise by 100-200 KiB, flattening: libdispatch's
//    per-thread caches of continuations, filled by Metal's own dispatch_async on each commit, which are bounded. The
//    threshold, 384 KiB over 2000 frames (under 200 bytes a frame), lies between the two. Not under AddressSanitizer,
//    whose quarantine holds freed blocks as in use.
//
// MetalPoolNesting: pools nest whatever the caller does between and inside calls: passes of two devices interleaved
// on one thread, an onError sink that ends a pass from inside the call that reported, recording abandoned when the
// device is destroyed. None crashes (a pool popped out of order aborts the process), and none leaves a pool open: in
// the child runs, a sentinel autoreleased after each case must be reported as finding no pool in place (a pool left
// open would take it silently).
#include <CoreFoundation/CoreFoundation.h>
#include "palladion/rhi/frames.h"
#include "palladion/rhi/rhi.h"
#include "palladion/rhi/shader.h"
#include "palladion/shaders/pld_rhi_pools_shaders.h"

#include <gtest/gtest.h>
#include <mach-o/dyld.h>
#include <malloc/malloc.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

extern char** environ;
// The runtime's pool push and pop (clang's ARC specification, "Runtime support").
extern "C" void* objc_autoreleasePoolPush(void);
extern "C" void objc_autoreleasePoolPop(void*);

namespace {

using namespace palladion::rhi;
namespace sh = palladion::rhi::pools;

constexpr uint32_t kWarmup = 500, kFrames = 2500;
[[maybe_unused]] constexpr uint64_t kGrowthLimit = 384 * 1024;  // unused under AddressSanitizer
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PLD_POOLS_ASAN 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__)
#define PLD_POOLS_ASAN 1
#endif
constexpr uint32_t kSize = 16, kRowBytes = 256, kWords = 64;

bool requireGpu() {
    const char* r = std::getenv("PALLADION_REQUIRE_GPU");
    return r && std::strcmp(r, "1") == 0;
}

std::unique_ptr<Device> metalDevice() {
    DeviceOptions o;
    o.validation = false;  // the renderer's configuration: no debug layer
    return createDevice(Backend::Metal, o);
}

size_t mallocInUse() {
    malloc_statistics_t s{};
    malloc_zone_statistics(nullptr, &s);  // every zone
    return s.size_in_use;
}

// Renders the frames on `d`, sampling malloc's bytes in use after `kWarmup` frames and at the end, both with every
// frame retired. Returns the frames whose read-back values were wrong.
uint32_t renderFrames(Device& d, size_t& afterWarmup, size_t& atEnd) {
    std::vector<std::function<void()>> cleanup;
    auto keep = [&](auto* x) {
        if (x) cleanup.push_back([&d, x] { d.destroy(x); });
        return x;
    };
    const ShaderSource& src = sh::pools();
    BindGroupLayout* stepLayout = keep(createBindGroupLayout(d, src, 0));
    BindGroupLayout* shadeLayout = keep(createBindGroupLayout(d, src, 1));
    ShaderModule* mod = keep(createShaderModule(d, src));
    BindGroupLayout* stepLayouts[] = {stepLayout, shadeLayout};  // csStep's Metal code declares both groups
    ComputePipelineDesc cd;
    cd.compute = {mod, "csStep"};
    cd.bindGroupLayouts = stepLayouts;
    cd.label = "step";
    ComputePipeline* step = keep(d.createComputePipeline(cd));
    BindGroupLayout* shadeLayouts[] = {stepLayout, shadeLayout};
    ColorTargetState target;
    target.format = Format::RGBA8Unorm;
    RenderPipelineDesc rd;
    rd.vertex = {mod, "vsFullscreen"};
    rd.fragment = {mod, "fsShade"};
    rd.bindGroupLayouts = shadeLayouts;
    rd.colorTargets = std::span<const ColorTargetState>(&target, 1);
    rd.label = "shade";
    RenderPipeline* shade = keep(d.createRenderPipeline(rd));
    Buffer* data = keep(d.createBuffer({kWords * 4, kBufStorage | kBufCopySrc | kBufCopyDst, "data"}));
    Texture* image = keep(d.createTexture({Format::RGBA8Unorm, kSize, kSize, 1, kTexRenderAttachment | kTexCopySrc, "image"}));
    struct Slot {
        Buffer* uniforms;
        Buffer* words;
        Buffer* pixels;
        const uint32_t* wordsMapped;
        const uint8_t* pixelsMapped;
    };
    std::vector<Slot> slots(2);
    for (Slot& s : slots) {
        s.uniforms = keep(d.createBuffer({16, kBufUniform | kBufCopyDst, "uniforms"}));
        s.words = keep(d.createBuffer({kWords * 4, kBufReadback | kBufCopyDst, "words"}));
        s.pixels = keep(d.createBuffer({uint64_t(kRowBytes) * kSize, kBufReadback | kBufCopyDst, "pixels"}));
        s.wordsMapped = static_cast<const uint32_t*>(d.mapRead(s.words));
        s.pixelsMapped = static_cast<const uint8_t*>(d.mapRead(s.pixels));
    }
    const BindGroupEntry shadeEntry{0, data};
    BindGroup* shadeData = keep(d.createBindGroup({shadeLayout, std::span(&shadeEntry, 1), "shade"}));
    if (!step || !shade || !data || !image || !shadeData) {
        ADD_FAILURE() << "setup failed";
        for (auto it = cleanup.rbegin(); it != cleanup.rend(); ++it) (*it)();
        return kFrames;
    }

    std::atomic<uint32_t> wrong{0};
    {
        CommandEncoder* enc = d.beginCommands();
        enc->clearBuffer(data, 0, kWords * 4);
        d.wait(d.submit(enc));
    }
    {
        FrameSlots frames(d, uint32_t(slots.size()));
        for (uint32_t f = 0; f < kFrames; ++f) {
            if (f == kWarmup) {
                frames.drain();
                d.errorCount();  // waits for the frames' commit feedback, whose handlers free what they hold
                afterWarmup = mallocInUse();
            }
            const uint32_t k = frames.acquire();
            Slot& s = slots[k];
            const uint32_t add[4] = {f + 1, 0, 0, 0};
            d.writeBuffer(s.uniforms, 0, add, sizeof add);
            const BindGroupEntry entries[] = {{0, s.uniforms}, {1, data}};
            BindGroup* stepGroup = d.createBindGroup({stepLayout, entries, "step"});
            CommandEncoder* enc = d.beginCommands();
            BindGroup* stepGroups[] = {stepGroup};
            ComputePass* c = enc->beginComputePass({stepGroups, "step"});
            c->setPipeline(step);
            c->setBindGroup(0, stepGroup);
            c->dispatch(1);
            c->end();
            ColorAttachment ca;
            ca.texture = image;
            BindGroup* shadeGroups[] = {shadeData};
            RenderPassDesc rp;
            rp.color = std::span(&ca, 1);
            rp.bindGroups = shadeGroups;
            rp.label = "shade";
            RenderPass* r = enc->beginRenderPass(rp);
            r->setPipeline(shade);
            r->setBindGroup(1, shadeData);
            r->draw(3);
            r->end();
            enc->copyBufferToBuffer(data, 0, s.words, 0, kWords * 4);
            enc->copyTextureToBuffer(image, s.pixels, 0, kRowBytes);
            const SubmitSerial serial = d.submit(enc);
            d.destroy(stepGroup);
            // After frame f, word x holds the sum over frames 0..f of (frame + 1 + x).
            const uint32_t n = f + 1;
            frames.release(k, serial, [&wrong, &s, n] {
                bool ok = true;
                for (uint32_t x = 0; x < kWords; ++x) ok = ok && s.wordsMapped[x] == n * (n + 1) / 2 + n * x;
                for (uint32_t x = 0; x < kSize; ++x) {
                    const uint32_t v = n * (n + 1) / 2 + n * x;
                    ok = ok && s.pixelsMapped[(kSize / 2) * kRowBytes + x * 4] == (v & 255u) &&
                         s.pixelsMapped[(kSize / 2) * kRowBytes + x * 4 + 1] == ((v >> 8) & 255u);
                }
                if (!ok) ++wrong;
            });
        }
        frames.drain();
        d.errorCount();
        atEnd = mallocInUse();
    }
    for (auto it = cleanup.rbegin(); it != cleanup.rend(); ++it) (*it)();
    return wrong.load();
}

class MetalPools : public ::testing::Test {
protected:
    void SetUp() override {
        dev_ = metalDevice();
        if (!dev_) {
            if (requireGpu()) FAIL() << "no Metal device, and PALLADION_REQUIRE_GPU=1";
            GTEST_SKIP() << "no Metal device here";
        }
    }
    std::unique_ptr<Device> dev_;
};

TEST_F(MetalPools, FramesDoNotGrow) {
    size_t afterWarmup = 0, atEnd = 0;
    const uint32_t before = dev_->errorCount();
    EXPECT_EQ(renderFrames(*dev_, afterWarmup, atEnd), 0u) << "frames whose read-back values were wrong";
    EXPECT_EQ(dev_->errorCount(), before) << "backend or interface errors";
    const long long growth = (long long)atEnd - (long long)afterWarmup;
    std::printf("malloc bytes in use: %zu after %u frames, %zu after %u (%+lld)\n", afterWarmup, kWarmup, atEnd,
                kFrames, growth);
#ifndef PLD_POOLS_ASAN
    EXPECT_LT(growth, (long long)kGrowthLimit) << "live memory grew across " << kFrames - kWarmup << " frames";
#endif
}

// A render pass that clears a target of its own on `d`.
struct Target {
    Device& d;
    Texture* texture = nullptr;
    explicit Target(Device& dev) : d(dev) {
        texture = d.createTexture({Format::RGBA8Unorm, kSize, kSize, 1, kTexRenderAttachment, "target"});
    }
    ~Target() { d.destroy(texture); }
    RenderPass* begin(CommandEncoder* enc) {
        ColorAttachment ca;
        ca.texture = texture;
        RenderPassDesc rp;
        rp.color = std::span(&ca, 1);
        rp.label = "clear";
        return enc->beginRenderPass(rp);
    }
};

bool missingPoolReports() {
    const char* v = std::getenv("OBJC_DEBUG_MISSING_POOLS");
    return v && std::strcmp(v, "YES") == 0;
}

// Under OBJC_DEBUG_MISSING_POOLS=YES: whether an object autoreleased now on this thread finds no pool in place, which
// the runtime reports on stderr (captured here, so the child's output keeps no report of it).
bool noPoolInPlace() {
    CFDataRef sentinel = CFDataCreate(nullptr, reinterpret_cast<const UInt8*>("pool"), 4);
    std::fflush(stderr);
    const int saved = dup(STDERR_FILENO);
    int p[2];
    if (saved < 0 || pipe(p) != 0) return false;
    dup2(p[1], STDERR_FILENO);
    CFAutorelease(sentinel);
    // CFAutorelease may leave the object in the runtime's per-thread return slot; a push moves it into the pool in
    // place, or reports it (and leaks it) when there is none.
    objc_autoreleasePoolPop(objc_autoreleasePoolPush());
    dup2(saved, STDERR_FILENO);
    close(saved);
    close(p[1]);
    std::string report;
    char buf[1024];
    for (ssize_t n; (n = read(p[0], buf, sizeof buf)) > 0;) report.append(buf, size_t(n));
    close(p[0]);
    return report.find("autoreleased with no pool in place") != std::string::npos;
}

class MetalPoolNesting : public ::testing::Test {
protected:
    void TearDown() override {
        if (missingPoolReports())
            EXPECT_TRUE(noPoolInPlace()) << "a call left an autorelease pool open on this thread";
    }
    // A Metal device whose errors go to `messages` (and, while set, to `onError`).
    std::unique_ptr<Device> device() {
        DeviceOptions o;
        o.validation = false;
        o.onError = [this](const char* m) {
            messages.emplace_back(m);
            if (onError) onError();
        };
        std::unique_ptr<Device> d = createDevice(Backend::Metal, o);
        if (!d && requireGpu()) ADD_FAILURE() << "no Metal device, and PALLADION_REQUIRE_GPU=1";
        return d;
    }
    std::vector<std::string> messages;
    std::function<void()> onError;
};

// Passes of two devices on one thread, begun A then B and ended A then B; then again with A's left open at submit.
TEST_F(MetalPoolNesting, PassesOfTwoDevicesInterleave) {
    std::unique_ptr<Device> a = device(), b = device();
    if (!a || !b) GTEST_SKIP() << "no Metal device here";
    {
        Target ta(*a), tb(*b);
        for (int round = 0; round < 2; ++round) {
            CommandEncoder* ea = a->beginCommands();
            CommandEncoder* eb = b->beginCommands();
            RenderPass* pa = ta.begin(ea);
            RenderPass* pb = tb.begin(eb);
            ASSERT_TRUE(pa && pb);
            if (round == 0) pa->end();  // round 1: submit ends it (an error)
            pb->setViewport(0, 0, float(kSize), float(kSize));
            const SubmitSerial sa = a->submit(ea);
            pb->end();
            const SubmitSerial sb = b->submit(eb);
            a->wait(sa);
            b->wait(sb);
        }
    }
    EXPECT_EQ(a->errorCount(), 1u) << "the pass left open at submit";
    EXPECT_EQ(b->errorCount(), 0u);
}

// An onError sink that ends the open pass, called from inside a device call that reports an error.
TEST_F(MetalPoolNesting, AnErrorSinkEndsThePassInsideACall) {
    std::unique_ptr<Device> d = device();
    if (!d) GTEST_SKIP() << "no Metal device here";
    {
        Target t(*d);
        CommandEncoder* enc = d->beginCommands();
        RenderPass* pass = t.begin(enc);
        ASSERT_TRUE(pass);
        onError = [&pass] {
            if (pass) pass->end();
            pass = nullptr;
        };
        EXPECT_EQ(d->createBuffer({0, kBufStorage, "invalid"}), nullptr);  // reports: the sink ends the pass
        onError = nullptr;
        EXPECT_EQ(pass, nullptr);
        d->wait(d->submit(enc));
    }
    EXPECT_EQ(d->errorCount(), 1u);
}

// A device destroyed with a pass open on a recording it never submitted.
TEST_F(MetalPoolNesting, AnOpenPassIsAbandonedAtDestruction) {
    std::unique_ptr<Device> d = device();
    if (!d) GTEST_SKIP() << "no Metal device here";
    Texture* texture = d->createTexture({Format::RGBA8Unorm, kSize, kSize, 1, kTexRenderAttachment, "target"});
    CommandEncoder* enc = d->beginCommands();
    ColorAttachment ca;
    ca.texture = texture;
    RenderPassDesc rp;
    rp.color = std::span(&ca, 1);
    rp.label = "abandoned";
    ASSERT_TRUE(enc->beginRenderPass(rp));
    d->destroy(texture);
    d.reset();
}

// The same after a submission has completed, so the abandoned recording runs on that submission's command buffer and
// allocator, recycled; then the thread goes on recording on another device.
TEST_F(MetalPoolNesting, RecordingAbandonedAtDestruction) {
    std::unique_ptr<Device> d = device();
    if (!d) GTEST_SKIP() << "no Metal device here";
    {
        Target t(*d);
        CommandEncoder* e = d->beginCommands();
        RenderPass* p = t.begin(e);
        ASSERT_TRUE(p);
        p->end();
        d->wait(d->submit(e));
        CommandEncoder* enc = d->beginCommands();
        ASSERT_TRUE(t.begin(enc));
    }
    d.reset();
    // Then the thread goes on recording on another device.
    std::unique_ptr<Device> next = device();
    ASSERT_TRUE(next);
    {
        Target t(*next);
        CommandEncoder* e = next->beginCommands();
        RenderPass* p = t.begin(e);
        ASSERT_TRUE(p);
        p->end();
        next->wait(next->submit(e));
    }
    EXPECT_EQ(next->errorCount(), 0u);
}

// Runs the cases `filter` names in a child: this binary, with the runtime's missing-pool reports on, Metal's validation
// switches as `metalEnv` gives them, and the rest of this process's environment. Returns its output.
std::string runChild(std::vector<std::string> metalEnv, std::string filter, int& status) {
    char path[4096];
    uint32_t size = sizeof path;
    if (_NSGetExecutablePath(path, &size) != 0) return "no executable path";
    std::vector<std::string> env = std::move(metalEnv);
    env.emplace_back("OBJC_DEBUG_MISSING_POOLS=YES");
    for (char** e = environ; *e; ++e) {
        const std::string_view v = *e;
        if (!v.starts_with("OBJC_DEBUG_MISSING_POOLS=") && !v.starts_with("MTL_DEBUG_LAYER") &&
            !v.starts_with("MTL_SHADER_VALIDATION") && !v.starts_with("GTEST_"))
            env.emplace_back(v);
    }
    std::vector<char*> envp;
    for (std::string& e : env) envp.push_back(e.data());
    envp.push_back(nullptr);
    filter = "--gtest_filter=" + filter;
    char* argv[] = {path, filter.data(), nullptr};
    int out[2];
    if (pipe(out) != 0) return "no pipe";
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, out[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, out[1], STDERR_FILENO);
    posix_spawn_file_actions_addclose(&actions, out[0]);
    pid_t pid = 0;
    const int spawned = posix_spawn(&pid, path, &actions, nullptr, argv, envp.data());
    posix_spawn_file_actions_destroy(&actions);
    close(out[1]);
    std::string output;
    if (spawned == 0) {
        char buf[4096];
        for (ssize_t n; (n = read(out[0], buf, sizeof buf)) > 0;) output.append(buf, size_t(n));
    } else {
        output = std::string("posix_spawn: ") + std::strerror(spawned);
    }
    close(out[0]);
    status = -1;
    if (spawned == 0) waitpid(pid, &status, 0);
    return output;
}

TEST_F(MetalPools, NoThreadMissesAPool) {
    dev_.reset();  // each child makes its own
    // Any report fails. As the renderer runs the check is exact: the one source of Metal's own, a device destroyed while
    // Metal's completion and submission blocks still hold its queue, allocators or residency set and so release them
    // last on their threads, is gone since the device waits for those releases (MtlDev::awaitMetalsReleases).
    // Under the debug layer the device holds the tools wrappers, and that wait cannot see Metal's holds behind them, so
    // the two teardowns that leave Metal the most to release still report there under load: com.Metal4.CompletionQueue
    // disposing a completion block that frees a command allocator (IOGPUMetalResourcePool purge -> IOGPUMetalResource
    // dealloc), and the completion or submission queue freeing the command queue, whose residency set frees its buffers
    // and textures. Those are Metal disposing objects behind the wrappers, not the backend's pools, so the two cases
    // that abandon a recording are left out of the debug-layer run rather than retried (at load two reporting runs in a
    // row are common, and a retry would be a flake in the gate).
    struct Run {
        const char* name;
        std::vector<std::string> metalEnv;
        const char* filter;
        uint32_t tests;
    };
    const Run runs[] = {
        {"as the renderer runs", {}, "MetalPools.FramesDoNotGrow:MetalPoolNesting.*", 5},
        {"under the debug layer", {"MTL_DEBUG_LAYER=1"},
         "MetalPools.FramesDoNotGrow:MetalPoolNesting.*:-MetalPoolNesting.RecordingAbandonedAtDestruction:"
         "MetalPoolNesting.AnOpenPassIsAbandonedAtDestruction",
         3},
    };
    auto reports = [](const std::string& output) {
        return output.find("MISSING POOLS") != std::string::npos ||
               output.find("autoreleased with no pool in place") != std::string::npos;
    };
    for (const Run& r : runs) {
        int status = 0;
        const std::string output = runChild(r.metalEnv, r.filter, status);
        const std::string shown = output.substr(0, 4000);  // a failure's first reports
        EXPECT_FALSE(reports(output)) << r.name << ":\n" << shown;
        EXPECT_NE(output.find("[  PASSED  ] " + std::to_string(r.tests) + " tests"), std::string::npos)
            << r.name << ": the child did not pass:\n" << shown;
        EXPECT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0) << r.name << ": exit status " << status;
    }
}

}  // namespace
