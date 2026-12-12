// The state machines of gpu.h (recording, frame, product, resident range, surface, outcome propagation, error
// attribution, admission and release against a budget), driven through the trace device, which records what it is
// given and runs nothing. The test plays the GPU: it completes submissions in order with the outcome it chooses.
#include "palladion/gpu/trace.h"

#include "../src/core.h"
#include "builder.h"

#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <chrono>
#include <mutex>
#include <random>
#include <cstdlib>
#include <functional>
#include <cstring>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace palladion::gpu {
namespace {

using namespace testing;
using trace::TraceDevice;

constexpr uint64_t KiB = 1024;

struct Fixture {
    std::unique_ptr<TraceDevice> t;
    ~Fixture() {
        // What a case leaves undelivered, deliberately or at a failed assertion, completes cleanly here, so the device
        // closes as the contract asks (gpu.h, Device). The case's recordings went before (declared after this).
        t->completeAll();
        EXPECT_EQ(t->badFrees(), 0u) << "the core freed an allocation that was not alive";
        EXPECT_EQ(t->lifetimeViolations(), 0u) << t->lastLifetimeViolation();
        EXPECT_EQ(detail::budgetUnderruns(t->device()), 0u) << "a budget was credited past what it had charged";
    }
    explicit Fixture(DeviceClass c = DeviceClass::VulkanCore, DeviceOptions o = {}) {
        if (!o.budgets.frame) o.budgets.frame = 64 * KiB;
        if (!o.budgets.resident) o.budgets.resident = 64 * KiB;
        if (!o.budgets.derived) o.budgets.derived = 64 * KiB;
        if (!o.budgets.surface) o.budgets.surface = 64 * KiB;
        t = TraceDevice::create(c, o);
    }
    Device& d() { return t->device(); }
    std::shared_ptr<Frame> admit(uint64_t scratch = 8 * KiB, uint64_t stream = 0, uint64_t readback = 0,
                                 uint64_t textures = 0, std::vector<std::shared_ptr<Surface>> surfaces = {}) {
        Reservation r;
        r.scratch = scratch, r.stream = stream, r.readback = readback, r.textures = textures, r.surfaces = surfaces;
        Admission a = d().admit(d().frameBudget(), r);
        EXPECT_TRUE(a.frame) << a.what;
        return a.frame;
    }
    // Records every list of `r` (compute, copy, fill, hand-off and timestamp passes; render passes with attachments
    // as their uses say) and ends them.
    static bool recordAll(Recording& r, const PassGraph& g) {
        bool ok = true;
        for (uint32_t l = 0; l < g.lists.size(); ++l) {
            List* list = r.list(l);
            for (uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount; ++p) {
                const PassDecl& pd = g.passes[p];
                switch (pd.kind) {
                    case PassKind::Compute: {
                        PassEncoder* e = list->compute(p);
                        if (!e) return false;
                        e->end();
                        break;
                    }
                    case PassKind::Native: {
                        PassEncoder* e = list->native(p);
                        if (!e) return false;
                        e->end();
                        break;
                    }
                    case PassKind::Render: {
                        std::vector<Attachment> atts;
                        for (uint32_t i = 0; i < pd.useCount; ++i) {
                            const UseDecl& u = g.uses[pd.firstUse + i];
                            if (!(u.stages & (kStageColorTarget | kStageDepthTarget))) continue;
                            Attachment a;
                            a.use = i, a.load = u.access != Access::Write, a.store = u.access != Access::Read;
                            atts.push_back(a);
                        }
                        PassEncoder* e = list->render(p, atts);
                        if (!e) return false;
                        e->end();
                        break;
                    }
                    case PassKind::Copy: ok &= list->copy(p, 0, 0, 16); break;
                    case PassKind::Fill: ok &= list->fill(p, 0, 16, 7); break;
                    case PassKind::HandOff: ok &= list->handOff(p); break;
                    case PassKind::Timestamp: ok &= list->timestamp(p); break;
                }
                if (!ok) return false;
            }
            ok &= list->end();
        }
        return ok;
    }
    std::shared_ptr<Recording> record(const std::shared_ptr<Frame>& f, const PassGraph& g, const Bindings& b = {},
                                      bool lists = true) {
        auto r = d().record(f, g, b);
        if (lists && r->state() == RecordingState::Recording) EXPECT_TRUE(recordAll(*r, g)) << r->refusal();
        return r;
    }
    Serial submit(const std::shared_ptr<Recording>& r, uint32_t seg) {
        SegmentRef s{r, seg};
        return d().submit({&s, 1});
    }
    Serial submitAll(const std::shared_ptr<Recording>& r) {
        Serial last = 0;
        for (uint32_t s = 0; s < r->segments(); ++s) last = submit(r, s);
        return last;
    }
};

std::string outcomes(const std::vector<std::pair<uint32_t, Outcome>>& v) {
    std::string s;
    for (auto& [seg, o] : v) s += std::to_string(seg) + ":" + outcomeName(o) + " ";
    return s;
}

// ---- Classes, facts, modules ----------------------------------------------------------------------------------------

TEST(Device, ReportsItsClassAndFacts) {
    for (DeviceClass c : {DeviceClass::AppleTile, DeviceClass::VulkanCore}) {
        Fixture f(c);
        EXPECT_EQ(f.d().deviceClass(), c);
        EXPECT_EQ(classOf(f.d().facts()), c);
    }
    EXPECT_STREQ(className(DeviceClass::AppleTile), "apple_tile");
    EXPECT_STREQ(className(DeviceClass::VulkanCore), "vulkan_core");
    EXPECT_EQ(uint32_t(DeviceClass::AppleTile), 1u);
    EXPECT_EQ(uint32_t(DeviceClass::VulkanCore), 2u);
    EXPECT_EQ(classNamed("vulkan_core"), DeviceClass::VulkanCore);
    DeviceFacts f;  // a device that meets neither class does not open
    f.backend = Backend::Vulkan, f.apiVersion = (1u << 22) | (2u << 12), f.requiredFeatures = true;
    EXPECT_FALSE(classOf(f));
    f.backend = Backend::Metal, f.appleGpu = true, f.appleFamily = 6;
    EXPECT_FALSE(classOf(f));
}

TEST(Device, APipelineCarriesItsModulesMarks) {
    Fixture f;
    auto marked = f.d().computePipeline({trace::module("k", true, true), "main", "k"});
    auto plain = f.d().computePipeline({trace::module("p"), "main", "p"});
    ASSERT_TRUE(marked && plain);
    EXPECT_TRUE(marked->noContract());
    EXPECT_TRUE(marked->mutationSafe());
    EXPECT_FALSE(plain->noContract());
    EXPECT_FALSE(plain->mutationSafe());
    EXPECT_EQ(marked->module().id, "k");
}

TEST(Device, AMutatedDeviceIsMadeOnlyUnderTheBatterysVariable) {
    DeviceOptions o;
    o.mutation = Mutation::InList;
    unsetenv("PALLADION_GPU_MUTATIONS");
    EXPECT_FALSE(TraceDevice::create(DeviceClass::VulkanCore, o));
    setenv("PALLADION_GPU_MUTATIONS", "1", 1);
    EXPECT_TRUE(TraceDevice::create(DeviceClass::VulkanCore, o));
    unsetenv("PALLADION_GPU_MUTATIONS");
}

TEST(Device, AMutatedAppleDeviceRefusesAnUnmarkedModuleAndGpuWrittenIndirectArguments) {
    setenv("PALLADION_GPU_MUTATIONS", "1", 1);
    DeviceOptions o;
    o.mutation = Mutation::InList;
    Fixture apple(DeviceClass::AppleTile, o), vk(DeviceClass::VulkanCore, o);
    unsetenv("PALLADION_GPU_MUTATIONS");
    EXPECT_FALSE(apple.d().computePipeline({trace::module("plain"), "main", "plain"}));
    EXPECT_EQ(apple.d().errorCount(), 1u);
    EXPECT_TRUE(apple.d().computePipeline({trace::module("safe", false, true), "main", "safe"}));
    EXPECT_TRUE(vk.d().computePipeline({trace::module("plain"), "main", "plain"}));
    // Indirect arguments a pass wrote: refused on the Apple device, taken on the Vulkan one; a Stream slot's on both.
    Builder b;
    const uint32_t args = b.scratch(), out = b.scratch();
    b.compute({{args, W, kStageCompute}});
    b.compute({{args, R, kStageIndirect}, {out, W, kStageCompute}});
    Builder s;
    const uint32_t sargs = s.stream(256, 5), sout = s.scratch();
    s.compute({{sargs, R, kStageIndirect}, {sout, W, kStageCompute}});
    auto fa = apple.admit(8 * KiB, 1 * KiB);
    EXPECT_EQ(apple.d().record(fa, b.build())->state(), RecordingState::Refused);
    ASSERT_FALSE(fa->stream(5, 256).empty());
    EXPECT_EQ(apple.d().record(fa, s.build())->state(), RecordingState::Recording);
    auto fv = vk.admit();
    EXPECT_EQ(vk.d().record(fv, b.build())->state(), RecordingState::Recording);
}

// A Native pass records commands no module mark covers, so on a mutated Apple device it is refused unless its
// recording call declares them mutation-safe; elsewhere, and on an unmutated device, it is taken either way.
TEST(Device, AMutatedAppleDeviceRefusesANativePassNotDeclaredMutationSafe) {
    setenv("PALLADION_GPU_MUTATIONS", "1", 1);
    DeviceOptions o;
    o.mutation = Mutation::InList;
    Fixture apple(DeviceClass::AppleTile, o), vk(DeviceClass::VulkanCore, o);
    unsetenv("PALLADION_GPU_MUTATIONS");
    Fixture plain(DeviceClass::AppleTile);
    Builder b;
    const uint32_t s = b.scratch();
    b.pass(PassKind::Native, {{s, W, kStageCompute}});
    const PassGraph g = b.build();
    auto run = [&](Fixture& f, NativeSafety safety) {
        auto r = f.d().record(f.admit(), g);
        PassEncoder* e = r->list(0)->native(0, safety);
        if (e) e->end();
        return std::pair{e != nullptr, r->refusal()};
    };
    const auto [undeclared, why] = run(apple, NativeSafety::Undeclared);
    EXPECT_FALSE(undeclared);
    EXPECT_NE(why.find("not declared mutation-safe"), std::string::npos) << why;
    EXPECT_EQ(apple.d().errorCount(), 1u);
    EXPECT_TRUE(run(apple, NativeSafety::MutationSafe).first);
    EXPECT_TRUE(run(vk, NativeSafety::Undeclared).first);
    EXPECT_TRUE(run(plain, NativeSafety::Undeclared).first);
}

// A timestamp whose bracket's check waits (Metal, past the queued wait's hold) reads kTimestampNotYet, and is asked
// again: it then reads its value, or none once the check refused it.
TEST(Device, ATimestampNotYetCheckedIsAskedAgain) {
    for (bool refused : {false, true}) {
        Fixture f;
        Builder b;
        b.timestamp();
        const PassGraph g = b.build();
        auto r = f.d().record(f.admit(), g);
        ASSERT_TRUE(r->list(0)->timestamp(0) && r->list(0)->end());
        const SegmentRef ref{r, 0};
        const Serial s = f.d().submit({&ref, 1});
        EXPECT_FALSE(r->timestamp(0)) << "before its segment completed";
        f.t->timestampChecks(true);
        f.t->complete(s);
        EXPECT_EQ(r->timestamp(0), kTimestampNotYet);
        EXPECT_EQ(r->timestamp(0), kTimestampNotYet) << "still waiting";
        f.t->timestampChecks(false, refused);
        if (refused) EXPECT_FALSE(r->timestamp(0));
        else EXPECT_EQ(r->timestamp(0), (s << 20) + 1);
    }
}

// ---- Validation and the four binding checks -------------------------------------------------------------------------

TEST(Record, RefusesAGraphThatBreaksARuleNamingIt) {
    Fixture f;
    auto frame = f.admit();
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, R, kStageCompute}});
    GraphLabels labels{{"pool"}, {"build"}};
    auto r = f.d().record(frame, b.build(), {}, labels);
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("rule 3"), std::string::npos) << r->refusal();
    EXPECT_NE(r->refusal().find("'pool'"), std::string::npos) << r->refusal();
    Completion done;
    r->onDone([&](const Completion& c) { done = c; });
    EXPECT_EQ(done.errors, 1u) << "a counted error, delivered by onDone since nothing was submitted";
    EXPECT_EQ(f.d().errorCount(), 1u);
}

TEST(Record, BindingsAreInjective) {
    Fixture f;
    auto frame = f.admit();
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
    Builder b;
    const uint32_t x = b.product(true), y = b.product(true);
    b.compute({{x, W, kStageCompute}, {y, W, kStageCompute}});
    Bindings bind{{{p, 0, nullptr, 0}, {p, 0, nullptr, 0}}};
    auto r = f.d().record(frame, b.build(), bind);
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("two slots are bound to component 0"), std::string::npos) << r->refusal();
    // Two planes of one surface likewise.
    auto planes = f.t->surface({PlaneDesc{SlotKind::Texture, 0, {Format::R8Unorm, 16, 16, 1, 1, 1, kTexStorage | kTexColorTarget}}}, "s");
    auto sframe = f.admit(1 * KiB, 0, 0, 0, {planes});
    Builder c;
    const uint32_t s1 = c.surface(), s2 = c.surface();
    c.compute({{s1, W, kStageCompute}, {s2, W, kStageCompute}});
    c.handOff({s1, s2});
    Bindings sb{{{nullptr, 0, planes, 0}, {nullptr, 0, planes, 0}}};
    auto r2 = f.d().record(sframe, c.build(), sb);
    EXPECT_EQ(r2->state(), RecordingState::Refused);
    EXPECT_NE(r2->refusal().find("two slots are bound to plane 0"), std::string::npos) << "[" << r2->refusal() << "]";
}

TEST(Record, ACarriedKeyIsOneThePreviousRecordingKeptAtTheSameSize) {
    Fixture f;
    auto frame = f.admit();
    Builder first;
    const uint32_t k = first.scratch(256, 9);
    first.slot(k).kept = true;
    first.compute({{k, W, kStageCompute}});
    auto r1 = f.record(frame, first.build());
    Builder wrongKey;
    const uint32_t a = wrongKey.scratch(256, 8);
    wrongKey.slot(a).carried = true;
    wrongKey.compute({{a, R, kStageCompute}, {wrongKey.scratch(256, 1), W, kStageCompute}});
    auto r2 = f.d().record(frame, wrongKey.build());
    EXPECT_EQ(r2->state(), RecordingState::Refused);
    EXPECT_NE(r2->refusal().find("key 8 is not kept"), std::string::npos) << r2->refusal();
    Builder wrongSize;
    const uint32_t c = wrongSize.scratch(512, 9);
    wrongSize.slot(c).carried = true;
    wrongSize.compute({{c, R, kStageCompute}});
    auto r3 = f.d().record(frame, wrongSize.build());
    EXPECT_EQ(r3->state(), RecordingState::Refused);
    EXPECT_NE(r3->refusal().find("another size"), std::string::npos) << r3->refusal();
}

TEST(Record, AProductSlotMatchesItsComponentAndAProducedOneHasNoProducer) {
    Fixture f;
    auto frame = f.admit();
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 512, {}, "a"}}, "p");
    Builder reader;
    const uint32_t x = reader.product(false, 256);
    reader.compute({{x, R, kStageCompute}, {reader.scratch(), W, kStageCompute}});
    auto r = f.d().record(frame, reader.build(), Bindings{{{p, 0, nullptr, 0}}});
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("does not match component 0"), std::string::npos) << r->refusal();
    Builder producer;
    const uint32_t y = producer.product(true, 512);
    producer.compute({{y, W, kStageCompute}});
    auto r1 = f.record(frame, producer.build(), Bindings{{{p, 0, nullptr, 0}}});
    EXPECT_EQ(r1->state(), RecordingState::Recording);
    auto r2 = f.d().record(frame, producer.build(), Bindings{{{p, 0, nullptr, 0}}});
    EXPECT_EQ(r2->state(), RecordingState::Refused) << "a second producer";
    EXPECT_NE(r2->refusal().find("already has a producer"), std::string::npos) << r2->refusal();
}

TEST(Record, EveryPlaneOfASurfaceIsNamedByTheSameHandOff) {
    Fixture f;
    const PlaneDesc y{SlotKind::Texture, 0, {Format::R8Unorm, 16, 16, 1, 1, 1, kTexStorage | kTexColorTarget}};
    const PlaneDesc uv{SlotKind::Texture, 0, {Format::RG8Unorm, 8, 8, 1, 1, 1, kTexStorage | kTexColorTarget}};
    auto s = f.t->surface({y, uv}, "nv12");
    auto frame = f.admit(1 * KiB, 0, 0, 0, {s});
    Builder b;
    const uint32_t py = b.surface(Format::R8Unorm), puv = b.surface(Format::RG8Unorm, 8, 8);
    b.compute({{py, W, kStageCompute}, {puv, W, kStageCompute}});
    b.handOff({py});
    b.handOff({puv});
    auto r = f.d().record(frame, b.build(), Bindings{{{nullptr, 0, s, 0}, {nullptr, 0, s, 1}}});
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("different hand-offs"), std::string::npos) << "[" << r->refusal() << "]";
    Builder one;
    const uint32_t only = one.surface(Format::R8Unorm);
    one.compute({{only, W, kStageCompute}});
    one.handOff({only});
    auto r2 = f.d().record(frame, one.build(), Bindings{{{nullptr, 0, s, 0}}});
    EXPECT_EQ(r2->state(), RecordingState::Refused) << "plane 1 unbound";
    EXPECT_NE(r2->refusal().find("plane 1"), std::string::npos) << r2->refusal();
}

TEST(Record, KeysAreUniqueInAGraph) {
    Fixture f;
    auto frame = f.admit();
    Builder b;
    const uint32_t a = b.scratch(256, 3), c = b.scratch(256, 3);
    b.compute({{a, W, kStageCompute}, {c, W, kStageCompute}});
    EXPECT_EQ(validate(b.build()), "") << "validate reads no key";
    auto r = f.d().record(frame, b.build());
    EXPECT_EQ(r->state(), RecordingState::Refused);
}

// ---- Recording ------------------------------------------------------------------------------------------------------

TEST(Recording, PassesOpenInGraphOrderAndAsDeclared) {
    Fixture f;
    auto frame = f.admit();
    Builder b;
    const uint32_t s = b.scratch(), t = b.texture();
    b.compute({{s, W, kStageCompute}});
    b.render({{t, W, kStageColorTarget}});
    const PassGraph g = b.build();
    auto r = f.d().record(frame, g);
    EXPECT_FALSE(r->list(0)->compute(1)) << "out of order";
    EXPECT_EQ(r->state(), RecordingState::Refused);
    auto r2 = f.d().record(frame, g);
    ASSERT_TRUE(r2->list(0)->compute(0));
    r2->list(0)->compute(0);  // a pass is open
    EXPECT_EQ(r2->state(), RecordingState::Refused);
    auto r3 = f.d().record(frame, g);
    r3->list(0)->compute(0)->end();
    Attachment load;
    load.use = 0, load.load = true;
    EXPECT_FALSE(r3->list(0)->render(1, {&load, 1})) << "an attachment loaded where its use says Write";
    EXPECT_NE(r3->refusal().find("loads where its use is a Write"), std::string::npos) << r3->refusal();
}

TEST(Recording, AnAddressIsHandedOutOnlyByADeclaredUse) {
    Fixture f;
    auto frame = f.admit();
    Builder b;
    const uint32_t s = b.scratch(), t = b.texture(kTexStorage);
    b.compute({{s, W, kStageCompute}, {t, W, kStageCompute}});
    b.compute({{t, R, kStageCompute}}, kPassNoAddress);
    auto r = f.d().record(frame, b.build());
    PassEncoder* e = r->list(0)->compute(0);
    ASSERT_TRUE(e);
    EXPECT_NE(e->address(0), 0u);
    EXPECT_EQ(e->address(1), 0u) << "a texture has a handle";
    EXPECT_NE(e->handle(1), 0u);
    EXPECT_EQ(e->address(2), 0u) << "no such use";
    const Location loc = e->location(0);
    EXPECT_EQ(e->address(0), (loc.buffer << 32) + loc.offset) << "address == gpuAddress(buffer) + offset";
    e->end();
    PassEncoder* k = r->list(0)->compute(1);
    ASSERT_TRUE(k);
    EXPECT_NE(k->handle(0), 0u);
    k->end();
    EXPECT_TRUE(r->list(0)->end());
}

TEST(Recording, APushedBlockIsAtMost128Bytes) {
    Fixture f;
    auto frame = f.admit();
    auto pipe = f.d().computePipeline({trace::module("k"), "main", "k"});
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, W, kStageCompute}});
    auto r = f.d().record(frame, b.build());
    PassEncoder* e = r->list(0)->compute(0);
    uint8_t push[129] = {};
    e->dispatch(pipe.get(), push, 128, 1);
    EXPECT_EQ(r->state(), RecordingState::Recording);
    e->dispatch(pipe.get(), push, 129, 1);
    EXPECT_EQ(r->state(), RecordingState::Refused);
}

// A direct dispatch past the device's groups per dimension is refused by name (DeviceFacts::limits.maxDispatch; the
// trace device's is 65535, lavapipe's too), on any backend, where the API alone would leave it undefined.
TEST(Recording, ADispatchPastTheDevicesGroupLimitIsRefused) {
    Fixture f;
    auto pipe = f.d().computePipeline({trace::module("k"), "main", "k"});
    ASSERT_EQ(f.d().facts().limits.maxDispatch[1], 65535u);
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, W, kStageCompute}});
    const PassGraph g = b.build();
    const uint8_t push[16] = {};
    // An Apple class reports no tighter limit than Metal's own (kMetalMaxDispatch): 65,536 groups are recorded.
    {
        Fixture apple(DeviceClass::AppleTile);
        auto p = apple.d().computePipeline({trace::module("k"), "main", "k"});
        ASSERT_EQ(apple.d().facts().limits.maxDispatch[0], kMetalMaxDispatch);
        auto r = apple.d().record(apple.admit(), g);
        PassEncoder* e = r->list(0)->compute(0);
        ASSERT_TRUE(e);
        e->dispatch(p.get(), push, 16, 65536, 65536);
        EXPECT_EQ(r->refusal(), "") << "the Metal path at 65,536 groups";
    }
    for (const std::array<uint32_t, 3> at : {std::array<uint32_t, 3>{65535, 65535, 65535}, {65536, 1, 1}, {1, 65536, 1},
                                             {1, 1, 65536}}) {
        auto r = f.d().record(f.admit(), g);
        PassEncoder* e = r->list(0)->compute(0);
        ASSERT_TRUE(e);
        e->dispatch(pipe.get(), push, 16, at[0], at[1], at[2]);
        if (at[0] == 65535 && at[1] == 65535) {
            EXPECT_EQ(r->refusal(), "");
            continue;
        }
        EXPECT_NE(r->refusal().find("dispatch: pass 0: 65536 groups in dimension"), std::string::npos) << r->refusal();
    }
}

// The bump helper's record-time check (gpu.h, the bump helper; residues 31 and 35): an unguarded pool's dispatches add
// their threads x largest request to the pool's load across the recording, and the one that takes capacity + load to
// 2^32 is refused, naming the pass and the pool; a guarded pool's check is capacity + kBumpInFlight x largest request,
// at its declaration. What a declaration alone shows wrong is refused at once.
TEST(Recording, ABumpPoolWhoseCounterCouldWrapIsRefusedByName) {
    Fixture f;
    auto pipe = f.d().computePipeline({trace::module("k"), "main", "k"});  // 64 threads a group
    ASSERT_EQ(pipe->groupThreads(), 64u);
    Builder b;
    const uint32_t pool = b.scratch(64), args = b.scratch(16), tex = b.texture();
    b.fill(pool);                                                         // 0
    b.fill(args);                                                         // 1
    b.compute({{pool, RW, kStageCompute}, {args, R, kStageIndirect}});    // 2
    b.compute({{pool, RW, kStageCompute}});                               // 3
    b.render({{pool, RW, kStageFragment}, {tex, W, kStageColorTarget}});  // 4
    b.lists({0, 3, 4});
    const PassGraph g = b.build();
    constexpr uint32_t kTop = 0xFFFFFFFFu;
    // Runs `body` on pass `pass` of a fresh recording (the earlier passes recorded, the compute ones by `before`); the
    // refusal.
    auto run = [&](uint32_t pass, const std::function<void(PassEncoder&)>& body,
                   const std::function<void(PassEncoder&)>& before = {}) {
        auto r = f.d().record(f.admit(), g);
        for (uint32_t p = 0; p <= pass && r->state() == RecordingState::Recording; ++p) {
            List& l = *r->list(p < 3 ? 0 : p - 2);
            if (p < 2) {
                l.fill(p, 0, p == 0 ? 64 : 16, 0);
                continue;
            }
            PassEncoder* e = p == 4 ? l.render(p, std::array{Attachment{.use = 1}}) : l.compute(p);
            if (!e) break;
            if (p == pass) body(*e);
            else if (before) before(*e);
            e->end();
        }
        return r->refusal();
    };
    const uint8_t push[16] = {};
    // Within the bound: 4096 threads of 5 words over a capacity of 1000.
    EXPECT_EQ(run(2, [&](PassEncoder& e) {
                  e.bump({.use = 0, .capacity = 1000, .maxRequest = 5});
                  e.dispatch(pipe.get(), push, 16, 64);
              }),
              "");
    // Over it: 64 threads of 5 words with 99 words of room.
    std::string why = run(2, [&](PassEncoder& e) {
        e.bump({.use = 0, .capacity = kTop - 99, .maxRequest = 5});
        e.dispatch(pipe.get(), push, 16, 1);
    });
    EXPECT_NE(why.find("dispatch: pass 2: the pool in slot 0 at offset 0"), std::string::npos) << why;
    EXPECT_NE(why.find("could wrap"), std::string::npos) << why;
    // Dispatches add up, in one pass and across passes: 2^30 threads of one word over a capacity of 2^31, twice.
    const uint32_t half = 1u << 31, groups30 = 1u << 12;  // 2^12 x 2^12 groups of 64
    EXPECT_EQ(run(2, [&](PassEncoder& e) {
                  e.bump({.use = 0, .capacity = half, .maxRequest = 1});
                  e.dispatch(pipe.get(), push, 16, groups30, groups30);
              }),
              "");
    why = run(2, [&](PassEncoder& e) {
        e.bump({.use = 0, .capacity = half, .maxRequest = 1});
        e.dispatch(pipe.get(), push, 16, groups30, groups30);
        e.dispatch(pipe.get(), push, 16, groups30, groups30);
    });
    EXPECT_NE(why.find("could wrap"), std::string::npos) << why;
    why = run(
        3,
        [&](PassEncoder& e) {
            e.bump({.use = 0, .capacity = half, .maxRequest = 1});
            e.dispatch(pipe.get(), push, 16, groups30, groups30);
        },
        [&](PassEncoder& e) {
            e.bump({.use = 0, .capacity = half, .maxRequest = 1});
            e.dispatch(pipe.get(), push, 16, groups30, groups30);
        });
    EXPECT_NE(why.find("dispatch: pass 3: the pool in slot 0"), std::string::npos) << "named by the pass that "
                                                                                        "passed the bound: " << why;
    // An indirect dispatch declares its maximum, and is counted by it.
    why = run(2, [&](PassEncoder& e) {
        e.bump({.use = 0, .capacity = 1000, .maxRequest = 5});
        e.dispatchIndirect(pipe.get(), push, 16, 1, 0);
    });
    EXPECT_NE(why.find("declares no maximum thread count"), std::string::npos) << why;
    EXPECT_EQ(run(2, [&](PassEncoder& e) {
                  e.bump({.use = 0, .capacity = 1000, .maxRequest = 5, .maxThreads = 1u << 20});
                  e.dispatchIndirect(pipe.get(), push, 16, 1, 0);
              }),
              "");
    why = run(2, [&](PassEncoder& e) {
        e.bump({.use = 0, .capacity = kTop - 99, .maxRequest = 5, .maxThreads = 20});
        e.dispatchIndirect(pipe.get(), push, 16, 1, 0);
    });
    EXPECT_NE(why.find("could wrap"), std::string::npos) << why;
    // What a declaration alone shows wrong.
    why = run(4, [&](PassEncoder& e) { e.bump({.use = 0, .capacity = 1000, .maxRequest = 5}); });
    EXPECT_NE(why.find("bump: pass 4: an unguarded pool whose use is not at kStageCompute alone"), std::string::npos)
        << why;
    why = run(2, [&](PassEncoder& e) { e.bump({.use = 1, .capacity = 1000, .maxRequest = 5}); });
    EXPECT_NE(why.find("not ReadWrite"), std::string::npos) << why;
    for (uint64_t at : {uint64_t(52), uint64_t(56), uint64_t(64), uint64_t(68), UINT64_MAX - 3}) {
        why = run(2, [&](PassEncoder& e) { e.bump({.use = 0, .offset = at, .capacity = 1000, .maxRequest = 5}); });
        EXPECT_NE(why.find("does not lie in its slot"), std::string::npos) << "offset " << at << ": " << why;
    }
    EXPECT_EQ(run(2, [&](PassEncoder& e) { e.bump({.use = 0, .offset = 48, .capacity = 1000, .maxRequest = 5}); }),
              "")
        << "the slot's last 16 bytes";
    why = run(2, [&](PassEncoder& e) { e.bump({.use = 0, .capacity = 1000, .maxRequest = 0}); });
    EXPECT_NE(why.find("a largest request of 0 words"), std::string::npos) << why;
    why = run(
        3, [&](PassEncoder& e) { e.bump({.use = 0, .capacity = 2000, .maxRequest = 5}); },
        [&](PassEncoder& e) { e.bump({.use = 0, .capacity = 1000, .maxRequest = 5}); });
    EXPECT_NE(why.find("declared with another capacity"), std::string::npos) << why;
    why = run(
        3, [&](PassEncoder& e) { e.bump({.use = 0, .capacity = 1000, .maxRequest = 5, .form = BumpForm::Guarded}); },
        [&](PassEncoder& e) { e.bump({.use = 0, .capacity = 1000, .maxRequest = 5}); });
    EXPECT_NE(why.find("declared with another capacity or form"), std::string::npos) << why;
    // Kernels sharing a pool may differ in what their demand is (the pool's LowerBound when any is).
    EXPECT_EQ(run(
                  3,
                  [&](PassEncoder& e) {
                      e.bump({.use = 0, .capacity = 1000, .maxRequest = 5, .demand = BumpDemand::LowerBound});
                  },
                  [&](PassEncoder& e) { e.bump({.use = 0, .capacity = 1000, .maxRequest = 5}); }),
              "");
    // A guarded pool, at a fragment stage too: capacity + 2^24 x largest request < 2^32, whatever the threads.
    EXPECT_EQ(run(4, [&](PassEncoder& e) {
                  e.bump({.use = 0, .capacity = 1000, .maxRequest = 255, .form = BumpForm::Guarded});
                  e.draw(pipe.get(), push, 16, 3, 1u << 30);
              }),
              "");
    why = run(4, [&](PassEncoder& e) {
        e.bump({.use = 0, .capacity = 1000, .maxRequest = 256, .form = BumpForm::Guarded});
    });
    EXPECT_NE(why.find("bump: pass 4: a guarded pool of capacity 1000"), std::string::npos) << why;
    EXPECT_EQ(run(2, [&](PassEncoder& e) {
                  e.bump({.use = 0, .capacity = 1000, .maxRequest = 5, .form = BumpForm::Guarded});
                  e.dispatchIndirect(pipe.get(), push, 16, 1, 0);  // no maximum: a guarded pool counts no threads
              }),
              "");
}

// An unguarded pool's load is counted per recording, from a header the graph writes whole: a pool bumped across
// recordings bumps by the guarded form, so an unguarded pool in a carried slot is refused by name, with that way out,
// whatever writes it; in any other slot an earlier fill or copy of the graph writes the header's 16 bytes, checked
// once every earlier pass is recorded (at the latest, when the pool's segment is submitted). A guarded pool's check
// rests on no load, so it may live in a carried slot as it is.
TEST(Recording, AnUnguardedPoolsHeaderIsWrittenWholeByAnEarlierFillOrCopyAndNeverCarried) {
    // Carried: refused even when a covering fill precedes it; the guarded form accepted either way.
    Builder first;
    const uint32_t k = first.scratch(64, 9);
    first.slot(k).kept = true;
    first.compute({{k, W, kStageCompute}});
    for (bool write : {false, true})
        for (BumpForm form : {BumpForm::Unguarded, BumpForm::Guarded}) {
            Fixture f;
            auto frame = f.admit();
            auto r1 = f.record(frame, first.build());
            ASSERT_EQ(r1->refusal(), "");
            Builder b;
            const uint32_t c = b.scratch(64, 9);
            b.slot(c).carried = true;
            if (write) b.fill(c);
            const uint32_t pass = b.compute({{c, RW, kStageCompute}});
            auto r = f.d().record(frame, b.build());
            ASSERT_EQ(r->refusal(), "");
            if (write) ASSERT_TRUE(r->list(0)->fill(0, 0, 64, 0));
            PassEncoder* e = r->list(0)->compute(pass);
            ASSERT_TRUE(e);
            e->bump({.use = 0, .capacity = 1000, .maxRequest = 5, .form = form});
            e->end();
            if (form == BumpForm::Unguarded) {
                const std::string why = r->refusal();
                EXPECT_NE(why.find("bump: pass " + std::to_string(pass) + ": an unguarded pool in carried slot"),
                          std::string::npos)
                    << why;
                EXPECT_NE(why.find("the guarded form"), std::string::npos) << "names the way out: " << why;
            } else {
                EXPECT_EQ(r->refusal(), "") << (write ? "written first" : "guarded, not written");
            }
            r->drop();
        }
    // Not carried: the fill before the bump covers its header or not; in its own list, recorded after the bump's, it
    // is judged at submit. Pass 0 fills the 64-byte slot from `from` for `bytes`; pass 1 bumps the header at 0 (list
    // 1 when `lists`).
    struct Case {
        uint64_t from, bytes;
        bool lists;
        bool ok;
    };
    for (const Case c : {Case{16, 48, false, false}, Case{0, 64, false, true}, Case{0, 16, false, true},
                         Case{4, 16, false, false}, Case{16, 48, true, false}, Case{0, 64, true, true}}) {
        Fixture f;
        Builder b;
        const uint32_t pool = b.scratch(64);
        b.fill(pool);
        b.compute({{pool, RW, kStageCompute}});
        if (c.lists) b.lists({1});
        auto r = f.d().record(f.admit(), b.build());
        auto bump = [&] {
            PassEncoder* e = r->list(c.lists ? 1 : 0)->compute(1);
            ASSERT_TRUE(e);
            e->bump({.use = 0, .capacity = 1000, .maxRequest = 5});
            e->end();
        };
        if (c.lists) bump();  // before the fill is recorded
        ASSERT_TRUE(r->list(0)->fill(0, c.from, c.bytes, 0));
        if (!c.lists) bump();
        for (uint32_t l = 0; l < (c.lists ? 2u : 1u); ++l) ASSERT_TRUE(r->list(l)->end()) << r->refusal();
        const Serial s = f.submitAll(r);
        const std::string at = "fill " + std::to_string(c.from) + "+" + std::to_string(c.bytes) +
                               (c.lists ? ", in an earlier list" : "");
        if (c.ok) {
            EXPECT_NE(s, 0u) << at << ": " << r->refusal();
        } else {
            EXPECT_EQ(s, 0u) << at;
            EXPECT_NE(r->refusal().find("pass 1: the unguarded pool in slot 0 at offset 0: no earlier fill or copy of "
                                        "the graph writes its header's 16 bytes"),
                      std::string::npos)
                << at << ": " << r->refusal();
        }
    }
}

// The header check costs nothing on a slot no unguarded pool can use: only fills and copies of a slot with a ReadWrite
// use at kStageCompute alone are tracked (SlotFacts::bumpHeader); a graph of ordinary transfers tracks none.
TEST(Recording, OnlyASlotThatCanHoldAnUnguardedHeaderTracksItsWrites) {
    Fixture f;
    Builder b;
    const uint32_t plain = b.scratch(64), dst = b.scratch(64), pool = b.scratch(64), rendered = b.scratch(64),
                   tex = b.texture();
    b.fill(plain);                                                         // 0: not a header's slot
    b.copy(plain, dst);                                                    // 1: nor this
    b.fill(pool);                                                          // 2: a header's slot (pass 4)
    b.fill(rendered);                                                      // 3: read-written at a fragment stage only
    b.compute({{pool, RW, kStageCompute}});                                // 4
    b.render({{rendered, RW, kStageFragment}, {tex, W, kStageColorTarget}});  // 5
    const PassGraph g = b.build();
    auto r = f.record(f.admit(), g);
    ASSERT_EQ(r->refusal(), "");
    EXPECT_EQ(detail::trackedByteWrites(*r), 1u) << "the fill of the slot an unguarded pool can use, alone";
}

TEST(Recording, AnUnguardedBumpPoolIsRefusedInANativePass) {
    Fixture f;
    Builder b;
    const uint32_t pool = b.scratch(64);
    b.fill(pool);
    b.pass(PassKind::Native, {{pool, RW, kStageCompute}});
    const PassGraph g = b.build();
    for (BumpForm form : {BumpForm::Unguarded, BumpForm::Guarded}) {
        auto r = f.d().record(f.admit(), g);
        ASSERT_TRUE(r->list(0)->fill(0, 0, 64, 0));
        PassEncoder* e = r->list(0)->native(1);
        ASSERT_TRUE(e);
        e->bump({.use = 0, .capacity = 1000, .maxRequest = 5, .form = form});
        e->end();
        if (form == BumpForm::Unguarded)
            EXPECT_NE(r->refusal().find("an unguarded pool in a Native pass"), std::string::npos) << r->refusal();
        else
            EXPECT_EQ(r->refusal(), "");
    }
}

// ---- Submission, completion, mark -----------------------------------------------------------------------------------

TEST(Submit, NeverBlocksCompletesInSerialOrderAndMarkFollowsEverythingBefore) {
    Fixture f;
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, W, kStageCompute}});
    const PassGraph g = b.build();
    auto f1 = f.admit(), f2 = f.admit();
    auto r1 = f.record(f1, g), r2 = f.record(f2, g);
    const Serial s1 = f.submitAll(r1), s2 = f.submitAll(r2);
    ASSERT_TRUE(s1 && s2 && s2 > s1);
    const Serial m = f.d().mark();
    std::vector<Serial> seen;
    for (Serial x : {m, s2, s1}) f.d().onComplete(x, [&](const Completion& c) { seen.push_back(c.serial); });
    EXPECT_TRUE(seen.empty());
    EXPECT_FALSE(f.t->complete(s2)) << "the oldest first";
    EXPECT_TRUE(f.t->complete(s1));
    EXPECT_EQ(seen, (std::vector<Serial>{s1}));
    EXPECT_TRUE(f.t->complete());
    EXPECT_EQ(seen, (std::vector<Serial>{s1, s2, m})) << "the mark follows everything submitted before it";
    EXPECT_EQ(f.d().finished(), m);
    EXPECT_EQ(f.d().wait(s2).outcome, Outcome::Completed);
    // A mark with nothing outstanding completes at once.
    const Serial m2 = f.d().mark();
    EXPECT_EQ(f.d().finished(), m2);
}

// Nothing a recording holds is released while one of its lists is being recorded (gpu.h, Recording): a render pass is
// open on a later segment's texture slot, on this thread, when another thread delivers the failure of an earlier
// segment. The recording stops (its later segments never run), the open pass records nothing more and its end()
// touches nothing freed, and the texture and the slot's memory go back only once the list has ended.
TEST(Record, AStoppedRecordingReleasesNothingWhileOneOfItsListsIsRecorded) {
    Fixture f;
    auto pipe = f.d().computePipeline({trace::module("k"), "main", "k"});
    Builder b;
    const uint32_t a = b.scratch(256), s = b.scratch(256), tex = b.texture();
    b.compute({{a, W, kStageCompute}});                                // 0: segment 0
    b.render({{s, W, kStageFragment}, {tex, W, kStageColorTarget}});  // 1: segment 1
    b.lists({1}).segments({1});
    const PassGraph g = b.build();
    auto r = f.d().record(f.admit(), g);
    ASSERT_EQ(r->refusal(), "");
    PassEncoder* e0 = r->list(0)->compute(0);
    ASSERT_TRUE(e0);
    e0->end();
    ASSERT_TRUE(r->list(0)->end());
    const Serial s0 = f.submit(r, 0);
    ASSERT_NE(s0, 0u);
    PassEncoder* e1 = r->list(1)->render(1, std::array{Attachment{.use = 1}});
    ASSERT_TRUE(e1);
    ASSERT_EQ(f.t->placedTextures(), 1u);
    ASSERT_EQ(f.t->bytes(*r, s).size(), 256u);
    std::thread deliver([&] { f.t->complete(s0, true, "a fault"); });
    deliver.join();
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("segment 0"), std::string::npos) << r->refusal();
    EXPECT_EQ(f.t->placedTextures(), 1u) << "the texture was unplaced under the open pass";
    EXPECT_EQ(f.t->bytes(*r, s).size(), 256u) << "the slot's memory went back under the open pass";
    const uint8_t push[16] = {};
    e1->draw(pipe.get(), push, 16, 3);  // records nothing more, and refuses nothing more
    e1->end();
    EXPECT_FALSE(r->list(1)->end()) << "a list of a stopped recording does not end as if it would run";
    EXPECT_EQ(f.t->placedTextures(), 0u) << "the list has ended: its recording's texture goes back";
    EXPECT_EQ(f.t->bytes(*r, s).size(), 0u) << "and its slot's memory";
    EXPECT_EQ(f.submit(r, 1), 0u) << "its later segment never runs";
    EXPECT_EQ(f.d().errorCount(), 1u) << "the fault alone: the open pass's calls after it count nothing";
}

// The lifetime rule (gpu.h, Recording) as one property over seeded interleavings. Each list is recorded on a thread of
// its own, which opens its pass (pushing the addresses the pass's uses name), then ends its list or abandons it, a
// pass left open among them, and lets go of its handle; meanwhile another thread submits segments, fails them or has
// its hook reject them, drops the recording, resizes its products, releases its frame and lets go of its own handle,
// in an order the seed picks. Nothing a native list names is freed or unplaced while that list is still recorded or in
// flight, and once everything is over, everything is freed. PLD_LIFETIME_SEEDS sets how many seeds run.
TEST(Record, NothingANativeListNamesIsFreedWhileItIsRecordedOrInFlight) {
    const char* env = std::getenv("PLD_LIFETIME_SEEDS");
    const int seeds = env ? std::atoi(env) : 300;
    Fixture f;
    auto pipe = f.d().computePipeline({trace::module("k"), "main", "k"});
    Builder b;
    const uint32_t a = b.scratch(256), tex = b.texture(), p = b.product(false, 256), q = b.product(true, 256);
    b.compute({{a, W, kStageCompute}, {p, R, kStageCompute}, {q, W, kStageCompute}});         // 0: list 0, segment 0
    b.render({{tex, W, kStageColorTarget}, {a, R, kStageFragment}, {q, R, kStageFragment}});  // 1: list 1, segment 1
    b.compute({{a, RW, kStageCompute}, {p, R, kStageCompute}});                               // 2: list 2, segment 1
    b.lists({1, 2}).segments({1});
    const PassGraph g = b.build();
    const Reservation need = f.d().need(g);
    const uint64_t baseline = f.t->liveAllocations();
    auto jitter = [](std::mt19937& rng) {
        if (rng() % 2) std::this_thread::yield();
        else std::this_thread::sleep_for(std::chrono::microseconds(rng() % 40));
    };
    for (int seed = 0; seed < seeds; ++seed) {
        SCOPED_TRACE("seed " + std::to_string(seed));
        std::mt19937 rng{uint32_t(seed)};
        std::shared_ptr<Frame> frame = f.d().admit(f.d().frameBudget(), need).frame;
        ASSERT_TRUE(frame);
        auto pp = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "p"}}, "p");
        auto qq = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "q"}}, "q");
        std::shared_ptr<Recording> r = f.d().record(frame, g, Bindings{{{}, {}, {pp, 0, nullptr, 0}, {qq, 0, nullptr, 0}}});
        ASSERT_EQ(r->refusal(), "");
        const bool reject = rng() % 3 == 0;
        r->onSegment([reject](SegmentEvent& e) {
            if (reject) e.reject("rejected by its hook");
        });
        std::vector<std::thread> lists;
        for (uint32_t li = 0; li < 3; ++li)
            lists.emplace_back([&, li, mine = r, s = rng()]() mutable {
                std::mt19937 lr{s};
                List* l = mine->list(li);
                jitter(lr);
                PassEncoder* e = li == 1 ? l->render(1, std::array{Attachment{.use = 0}}) : l->compute(li);
                if (e) {
                    uint64_t push[4] = {};
                    for (uint32_t u = 0; u < 3; ++u) push[u] = e->address(u);
                    jitter(lr);
                    if (li == 1) e->draw(pipe.get(), push, sizeof push, 3);
                    else e->dispatch(pipe.get(), push, sizeof push, 1);
                    jitter(lr);
                    if (lr() % 5) e->end();  // else left open: the list's end is refused, or never comes
                }
                if (lr() % 5) l->end();  // else abandoned
                jitter(lr);
                mine.reset();
            });
        bool released = false;
        for (int step = 0; step < 14; ++step) {
            jitter(rng);
            switch (rng() % 8) {
                case 0:
                    if (r) f.submit(r, 0);
                    break;
                case 1:
                    if (r) f.submit(r, 1);
                    break;
                case 2: f.t->complete(0, rng() % 2 == 0, "a fault"); break;
                case 3:
                    if (r && rng() % 3 == 0) r->drop();
                    break;
                case 4: pp->resize(0, 256); break;
                case 5: qq->resize(0, 256); break;
                case 6:
                    if (!released && rng() % 2) frame->release(), released = true;
                    break;
                case 7:
                    if (rng() % 3 == 0) r.reset();
                    break;
            }
        }
        for (std::thread& t : lists) t.join();
        if (r) f.submit(r, 0), f.submit(r, 1);
        f.t->completeAll();
        r.reset();
        if (!released) frame->release();
        frame.reset(), pp.reset(), qq.reset();
        ASSERT_EQ(f.t->lifetimeViolations(), 0u) << f.t->lastLifetimeViolation();
        ASSERT_EQ(f.t->badFrees(), 0u);
        ASSERT_EQ(f.t->placedTextures(), 0u);
        ASSERT_EQ(f.t->liveAllocations(), baseline) << "everything is freed once it is over";
    }
}

// A resized component's old memory stays charged to its budget for as long as a recording binding it holds it, and is
// credited when the last one lets it go, not at the resize: an owner that drops a producer whose list is still open,
// keeps its handle and resizes the failed product, again and again, holds every generation it made, and the budget
// says so. A resize that needs room for both generations and finds none is refused, as any resize that does not fit.
TEST(Record, AResizedComponentsOldMemoryStaysChargedUntilItsLastHolderGoes) {
    Fixture f;
    auto frame = f.admit();
    Budget& derived = f.d().derivedBudget();  // 64 KiB
    Builder b;
    const uint32_t x = b.product(true, 4 * KiB);
    b.compute({{x, W, kStageCompute}});
    const PassGraph g = b.build();
    auto p = f.d().product(derived, {{SlotKind::Bytes, 4 * KiB, {}, "p"}}, "p");
    ASSERT_EQ(derived.used(), 4 * KiB);
    const uint64_t live0 = f.t->liveAllocations();
    std::vector<std::shared_ptr<Recording>> held;
    for (uint64_t gen = 1; gen <= 4; ++gen) {
        auto r = f.d().record(frame, g, Bindings{{{p, 0, nullptr, 0}}});
        ASSERT_EQ(r->refusal(), "");
        ASSERT_TRUE(r->list(0)->compute(0));  // its list stays open
        r->drop();
        ASSERT_EQ(p->state(), ProductState::Failed);
        ASSERT_TRUE(p->resize(0, 4 * KiB));
        held.push_back(r);
        EXPECT_EQ(f.t->liveAllocations(), live0 + gen) << "every generation a held recording binds is alive";
        EXPECT_EQ(derived.used(), (gen + 1) * 4 * KiB) << "and charged: the held ones and the current one";
    }
    // The budget full: no room for another generation while the current one is held.
    auto big = f.d().product(derived, {{SlotKind::Bytes, 44 * KiB, {}, "big"}}, "big");
    ASSERT_EQ(derived.used(), 64 * KiB);
    {
        auto r = f.d().record(frame, g, Bindings{{{p, 0, nullptr, 0}}});
        ASSERT_TRUE(r->list(0)->compute(0));
        r->drop();
        EXPECT_FALSE(p->resize(0, 4 * KiB)) << "the old generation is held: the new one needs room of its own";
        EXPECT_EQ(derived.used(), 64 * KiB);
        r->list(0)->end();  // the list goes: its generation, the current one, is held by nothing but the product
        EXPECT_TRUE(p->resize(0, 4 * KiB)) << "an unheld old generation goes at the resize: room for the delta";
        EXPECT_EQ(derived.used(), 64 * KiB);
    }
    big.reset();
    ASSERT_EQ(derived.used(), 20 * KiB);
    for (size_t i = 0; i < held.size(); ++i) {
        held[i]->list(0)->end();  // its list ends: the generation it held goes, and its charge with it
        EXPECT_EQ(derived.used(), (held.size() - i) * 4 * KiB);
    }
    EXPECT_EQ(f.t->liveAllocations(), live0);
    held.clear();
    p.reset();
    EXPECT_EQ(derived.used(), 0u);
}

// A budget's room waiter is called once memory comes back, by the time the layer call that gave it back returns, and
// never under the device's lock: whichever call credits (a completion, a list's end, a drop, a resize, a destructor),
// over seeded sequences of recording, submitting, completing, dropping, resizing, releasing and letting go. Sequence 0
// is the case that stranded the wake: a two-segment producer whose first segment is in flight is dropped before its
// final write, its failed product resized, and the completion frees and credits the old memory with no other call
// after it. PLD_WAKE_SEEDS sets how many random sequences run. The threaded arm is below.
TEST(Budget, ARoomWaiterIsCalledByTheCallThatMadeRoomAndNeverUnderTheLock) {
    const char* env = std::getenv("PLD_WAKE_SEEDS");
    const int seeds = env ? std::atoi(env) : 300;
    Builder b;
    const uint32_t a = b.scratch(256), q = b.product(true, 4 * KiB);
    b.compute({{a, W, kStageCompute}});  // 0: list 0, segment 0
    b.compute({{q, W, kStageCompute}});  // 1: list 1, segment 1: the product's final write
    b.lists({1}).segments({1});
    const PassGraph g = b.build();
    enum Kind { Admit, Record, Open, Close, End, Submit, Complete, Drop, Resize, Release, LetGo, Kinds };
    struct Step {
        Kind kind;
        uint32_t arg = 0;
    };
    {
        SCOPED_TRACE("sequence 0: the stranded wake");
        Fixture f;
        Budget& derived = f.d().derivedBudget();
        int calls = 0;
        auto qq = f.d().product(derived, {{SlotKind::Bytes, 4 * KiB, {}, "q"}}, "q");
        auto frame = f.admit();
        auto r = f.d().record(frame, g, Bindings{{{}, {qq, 0, nullptr, 0}}});
        PassEncoder* e = r->list(0)->compute(0);
        ASSERT_TRUE(e);
        e->end();
        ASSERT_TRUE(r->list(0)->end());
        const Serial s0 = f.submit(r, 0);
        ASSERT_NE(s0, 0u);
        r->drop();  // before its final write
        ASSERT_EQ(qq->state(), ProductState::Failed);
        ASSERT_TRUE(qq->resize(0, 4 * KiB));
        ASSERT_EQ(derived.used(), 8 * KiB) << "the old generation, held by the recording in flight, and the new";
        derived.whenRoom([&] {
            EXPECT_FALSE(detail::deviceLockHeld(f.d())) << "a room waiter ran under the device's lock";
            ++calls;
        });
        ASSERT_TRUE(f.t->complete(s0));
        EXPECT_EQ(calls, 1) << "the completion that freed the old generation woke its waiter, before it returned";
        EXPECT_EQ(derived.used(), 4 * KiB);
        r.reset();
        frame->release();
    }
    for (int seed = 0; seed < seeds; ++seed) {
        SCOPED_TRACE("sequence " + std::to_string(seed + 1));
        std::vector<Step> steps;
        std::mt19937 rng{uint32_t(seed)};
        for (int i = 0; i < 24; ++i) steps.push_back({Kind(rng() % Kinds), uint32_t(rng() % 4)});
        Fixture f;
        struct Waiter {
            Budget* budget;
            uint64_t usedWhenRegistered = 0;
            bool waiting = false;
            int calls = 0;
        };
        std::array<Waiter, 2> waiters{{{&f.d().derivedBudget()}, {&f.d().frameBudget()}}};
        auto qq = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 4 * KiB, {}, "q"}}, "q");
        std::shared_ptr<Frame> frame;
        std::shared_ptr<Recording> r;
        PassEncoder* open[2] = {nullptr, nullptr};
        auto arm = [&] {
            for (Waiter& w : waiters)
                if (!w.waiting) {
                    w.waiting = true, w.usedWhenRegistered = w.budget->used();
                    w.budget->whenRoom([&w, &f] {
                        EXPECT_FALSE(detail::deviceLockHeld(f.d())) << "a room waiter ran under the device's lock";
                        w.waiting = false, ++w.calls;
                    });
                }
        };
        auto check = [&](const char* after) {
            for (Waiter& w : waiters)
                EXPECT_FALSE(w.waiting && w.budget->used() < w.usedWhenRegistered)
                    << "budget '" << w.budget->name() << "' has room again after " << after << " (" << w.budget->used()
                    << " used, " << w.usedWhenRegistered << " when its waiter waited), and its waiter was not called";
        };
        static const char* names[] = {"admit",  "record", "open", "close",   "end",   "submit",
                                      "complete", "drop", "resize", "release", "let go"};
        for (const Step& st : steps) {
            arm();
            switch (st.kind) {
                case Admit:
                    if (!frame) frame = f.admit();
                    break;
                case Record:
                    if (frame && !r) r = f.d().record(frame, g, Bindings{{{}, {qq, 0, nullptr, 0}}});
                    break;
                case Open:
                    if (r && !open[st.arg % 2]) open[st.arg % 2] = r->list(st.arg % 2)->compute(st.arg % 2);
                    break;
                case Close:
                    if (open[st.arg % 2]) open[st.arg % 2]->end(), open[st.arg % 2] = nullptr;
                    break;
                case End:
                    if (r && !open[st.arg % 2]) r->list(st.arg % 2)->end();
                    break;
                case Submit:
                    if (r) f.submit(r, st.arg % 2);
                    break;
                case Complete: f.t->complete(0, st.arg == 0, "a fault"); break;
                case Drop:
                    if (r) r->drop();
                    break;
                case Resize: qq->resize(0, 4 * KiB); break;
                case Release:
                    if (frame) frame->release(), frame.reset();
                    break;
                case LetGo:
                    r.reset(), open[0] = open[1] = nullptr;
                    break;
                case Kinds: break;
            }
            check(names[st.kind]);
        }
        // Everything goes: each release that makes room wakes what waits.
        arm();
        for (PassEncoder*& e : open)
            if (e) e->end(), e = nullptr;
        r.reset();
        check("letting the recording go");
        arm();
        f.t->completeAll();
        check("completing everything");
        arm();
        if (frame) frame->release(), frame.reset();
        check("releasing the frame");
        arm();
        qq.reset();
        check("dropping the product");
    }
}

// The threaded arm: a waiter runs on the thread whose call made the room, before that call returns, never on another
// thread leaving the layer. This thread arms one known waiter, then makes the room (a product's last handle); two
// other threads only read the budget, leaving the layer all the while. Each waiter must have run exactly once, on this
// thread, when the call returns. The observations outlive the device.
TEST(Budget, ARoomWaiterRunsOnlyOnTheThreadWhoseCallMadeRoom) {
    const char* env = std::getenv("PLD_WAKE_ROUNDS");
    const int rounds = env ? std::atoi(env) : 2000;
    std::mutex om;
    std::vector<std::thread::id> ranOn(static_cast<size_t>(rounds));
    std::vector<int> count(static_cast<size_t>(rounds));
    int missing = 0, elsewhere = 0;
    std::atomic<bool> stop{false};
    {
        Fixture f;
        Budget& derived = f.d().derivedBudget();
        std::vector<std::thread> readers;
        for (int i = 0; i < 2; ++i)
            readers.emplace_back([&] {
                while (!stop) (void)derived.used();
            });
        const std::thread::id me = std::this_thread::get_id();
        for (int i = 0; i < rounds; ++i) {
            auto p = f.d().product(derived, {{SlotKind::Bytes, 1 * KiB, {}, "p"}}, "p");
            derived.whenRoom([&, i] {
                std::lock_guard<std::mutex> l(om);
                ranOn[size_t(i)] = std::this_thread::get_id(), ++count[size_t(i)];
            });
            p.reset();  // its memory goes, and its credit wakes the waiter: here, before this returns
            std::lock_guard<std::mutex> l(om);
            if (count[size_t(i)] != 1) ++missing;
            else if (ranOn[size_t(i)] != me) ++elsewhere;
        }
        stop = true;
        for (std::thread& t : readers) t.join();
    }
    EXPECT_EQ(missing, 0) << "of " << rounds << " waiters, these had not run once when the crediting call returned";
    EXPECT_EQ(elsewhere, 0) << "of " << rounds << " waiters, these ran on a thread whose call made no room";
}

// A waiter that throws terminates the process, at the throw (gpu.h: a waiter or hook does not throw): here one woken
// by a completion that frees a resized product's old memory, with no destructor around the call.
void wakeAThrowingWaiterFromACompletion() {
    Fixture f;
    Builder b;
    const uint32_t a = b.scratch(256), q = b.product(true, 4 * KiB);
    b.compute({{a, W, kStageCompute}});
    b.compute({{q, W, kStageCompute}});
    b.lists({1}).segments({1});
    const PassGraph g = b.build();
    auto qq = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 4 * KiB, {}, "q"}}, "q");
    auto r = f.d().record(f.admit(), g, Bindings{{{}, {qq, 0, nullptr, 0}}});
    PassEncoder* e = r->list(0)->compute(0);
    e->end();
    r->list(0)->end();
    const Serial s0 = f.submit(r, 0);
    r->drop();
    qq->resize(0, 4 * KiB);  // the old generation, held by the segment in flight
    f.d().derivedBudget().whenRoom([] { throw std::runtime_error("a waiter threw"); });
    f.t->complete(s0);
}
TEST(BudgetDeathTest, AThrowingWaiterTerminates) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH(wakeAThrowingWaiterFromACompletion(), "a waiter threw");
}

// A surface whose later plane the device refuses frees each plane it made, once, and charges nothing.
TEST(Surface, APlaneRefusedFreesTheEarlierPlanesOnce) {
    Fixture f;
    const uint64_t live = f.t->liveAllocations(), made = f.t->allocationsMade(), used = f.d().surfaceBudget().used();
    f.t->refuseAllocationsAfter(1);
    const PlaneDesc y{SlotKind::Texture, 0, {Format::R8Unorm, 16, 16, 1, 1, 1, kTexStorage | kTexColorTarget}};
    const PlaneDesc uv{SlotKind::Texture, 0, {Format::RG8Unorm, 8, 8, 1, 1, 1, kTexStorage | kTexColorTarget}};
    EXPECT_EQ(f.t->surface({y, uv}, "nv12"), nullptr);
    EXPECT_EQ(f.t->allocationsMade(), made + 1) << "the first plane was made, the second refused";
    EXPECT_EQ(f.t->badFrees(), 0u) << "a plane freed twice";
    EXPECT_EQ(f.t->liveAllocations(), live);
    EXPECT_EQ(f.d().surfaceBudget().used(), used);
}

// A closing device calls no waiter and destroys what waiters own: a waiter owning a product's last handle, whose
// destruction credits the product's budget, with a second waiter on that budget (under another root, or the same).
TEST(Device, AClosingDeviceDestroysWhatItsWaitersOwnAndCallsNone) {
    for (bool sameRoot : {false, true}) {
        SCOPED_TRACE(sameRoot ? "one root" : "two roots");
        int calls = 0;  // outlives the device
        auto t = TraceDevice::create(DeviceClass::VulkanCore);
        Budget& home = t->device().residentBudget();
        Budget& other = sameRoot ? home : t->device().derivedBudget();
        auto p = t->device().product(other, {{SlotKind::Bytes, 256, {}, "a"}}, "p");
        home.whenRoom([p, &calls] { ++calls; });
        p.reset();  // the waiter owns its last handle
        other.whenRoom([&calls] { ++calls; });
        t.reset();
        EXPECT_EQ(calls, 0);
    }
}

// A device closed with a submission not yet delivered, or with a recording still alive, ends the process by name (the
// close's contract, gpu.h, Device), in every build.
void closeWithASubmissionUndelivered() {
    auto t = TraceDevice::create(DeviceClass::VulkanCore);
    Device& d = t->device();
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph g = b.build();
    auto frame = d.admit(d.frameBudget(), d.need(g)).frame;
    {
        auto r = d.record(frame, g);
        Fixture::recordAll(*r, g);
        const SegmentRef ref{r, 0};
        d.submit({&ref, 1});
    }
    frame.reset();
    t.reset();
}
void closeWithARecordingAlive() {
    auto t = TraceDevice::create(DeviceClass::VulkanCore);
    Device& d = t->device();
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph g = b.build();
    auto r = d.record(d.admit(d.frameBudget(), d.need(g)).frame, g);
    t.reset();
}
TEST(DeviceDeathTest, AClosingDeviceWithWorkLeftEndsTheProcessByName) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH(closeWithASubmissionUndelivered(), "closed with 1 submissions not yet delivered");
    EXPECT_DEATH(closeWithARecordingAlive(), "closed with 1 recordings still alive");
}

// A submission's outcome is the worst of its segments' after their hooks, Failed over Invalidated: here one segment
// Invalidated (it reads a product whose producer failed) and one rejected in its hook, in either order.
TEST(Submit, ASubmissionIsFailedWhenAnySegmentFailsAndAnotherIsInvalidated) {
    for (bool rejectedFirst : {false, true}) {
        SCOPED_TRACE(rejectedFirst ? "the rejected segment first" : "the invalidated segment first");
        Fixture f;
        auto frame = f.admit(16 * KiB);
        auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "p"}}, "p");
        Builder producer;
        producer.compute({{producer.product(true, 256), W, kStageCompute}});
        auto rp = f.record(frame, producer.build(), Bindings{{{p, 0, nullptr, 0}}});
        Builder reader;
        const uint32_t x = reader.product(false, 256);
        reader.compute({{x, R, kStageCompute}, {reader.scratch(), W, kStageCompute}});
        auto ri = f.record(frame, reader.build(), Bindings{{{p, 0, nullptr, 0}, {}}});
        Builder plain;
        plain.compute({{plain.scratch(), W, kStageCompute}});
        auto rr = f.record(frame, plain.build());
        rr->onSegment([](SegmentEvent& e) { e.reject("not wanted"); });
        const Serial s1 = f.submit(rp, 0);
        ASSERT_NE(s1, 0u);
        const std::array<SegmentRef, 2> both = rejectedFirst ? std::array<SegmentRef, 2>{{{rr, 0}, {ri, 0}}}
                                                             : std::array<SegmentRef, 2>{{{ri, 0}, {rr, 0}}};
        const Serial s2 = f.d().submit(both);
        ASSERT_NE(s2, 0u);
        Outcome seen = Outcome::Completed;
        f.d().onComplete(s2, [&](const Completion& c) { seen = c.outcome; });
        ASSERT_TRUE(f.t->complete(s1, true, "a fault"));
        ASSERT_TRUE(f.t->complete(s2));
        EXPECT_EQ(seen, Outcome::Failed);
        Outcome thrown = Outcome::Completed;
        try {
            f.d().wait(s2);
        } catch (const SubmissionFailed& e) {
            thrown = e.outcome;
        }
        EXPECT_EQ(thrown, Outcome::Failed);
    }
}

// Segment 0 and then segment 1 of a one-segment recording in one batch: the second is refused before it is read.
TEST(Submit, ASegmentPastTheRecordingsLastIsRefusedBeforeItIsRead) {
    Fixture f;
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    auto r = f.record(f.admit(), b.build());
    const std::array<SegmentRef, 2> refs{{{r, 0}, {r, 1}}};
    EXPECT_EQ(f.d().submit(refs), 0u);
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("segment 1 is past the recording's 1"), std::string::npos) << r->refusal();
}

// A clean segment its owner rejects in its hook fails its submission's completion, as onComplete and wait report it.
TEST(Submit, ASegmentRejectedInItsHookFailsItsSubmission) {
    Fixture f;
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    auto r = f.record(f.admit(), b.build());
    r->onSegment([](SegmentEvent& e) { e.reject("not wanted"); });
    const Serial s = f.submit(r, 0);
    ASSERT_NE(s, 0u);
    Outcome seen = Outcome::Completed;
    f.d().onComplete(s, [&](const Completion& c) { seen = c.outcome; });
    ASSERT_TRUE(f.t->complete(s));
    EXPECT_EQ(seen, Outcome::Failed);
    EXPECT_THROW(f.d().wait(s), SubmissionFailed);
}

// A closing device calls no waiter: a staged upload committed and not flushed, its handles dropped, keeps its range
// until the device closes, and the range's credit then wakes no one.
TEST(Device, AClosingDeviceCallsNoWaiter) {
    bool called = false;
    {
        Fixture f;
        auto range = f.d().allocate(f.d().residentBudget(), 256, "r");
        auto staged = f.d().stage(range);
        ASSERT_TRUE(staged && staged->commit());
        staged.reset(), range.reset();  // the queued upload holds the range now
        f.d().residentBudget().whenRoom([&] {
            called = true;
            Builder b;
            b.compute({{b.scratch(), W, kStageCompute}});
            f.d().record(f.admit(), b.build());  // what a waiter does: retry, here on a device that is going
        });
    }
    EXPECT_FALSE(called);
}

// Another device's budget, frame or recording is refused: their state is under that device's lock.
TEST(Device, AnotherDevicesBudgetFrameOrRecordingIsRefused) {
    Fixture f, other;
    Reservation res;
    res.scratch = 1 * KiB;
    Admission a = f.d().admit(other.d().frameBudget(), res);
    EXPECT_FALSE(a.frame);
    EXPECT_TRUE(a.never);
    EXPECT_NE(a.what.find("another device's"), std::string::npos) << a.what;
    auto range = f.d().allocate(other.d().residentBudget(), 256, "r");
    EXPECT_EQ(range->state(), RangeState::Refused);
    EXPECT_NE(range->refusal().find("another device's"), std::string::npos) << range->refusal();
    auto p = f.d().product(other.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
    EXPECT_EQ(p->state(), ProductState::Refused);
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    const PassGraph g = b.build();
    auto r = f.d().record(other.admit(), g);
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("the frame is another device's"), std::string::npos) << r->refusal();
    auto theirs = other.record(other.admit(), g);
    EXPECT_EQ(f.submit(theirs, 0), 0u) << "a recording of another device";
    EXPECT_EQ(theirs->state(), RecordingState::Recording) << "and nothing of it changed";
    EXPECT_NE(other.submit(theirs, 0), 0u);
}


// A product or surface of another device is refused by name: its state is guarded by that device's lock.
TEST(Record, AProductOrSurfaceOfAnotherDeviceIsRefusedByName) {
    Fixture f, other;
    auto frame = f.admit();
    auto p = other.d().product(other.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "theirs");
    Builder reader;
    const uint32_t x = reader.product(false, 256);
    reader.compute({{x, R, kStageCompute}, {reader.scratch(), W, kStageCompute}});
    auto r = f.d().record(frame, reader.build(), Bindings{{{p, 0, nullptr, 0}}});
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("product 'theirs' of another device"), std::string::npos) << r->refusal();
    auto s = other.t->surfaces(Format::R8Unorm, 16, 16, 1)[0];
    Builder writer;
    const uint32_t y = writer.surface();
    writer.compute({{y, W, kStageCompute}});
    writer.handOff({y});
    auto r2 = f.d().record(frame, writer.build(), Bindings{{{nullptr, 0, s, 0}}});
    EXPECT_EQ(r2->state(), RecordingState::Refused);
    EXPECT_NE(r2->refusal().find("of another device"), std::string::npos) << r2->refusal();
}

TEST(Submit, WaitThrowsOnAFailedSubmission) {
    Fixture f;
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, W, kStageCompute}});
    auto r = f.record(f.admit(), b.build());
    const Serial s1 = f.submitAll(r);
    f.t->complete(s1, true, "a fault");
    EXPECT_THROW(f.d().wait(s1), SubmissionFailed);
    EXPECT_EQ(f.d().errorCount(), 1u);
}

// The CPU reads a Readback slot in the hook of its last writer's segment: a later graph that carries it and writes it is
// submitted only after that hook has returned. Submitted early, from inside that very hook, or once settled() says so.
TEST(Submit, AWriteOfACarriedReadbackSlotWaitsForItsLastWritersHook) {
    enum When { Early, InHook, AfterHook };
    for (When when : {Early, InHook, AfterHook}) {
        Fixture f;
        auto frame = f.admit(8 * KiB, 0, 4 * KiB);
        Builder a;
        const uint32_t rb = a.readback(256, 9);
        a.slot(rb).kept = true;
        a.compute({{rb, W, kStageCompute}});
        GraphLabels la;
        la.slots = {"counts"};
        auto r1 = f.d().record(frame, a.build(), {}, la);
        ASSERT_TRUE(Fixture::recordAll(*r1, a.build()));
        Builder b;
        const uint32_t c = b.readback(256, 9);
        b.slot(c).carried = true;
        b.compute({{c, W, kStageCompute}});
        GraphLabels lb;
        lb.slots = {"counts"};
        auto r2 = f.d().record(frame, b.build(), {}, lb);
        ASSERT_TRUE(Fixture::recordAll(*r2, b.build()));
        std::string seen;
        Serial inHook = 1;
        bool settledInHook = true;
        r1->onSegment([&](SegmentEvent&) {
            seen.assign(reinterpret_cast<const char*>(r1->readback(rb).data()), 4);
            settledInHook = r1->settled(0);
            if (when == InHook) inHook = f.submit(r2, 0);
        });
        ASSERT_NE(f.submitAll(r1), 0u);
        EXPECT_FALSE(r1->settled(0));
        f.t->bytes(*r1, rb)[0] = std::byte{'o'};
        if (when == Early) EXPECT_EQ(f.submit(r2, 0), 0u);
        f.t->completeAll();
        EXPECT_EQ(seen[0], 'o');
        EXPECT_FALSE(settledInHook) << "a segment is settled when its hook returns";
        EXPECT_TRUE(r1->settled(0));
        if (when == InHook) EXPECT_EQ(inHook, 0u);
        if (when == AfterHook) {
            EXPECT_NE(f.submit(r2, 0), 0u) << r2->refusal();
            continue;
        }
        EXPECT_EQ(r2->state(), RecordingState::Refused);
        // The refusal names the slot, the refused segment and the earlier writer's segment.
        const std::string why = r2->refusal();
        EXPECT_NE(why.find("'counts'"), std::string::npos) << why;
        EXPECT_NE(why.find("segment 0 of recording " + std::to_string(r2->id())), std::string::npos) << why;
        EXPECT_NE(why.find("segment 0 of recording " + std::to_string(r1->id())), std::string::npos) << why;
    }
}

TEST(Submit, ASegmentReadingAProductBeforeItsProducerIsSubmittedIsRefused) {
    Fixture f;
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
    Builder producer;
    const uint32_t y = producer.product(true);
    producer.compute({{y, W, kStageCompute}});
    Builder reader;
    const uint32_t x = reader.product(false);
    reader.compute({{x, R, kStageCompute}, {reader.scratch(), W, kStageCompute}});
    auto rp = f.record(f.admit(), producer.build(), Bindings{{{p, 0, nullptr, 0}}});
    auto rr = f.record(f.admit(), reader.build(), Bindings{{{p, 0, nullptr, 0}}});
    EXPECT_EQ(f.submit(rr, 0), 0u);
    EXPECT_EQ(rr->state(), RecordingState::Refused);
    EXPECT_NE(rr->refusal().find("before its producer is submitted"), std::string::npos) << rr->refusal();
    // In one submission, producer first, it is taken.
    auto rr2 = f.record(f.admit(), reader.build(), Bindings{{{p, 0, nullptr, 0}}});
    SegmentRef both[] = {{rp, 0}, {rr2, 0}};
    EXPECT_NE(f.d().submit(both), 0u);
}

// ---- Outcomes: failure, rejection, invalidation ---------------------------------------------------------------------

// A producer recording of three segments: the product's last write in segment `productSeg`, a kept slot written in
// segment `keptSeg`, a Readback slot in segment 0.
struct ThreeSegments {
    PassGraph g;
    uint32_t product, kept, readback;
    ThreeSegments(uint32_t productSeg, uint32_t keptSeg) {
        Builder b;
        product = b.product(true);
        kept = b.scratch(256, 40);
        b.slot(kept).kept = true;
        readback = b.readback(256, 41);
        const uint32_t s = b.scratch(256, 42);
        for (uint32_t seg = 0; seg < 3; ++seg) {
            std::vector<U> uses{{s, seg == 0 ? W : RW, kStageCompute}};
            if (seg == 0) uses.push_back({readback, W, kStageCompute});
            if (seg == productSeg) uses.push_back({product, W, kStageCompute});
            if (seg == keptSeg) uses.push_back({kept, W, kStageCompute});
            PassDecl p{PassKind::Compute, uint32_t(b.g.uses.size()), uint32_t(uses.size()), 0};
            for (const U& u : uses) b.g.uses.push_back({u.slot, u.access, u.stages});
            b.g.passes.push_back(p);
        }
        g = b.lists({1, 2}).segments({1, 2}).build();
    }
};

TEST(Outcome, ARejectedSegmentInvalidatesTheLaterOnesOfItsRecordingAndReachesNotBack) {
    // The product's last write in segment 0, a kept slot written in segment 1; segment 1 rejected.
    Fixture f;
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
    auto frame = f.admit();
    ThreeSegments t(0, 1);
    auto r = f.record(frame, t.g, Bindings{{{p, 0, nullptr, 0}, {}, {}, {}}});
    std::vector<std::pair<uint32_t, Outcome>> seen;
    std::vector<ProductState> productAtHook;
    r->onSegment([&](SegmentEvent& e) {
        seen.push_back({e.segment(), e.completion().outcome});
        productAtHook.push_back(p->state());
        if (e.segment() == 1) e.reject("an overflow");
    });
    const Serial s0 = f.submit(r, 0), s1 = f.submit(r, 1), s2 = f.submit(r, 2);
    // A reader of the product, submitted after segment 0.
    Builder reader;
    const uint32_t x = reader.product(false);
    reader.compute({{x, R, kStageCompute}, {reader.scratch(), W, kStageCompute}});
    auto rr = f.record(f.admit(), reader.build(), Bindings{{{p, 0, nullptr, 0}, {}}});
    const Serial sr = f.submitAll(rr);
    ASSERT_TRUE(s0 && s1 && s2 && sr);
    Completion readerDone;
    rr->onDone([&](const Completion& c) { readerDone = c; });
    f.t->completeAll();
    EXPECT_EQ(outcomes(seen), "0:completed 1:completed 2:invalidated ");
    EXPECT_EQ(productAtHook[0], ProductState::Producing) << "settled when the hook returns, not before";
    EXPECT_EQ(p->state(), ProductState::Complete) << "a rejection does not reach back";
    EXPECT_EQ(readerDone.outcome, Outcome::Completed);
    // The kept slot was last written in the rejected segment: the frame's next graph cannot carry it.
    Builder next;
    const uint32_t k = next.scratch(256, 40);
    next.slot(k).carried = true;
    next.compute({{k, R, kStageCompute}, {next.scratch(256, 1), W, kStageCompute}});
    EXPECT_EQ(f.d().record(frame, next.build())->state(), RecordingState::Refused);
}

TEST(Outcome, AKeptSlotSettledBeforeARejectionIsCarried) {
    // The kept slot written in segment 0, the product's last write in segment 1, which is rejected.
    Fixture f;
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
    auto frame = f.admit();
    ThreeSegments t(1, 0);
    auto r = f.record(frame, t.g, Bindings{{{p, 0, nullptr, 0}, {}, {}, {}}});
    r->onSegment([&](SegmentEvent& e) {
        if (e.segment() == 1) e.reject("the shared pool overflowed");
    });
    // A reader of the product submitted behind segment 1.
    f.submit(r, 0);
    f.submit(r, 1);
    Builder reader;
    const uint32_t x = reader.product(false);
    reader.compute({{x, R, kStageCompute}, {reader.scratch(), W, kStageCompute}});
    auto rr = f.record(f.admit(), reader.build(), Bindings{{{p, 0, nullptr, 0}, {}}});
    f.submitAll(rr);
    Completion readerDone;
    rr->onDone([&](const Completion& c) { readerDone = c; });
    EXPECT_NE(f.submit(r, 2), 0u) << "the hook has not run yet: still submittable";
    f.t->completeAll();
    EXPECT_EQ(p->state(), ProductState::Failed);
    EXPECT_EQ(readerDone.outcome, Outcome::Invalidated);
    // The kept slot settled in segment 0: carried by the frame's next graph.
    Builder next;
    const uint32_t k = next.scratch(256, 40);
    next.slot(k).carried = true;
    next.compute({{k, R, kStageCompute}, {next.scratch(256, 1), W, kStageCompute}});
    auto rn = f.record(frame, next.build());
    EXPECT_EQ(rn->state(), RecordingState::Recording) << rn->refusal();
    // The product may be produced again.
    Builder again;
    const uint32_t y = again.product(true);
    again.compute({{y, W, kStageCompute}});
    EXPECT_EQ(f.record(f.admit(), again.build(), Bindings{{{p, 0, nullptr, 0}}})->state(), RecordingState::Recording);
}

TEST(Outcome, AReaderOfACarriedSlotIsInvalidatedSlotBySlot) {
    // Graph 1 of a frame keeps two slots, one last written in segment 0 and one in segment 1, and its segment 1 is
    // rejected. Graph 2, recorded and submitted before that verdict, carries one of them: invalidated only when it
    // carries the one last written in the rejected segment.
    for (bool carriesTheRejected : {false, true}) {
        Fixture f;
        auto frame = f.admit(16 * KiB);
        Builder g1;
        const uint32_t early = g1.scratch(256, 50), late = g1.scratch(256, 51);
        g1.slot(early).kept = g1.slot(late).kept = true;
        g1.compute({{early, W, kStageCompute}});
        g1.compute({{late, W, kStageCompute}});
        auto r1 = f.record(frame, g1.lists({1}).segments({1}).build());
        r1->onSegment([](SegmentEvent& e) {
            if (e.segment() == 1) e.reject("an overflow private to the frame");
        });
        f.submitAll(r1);
        Builder g2;
        const uint32_t k = g2.scratch(256, carriesTheRejected ? 51 : 50);
        g2.slot(k).carried = true;
        g2.compute({{k, R, kStageCompute}, {g2.scratch(256, 52), W, kStageCompute}});
        auto r2 = f.record(frame, g2.build());
        ASSERT_EQ(r2->state(), RecordingState::Recording) << r2->refusal();
        const Serial s2 = f.submitAll(r2);
        Completion c;
        f.d().onComplete(s2, [&](const Completion& x) { c = x; });
        f.t->completeAll();
        EXPECT_EQ(c.outcome, carriesTheRejected ? Outcome::Invalidated : Outcome::Completed) << carriesTheRejected;
    }
}

// A product of two components written in different segments: settled at the later one, and failed by a drop before it.
TEST(Outcome, AProductOfSeveralComponentsIsSettledAtItsLastComponentsSegment) {
    for (bool drop : {false, true}) {
        Fixture f;
        auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}, {SlotKind::Bytes, 256, {}, "b"}}, "p");
        Builder b;
        const uint32_t a = b.product(true), c = b.product(true);
        b.compute({{a, W, kStageCompute}});
        b.compute({{c, W, kStageCompute}});
        auto r = f.record(f.admit(), b.lists({1}).segments({1}).build(), Bindings{{{p, 0, nullptr, 0}, {p, 1, nullptr, 0}}});
        ASSERT_NE(f.submit(r, 0), 0u);
        f.t->completeAll();
        EXPECT_EQ(p->state(), ProductState::Producing) << "component b is written in segment 1";
        if (drop) {
            r->drop();
            EXPECT_EQ(p->state(), ProductState::Failed) << "its last write was never submitted";
        } else {
            ASSERT_NE(f.submit(r, 1), 0u);
            f.t->completeAll();
            EXPECT_EQ(p->state(), ProductState::Complete);
        }
    }
}

TEST(Outcome, AFailedProducerInvalidatesItsReadersAndTheLaterSegmentsOfItsOwnRecording) {
    Fixture f;
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
    ThreeSegments t(0, 2);
    auto r = f.record(f.admit(), t.g, Bindings{{{p, 0, nullptr, 0}, {}, {}, {}}});
    std::vector<std::pair<uint32_t, Outcome>> seen;
    r->onSegment([&](SegmentEvent& e) { seen.push_back({e.segment(), e.completion().outcome}); });
    const Serial s0 = f.submit(r, 0);
    f.submit(r, 1);
    Builder reader;
    const uint32_t x = reader.product(false);
    reader.compute({{x, R, kStageCompute}, {reader.scratch(), W, kStageCompute}});
    auto rr = f.record(f.admit(), reader.build(), Bindings{{{p, 0, nullptr, 0}, {}}});
    const Serial sr = f.submitAll(rr);
    Completion readerC;
    f.d().onComplete(sr, [&](const Completion& c) { readerC = c; });
    f.t->complete(s0, true, "a fault");
    f.t->completeAll();
    EXPECT_EQ(outcomes(seen), "0:failed 1:invalidated ");
    EXPECT_EQ(readerC.outcome, Outcome::Invalidated);
    EXPECT_EQ(r->state(), RecordingState::Refused) << "no more of it is submitted";
    EXPECT_EQ(f.submit(r, 2), 0u);
    EXPECT_EQ(p->state(), ProductState::Failed);
}

TEST(Outcome, AReadbackSlotIsReadableInTheHookOfTheSegmentHoldingItsLastWrite) {
    Fixture f;
    ThreeSegments t(2, 2);
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
    auto r = f.record(f.admit(), t.g, Bindings{{{p, 0, nullptr, 0}, {}, {}, {}}});
    std::vector<size_t> sizes;
    uint32_t value = 0;
    r->onSegment([&](SegmentEvent& e) {
        auto bytes = r->readback(t.readback);
        sizes.push_back(bytes.size());
        if (e.segment() == 0 && bytes.size() >= 4) std::memcpy(&value, bytes.data(), 4);
    });
    EXPECT_TRUE(r->readback(t.readback).empty()) << "not before its segment completed";
    f.submitAll(r);
    // The test plays the GPU: the kernel's output lands before the completion that makes it readable.
    const uint32_t demand = 12345;
    std::memcpy(f.t->bytes(*r, t.readback).data(), &demand, 4);
    f.t->completeAll();
    EXPECT_EQ(sizes, (std::vector<size_t>{256, 256, 256}));
    EXPECT_EQ(value, demand);
    EXPECT_EQ(r->readback(t.readback).size(), 0u) << "released with the recording, once done";
}

TEST(Outcome, AReadbackOfAFailedWriterIsRefused) {
    Fixture f;
    Builder b;
    const uint32_t rb = b.readback();
    b.compute({{rb, W, kStageCompute}});
    b.compute({{b.scratch(), W, kStageCompute}});
    auto r = f.record(f.admit(), b.lists({1}).segments({1}).build());
    size_t inHook = 99;
    r->onSegment([&](SegmentEvent& e) {
        if (e.segment() == 1) inHook = r->readback(rb).size();
    });
    const Serial s0 = f.submit(r, 0);
    f.submit(r, 1);
    f.t->complete(s0, true, "fault");
    f.t->completeAll();
    EXPECT_EQ(inHook, 0u);
}

// ---- Errors per submission ------------------------------------------------------------------------------------------

// A recording's own error fails that recording's segments, not the segments of other recordings packed with it nor the
// copies batched at the submission's head.
TEST(Errors, ARecordingsErrorFailsItsOwnSegmentsAndNotItsPackMates) {
    Fixture f;
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, W, kStageCompute}});
    const PassGraph g = b.build();
    auto r1 = f.d().record(f.admit(), g);
    PassEncoder* e = r1->list(0)->compute(0);
    f.t->raise("validation on the recording thread");
    e->end();
    r1->list(0)->end();
    auto r2 = f.record(f.admit(), g);
    auto range = f.d().allocate(f.d().residentBudget(), 256, "lut");
    auto staged = f.d().stage(range);
    ASSERT_TRUE(staged->commit());
    std::vector<std::pair<uint32_t, Outcome>> seen1, seen2;
    Completion c1, c2;
    r1->onSegment([&](SegmentEvent& ev) {
        seen1.push_back({ev.segment(), ev.completion().outcome});
        c1 = ev.completion();
    });
    r2->onSegment([&](SegmentEvent& ev) {
        seen2.push_back({ev.segment(), ev.completion().outcome});
        c2 = ev.completion();
    });
    SegmentRef both[] = {{r1, 0}, {r2, 0}};
    const Serial serial = f.d().submit(both);
    ASSERT_NE(serial, 0u);
    Completion whole;
    f.d().onComplete(serial, [&](const Completion& c) { whole = c; });
    f.t->completeAll();
    EXPECT_EQ(outcomes(seen1), "0:failed ");
    EXPECT_EQ(c1.errors, 1u);
    EXPECT_EQ(c1.what, "validation on the recording thread");
    EXPECT_EQ(outcomes(seen2), "0:completed ");
    EXPECT_EQ(c2.errors, 0u);
    EXPECT_EQ(range->state(), RangeState::Published) << "the batched copy is not the recording's";
    EXPECT_EQ(whole.errors, 1u) << "the submission delivers the errors of what it carried";
    EXPECT_EQ(f.d().errorCount(), 1u);
}

TEST(Errors, AreCountedAgainstTheSubmissionTheyBelongTo) {
    Fixture f;
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, W, kStageCompute}});
    const PassGraph g = b.build();
    // Raised on a thread recording a list: the recording's, delivered with its first submission.
    auto r1 = f.d().record(f.admit(), g);
    PassEncoder* e = r1->list(0)->compute(0);
    f.t->raise("validation on the recording thread");
    e->end();
    r1->list(0)->end();
    // Raised with nothing in scope while one submission is outstanding: that one, and none later.
    auto r2 = f.record(f.admit(), g);
    const Serial s2 = f.submitAll(r2);
    f.t->raise("a late driver callback");
    const Serial s1 = f.submitAll(r1);
    // Raised with nothing outstanding: the next submission.
    std::vector<Completion> got(4);
    f.d().onComplete(s2, [&](const Completion& c) { got[0] = c; });
    f.d().onComplete(s1, [&](const Completion& c) { got[1] = c; });
    f.t->completeAll();
    f.t->raise("seen with nothing outstanding");
    auto r3 = f.record(f.admit(), g);
    const Serial s3 = f.submitAll(r3);
    f.d().onComplete(s3, [&](const Completion& c) { got[2] = c; });
    auto r4 = f.record(f.admit(), g);
    const Serial s4 = f.submitAll(r4);
    f.d().onComplete(s4, [&](const Completion& c) { got[3] = c; });
    f.t->completeAll();
    EXPECT_EQ(got[0].errors, 1u);
    EXPECT_EQ(got[0].what, "a late driver callback");
    EXPECT_EQ(got[0].outcome, Outcome::Failed);
    EXPECT_EQ(got[1].errors, 1u);
    EXPECT_EQ(got[1].what, "validation on the recording thread");
    EXPECT_EQ(got[2].errors, 1u);
    EXPECT_EQ(got[2].what, "seen with nothing outstanding");
    EXPECT_EQ(got[3].errors, 0u);
    EXPECT_EQ(got[3].outcome, Outcome::Completed);
    EXPECT_EQ(f.d().errorCount(), 3u);
}

TEST(Errors, TheDevicesVerdictAndALostDevice) {
    Fixture f;
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, W, kStageCompute}});
    const PassGraph g = b.build();
    std::vector<Serial> serials;
    for (int i = 0; i < 3; ++i) serials.push_back(f.submitAll(f.record(f.admit(), g)));
    std::vector<Outcome> got;
    for (Serial x : serials) f.d().onComplete(x, [&](const Completion& c) { got.push_back(c.outcome); });
    f.t->complete(serials[0], true, "MTL4CommitFeedback.error");
    f.t->lose("VK_ERROR_DEVICE_LOST");
    EXPECT_EQ(got, (std::vector<Outcome>{Outcome::Failed, Outcome::Failed, Outcome::Failed}));
    EXPECT_EQ(f.d().errorCount(), 2u);
}

// ---- Admission, growth, release -------------------------------------------------------------------------------------

// needOf is what a frame holding only that graph reserves: slots of odd sizes take the memory they are given.
TEST(Budget, NeedOfIsEnoughForTheGraphWhateverItsSlotSizes) {
    Fixture f;
    Builder b;
    const uint32_t s1 = b.scratch(100), s2 = b.scratch(100), st1 = b.stream(10), st2 = b.stream(300), rb = b.readback(4);
    const uint32_t tx = b.texture(kTexStorage, Format::R8Unorm, 3, 5);
    b.compute({{st1, R, kStageCompute}, {st2, R, kStageCompute}, {s1, W, kStageCompute}, {s2, W, kStageCompute}});
    b.compute({{s1, R, kStageCompute}, {s2, R, kStageCompute}, {rb, W, kStageCompute}, {tx, W, kStageCompute}});
    const PassGraph g = b.build();
    Admission a = f.d().admit(f.d().frameBudget(), needOf(g, f.d().deviceClass()));
    ASSERT_TRUE(a.frame) << a.what;
    for (const SlotDecl& sd : g.slots)
        if (sd.memory == Memory::Stream) ASSERT_FALSE(a.frame->stream(sd.key, sd.bytes).empty());
    auto r = f.record(a.frame, g);
    EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
}

// The device refusing a frame's memory part-way: what was allocated is freed once. A wait while frame memory under the
// budget may come back (whenRoom then calls); never when the budget holds none.
TEST(Budget, ADeviceRefusingAFramesMemoryFreesWhatWasMadeOnceAndWaitsOnlyForWhatCanComeBack) {
    Fixture f;
    Reservation r;
    r.scratch = 4 * KiB, r.readback = 4 * KiB;
    const uint64_t before = f.t->liveAllocations();
    f.t->refuseAllocationsAfter(1);
    {
        Admission a = f.d().admit(f.d().frameBudget(), r);
        EXPECT_FALSE(a.frame);
        EXPECT_TRUE(a.never) << "nothing under the budget can come back";
        EXPECT_NE(a.what.find("the device refused"), std::string::npos) << a.what;
    }
    EXPECT_EQ(f.t->liveAllocations(), before);
    EXPECT_EQ(f.t->badFrees(), 0u);
    EXPECT_EQ(f.d().frameBudget().used(), 0u);
    // With a frame held, a wait, woken when that frame's memory returns.
    f.t->refuseAllocationsAfter(~uint64_t(0));
    auto held = f.admit(4 * KiB);
    f.t->refuseAllocationsAfter(0);
    Admission a = f.d().admit(f.d().frameBudget(), r);
    EXPECT_FALSE(a.frame);
    EXPECT_FALSE(a.never);
    EXPECT_NE(a.what.find("the device refused"), std::string::npos) << a.what;
    bool room = false;
    f.d().frameBudget().whenRoom([&] { room = true; });
    f.t->refuseAllocationsAfter(~uint64_t(0));
    held->release();
    held.reset();
    f.d().finished();  // a device call: deferred callbacks run
    EXPECT_TRUE(room);
    EXPECT_TRUE(f.d().admit(f.d().frameBudget(), r).frame);
}

// Two jobs' budgets under the frame budget: a device refusal on the empty one is a wait while the other holds a frame,
// and that frame's release wakes it.
TEST(Budget, ADeviceRefusalOnAnEmptyChildWaitsForASiblingsMemory) {
    Fixture f;
    Budget* a = f.d().frameBudget().child("a", 32 * KiB);
    Budget* b = f.d().frameBudget().child("b", 32 * KiB);
    Reservation r;
    r.scratch = 4 * KiB;
    Admission held = f.d().admit(*b, r);
    ASSERT_TRUE(held.frame) << held.what;
    f.t->refuseAllocationsAfter(0);
    Admission x = f.d().admit(*a, r);
    EXPECT_FALSE(x.frame);
    EXPECT_FALSE(x.never) << "the sibling's frame will finish and free device memory";
    EXPECT_NE(x.what.find("the device refused"), std::string::npos) << x.what;
    bool room = false;
    a->whenRoom([&] { room = true; });
    f.t->refuseAllocationsAfter(~uint64_t(0));
    held.frame->release();
    held.frame.reset();
    f.d().finished();  // a device call: deferred callbacks run
    EXPECT_TRUE(room);
    EXPECT_TRUE(f.d().admit(*a, r).frame);
}

TEST(Budget, AdmissionReservesWaitsAndRefusesWhatCouldNeverFit) {
    Fixture f;
    Budget& b = f.d().frameBudget();
    auto a1 = f.d().admit(b, {40 * KiB, 0, 0, 0, {}});
    ASSERT_TRUE(a1.frame);
    EXPECT_EQ(b.used(), 40 * KiB);
    auto a2 = f.d().admit(b, {40 * KiB, 0, 0, 0, {}});
    EXPECT_FALSE(a2.frame);
    EXPECT_FALSE(a2.never) << "wait";
    bool room = false;
    b.whenRoom([&] { room = true; });
    auto a3 = f.d().admit(b, {1024 * KiB, 0, 0, 0, {}});
    EXPECT_TRUE(a3.never);
    a1.frame->release();
    EXPECT_TRUE(room);
    EXPECT_EQ(b.used(), 0u);
    auto a4 = f.d().admit(b, {40 * KiB, 0, 0, 0, {}});
    EXPECT_TRUE(a4.frame);
    // A child budget counts against its parent.
    Budget* job = b.child("job", 16 * KiB);
    EXPECT_FALSE(f.d().admit(*job, {32 * KiB, 0, 0, 0, {}}).frame);
    auto a5 = f.d().admit(*job, {16 * KiB, 0, 0, 0, {}});
    EXPECT_TRUE(a5.frame);
    EXPECT_EQ(b.used(), 56 * KiB);
    // A frame no one holds is released.
    a5.frame.reset();
    EXPECT_EQ(b.used(), 40 * KiB);
}

TEST(Budget, AFramesMemoryReturnsWhenItIsReleasedAndItsLastRecordingIsDone) {
    Fixture f;
    Budget& b = f.d().frameBudget();
    auto frame = f.admit(8 * KiB);
    Builder g;
    const uint32_t s = g.scratch(4 * KiB);
    g.compute({{s, W, kStageCompute}});
    auto r = f.record(frame, g.build());
    f.submitAll(r);
    frame->release();
    EXPECT_EQ(b.used(), 8 * KiB) << "the recording is not done";
    const uint64_t live = f.t->liveAllocations();
    f.t->completeAll();
    EXPECT_EQ(b.used(), 0u);
    EXPECT_LT(f.t->liveAllocations(), live);
}

TEST(Budget, AGraphThatNeedsMoreThanItsFrameHoldsIsRefusedUntilTheFrameGrows) {
    Fixture f;
    auto frame = f.admit(1 * KiB);
    Builder g;
    const uint32_t s = g.scratch(4 * KiB);
    g.compute({{s, W, kStageCompute}});
    auto r = f.d().record(frame, g.build());
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("budget 'frame'"), std::string::npos) << r->refusal();
    EXPECT_EQ(frame->grow(0, 4 * KiB, {}), Grow::Granted);
    EXPECT_EQ(f.d().record(frame, g.build())->state(), RecordingState::Recording);
}

TEST(Budget, WaitingGrowthsAreServedOldestFirstAndACircleRefusesTheYoungest) {
    Fixture f;  // a frame budget of 64 KiB
    auto older = f.admit(30 * KiB), younger = f.admit(30 * KiB);
    std::vector<std::string> order;
    std::string refused;
    EXPECT_EQ(older->grow(1, 8 * KiB, [&](bool ok, const std::string& why) {
                  order.push_back("older");
                  if (!ok) refused = why;
              }),
              Grow::Waiting);
    EXPECT_TRUE(order.empty());
    EXPECT_EQ(younger->grow(1, 8 * KiB, [&](bool ok, const std::string& why) {
                  order.push_back(ok ? "younger" : "younger refused");
                  if (!ok) refused = why;
              }),
              Grow::Waiting);
    // Both hold memory and both wait: none can release. The youngest's growth is refused for good.
    EXPECT_EQ(order, (std::vector<std::string>{"younger refused"}));
    EXPECT_NE(refused.find("waits to grow"), std::string::npos) << refused;
    // Its owner drops that frame; the elder's growth is then granted.
    younger->release();
    EXPECT_EQ(order, (std::vector<std::string>{"younger refused", "older"}));
    EXPECT_EQ(older->reserved(), 38 * KiB);
    // A growth larger than the budget could ever hold fails by name at once.
    EXPECT_EQ(older->grow(2, 128 * KiB, {}), Grow::Refused);
}

TEST(Budget, AWaitingGrowthIsServedBeforeANewAdmission) {
    Fixture f;
    auto a = f.admit(30 * KiB), b = f.admit(30 * KiB);
    auto c = f.admit(2 * KiB);
    bool granted = false;
    EXPECT_EQ(a->grow(1, 6 * KiB, [&](bool ok, const std::string&) { granted = ok; }), Grow::Waiting);
    c->release();  // 4 KiB free: not enough yet
    EXPECT_FALSE(granted);
    EXPECT_FALSE(f.d().admit(f.d().frameBudget(), {1 * KiB, 0, 0, 0, {}}).frame) << "the growth goes first";
    b->release();
    EXPECT_TRUE(granted);
}

// ---- Refusal of memory: the dependent pass cannot be opened ---------------------------------------------------------

TEST(Refusal, ARefusedGrowthMakesTheDependentPassUnopenableAndTheRecordingRefusedAtOnce) {
    Fixture f;
    auto frame = f.admit(4 * KiB, 1 * KiB);
    Builder g;
    const uint32_t strips = g.stream(1 * KiB, 7), out = g.scratch();
    g.compute({{out, W, kStageCompute}});
    g.compute({{strips, R, kStageCompute}, {out, RW, kStageCompute}});
    // The CPU's estimate was too small: the region of key 7 is not handed out yet when the graph is recorded.
    auto r = f.d().record(frame, g.build());
    ASSERT_EQ(r->state(), RecordingState::Recording);
    PassEncoder* e = r->list(0)->compute(0);
    ASSERT_TRUE(e);
    e->end();
    // The strips outgrew the budget: the growth is refused, and so is the recording, at once, naming the slot.
    EXPECT_EQ(frame->grow(7, 1024 * KiB, {}), Grow::Refused);
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("stream slot 0"), std::string::npos) << r->refusal();
    EXPECT_FALSE(r->list(0)->compute(1));
    bool done = false;
    r->onDone([&](const Completion&) { done = true; });
    EXPECT_TRUE(done) << "nothing was submitted: released at once";
}

TEST(Refusal, AStreamSlotWhoseRegionWasNeverHandedOutCannotBeRead) {
    Fixture f;
    auto frame = f.admit(4 * KiB, 1 * KiB);
    Builder g;
    const uint32_t strips = g.stream(256, 7), out = g.scratch();
    g.compute({{strips, R, kStageCompute}, {out, W, kStageCompute}});
    auto r = f.d().record(frame, g.build());
    EXPECT_FALSE(r->list(0)->compute(0));
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("never handed out"), std::string::npos) << r->refusal();
}

TEST(Refusal, ARefusedResidentAllocationYieldsNoAddressAndItsReaderIsRefusedAtOnce) {
    Fixture f;
    auto small = f.d().allocate(f.d().residentBudget(), 4 * KiB, "small");
    auto big = f.d().allocate(f.d().residentBudget(), 1024 * KiB, "big");
    EXPECT_EQ(small->state(), RangeState::Allocated);
    EXPECT_EQ(big->state(), RangeState::Refused);
    EXPECT_EQ(big->cpu(), nullptr);
    EXPECT_NE(big->refusal().find("budget 'resident'"), std::string::npos) << big->refusal();
    EXPECT_TRUE(small->publish());
    Builder g;
    const uint32_t out = g.scratch();
    g.compute({{out, W, kStageCompute}});
    auto r = f.d().record(f.admit(), g.build());
    EXPECT_TRUE(r->pin(small).ok());
    EXPECT_FALSE(r->pin(big).ok());
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("'big'"), std::string::npos) << r->refusal();
    EXPECT_FALSE(r->list(0)->compute(0)) << "no pass of it is opened";
}

TEST(Refusal, ARangeNotUploadedOrPublishedCannotBePinned) {
    Fixture f;
    auto range = f.d().allocate(f.d().residentBudget(), 1 * KiB, "mesh");
    Builder g;
    g.compute({{g.scratch(), W, kStageCompute}});
    auto r = f.d().record(f.admit(), g.build());
    EXPECT_FALSE(r->pin(range).ok());
    EXPECT_EQ(r->state(), RecordingState::Refused);
}

// ---- Uploads --------------------------------------------------------------------------------------------------------

TEST(Uploads, AQueuedCopyPrecedesEverySegmentOfTheNextSubmissionAndFlushReturnsItsSerial) {
    Fixture f;
    auto range = f.d().allocate(f.d().residentBudget(), 1 * KiB, "mesh");
    auto staged = f.d().stage(range);
    ASSERT_EQ(staged->bytes().size(), 1 * KiB);
    EXPECT_TRUE(staged->commit());
    EXPECT_EQ(range->state(), RangeState::Uploading);
    Builder g;
    g.compute({{g.scratch(), W, kStageCompute}});
    auto r = f.record(f.admit(), g.build());
    EXPECT_TRUE(r->pin(range).ok()) << "an Uploading range can be pinned";
    const Serial s = f.submitAll(r);
    auto rec = f.t->submission(s);
    ASSERT_TRUE(rec);
    ASSERT_EQ(rec->uploads.size(), 1u);
    ASSERT_FALSE(rec->head.empty());
    EXPECT_EQ(rec->head.front().kind, detail::Command::Upload) << "the copy is at the head";
    EXPECT_EQ(rec->head.back().kind, detail::Command::Barrier) << "then the dependency for every later reader";
    f.t->completeAll();
    EXPECT_EQ(range->state(), RangeState::Published);
    // With no frame after it: flushUploads.
    auto range2 = f.d().allocate(f.d().residentBudget(), 1 * KiB, "lut");
    auto staged2 = f.d().stage(range2);
    staged2->commit();
    const Serial fl = f.d().flushUploads();
    ASSERT_TRUE(f.t->submission(fl));
    EXPECT_EQ(f.t->submission(fl)->uploads.size(), 1u);
    f.t->complete(fl);
    EXPECT_EQ(range2->state(), RangeState::Published);
    // Nothing queued: a mark.
    const Serial m = f.d().flushUploads();
    EXPECT_EQ(f.d().finished(), m);
}

// A range retired while its copy is on the transfer queue: the copy failing still invalidates the reader that pinned it.
TEST(Uploads, ACopyThatFailsAfterItsRangeIsRetiredStillInvalidatesItsReader) {
    for (bool retire : {false, true}) {
        DeviceOptions o;
        o.transferQueue = true;
        o.budgets.frame = o.budgets.resident = o.budgets.derived = o.budgets.surface = 64 * KiB;
        DeviceFacts facts = trace::factsFor(DeviceClass::VulkanCore);
        facts.transferQueue = true;
        Fixture f;
        f.t = TraceDevice::create(DeviceClass::VulkanCore, facts, o);
        auto range = f.d().allocate(f.d().residentBudget(), 512, "lut");
        auto staged = f.d().stage(range);
        ASSERT_FALSE(staged->bytes().empty());
        ASSERT_TRUE(staged->commit());
        const auto copy = f.t->pending();
        ASSERT_EQ(copy.size(), 1u) << "the copy is on the transfer queue at once";
        Builder g;
        g.compute({{g.scratch(), W, kStageCompute}});
        auto r = f.record(f.admit(), g.build());
        ASSERT_TRUE(r->pin(range).ok());
        const Serial s = f.submitAll(r);
        ASSERT_NE(s, 0u);
        if (retire) range->retire();
        Completion c;
        f.d().onComplete(s, [&](const Completion& x) { c = x; });
        f.t->complete(copy[0], true, "fault");
        f.t->completeAll();
        EXPECT_EQ(c.outcome, Outcome::Invalidated) << retire;
    }
}

TEST(Uploads, StagingMemoryRefusedLeavesTheRangeAllocatedAndAFailedCopyFailsItsReaders) {
    DeviceOptions o;
    o.budgets.resident = 3 * KiB;
    Fixture f(DeviceClass::VulkanCore, o);
    auto range = f.d().allocate(f.d().residentBudget(), 2 * KiB, "big");
    auto staged = f.d().stage(range);
    EXPECT_TRUE(staged->bytes().empty()) << "no room for staging";
    EXPECT_FALSE(staged->commit());
    EXPECT_EQ(range->state(), RangeState::Allocated);
    auto r2 = f.d().allocate(f.d().residentBudget(), 512, "small");
    auto st2 = f.d().stage(r2);
    ASSERT_FALSE(st2->bytes().empty());
    st2->commit();
    Builder g;
    g.compute({{g.scratch(), W, kStageCompute}});
    auto r = f.record(f.admit(), g.build());
    r->pin(r2);
    const Serial s = f.submitAll(r);
    Completion c;
    f.d().onComplete(s, [&](const Completion& x) { c = x; });
    f.t->complete(s, true, "fault");
    EXPECT_EQ(r2->state(), RangeState::Failed);
    EXPECT_EQ(c.outcome, Outcome::Failed);
}

// ---- Frames: stream regions, kept slots ------------------------------------------------------------------------------

TEST(Frame, AStreamSlotBindsToTheFramesRegionOfItsKeyInEveryGraph) {
    Fixture f;
    auto frame = f.admit(8 * KiB, 2 * KiB);
    auto region = frame->stream(7, 512);
    ASSERT_EQ(region.size(), 512u);
    std::memset(region.data(), 0x5A, 512);
    Builder g;
    const uint32_t s = g.stream(512, 7), out = g.scratch(256, 1);
    g.compute({{s, R, kStageCompute}, {out, W, kStageCompute}});
    auto r1 = f.record(frame, g.build());
    auto r2 = f.record(frame, g.build());
    EXPECT_EQ(f.t->bytes(*r1, s).data(), region.data());
    EXPECT_EQ(f.t->bytes(*r2, s).data(), region.data());
    EXPECT_EQ(uint8_t(f.t->bytes(*r2, s)[0]), 0x5A) << "never poisoned: the CPU wrote it";
    // Grown beyond it: a new region for later graphs; the recordings holding the old keep theirs.
    auto bigger = frame->stream(7, 1024);
    ASSERT_EQ(bigger.size(), 1024u);
    EXPECT_NE(bigger.data(), region.data());
    EXPECT_EQ(f.t->bytes(*r1, s).data(), region.data());
}

TEST(Frame, AKeptSlotSurvivesItsGraphAndNothingElseDoes) {
    Fixture f;
    auto frame = f.admit(8 * KiB);
    Builder g1;
    const uint32_t keep = g1.scratch(256, 1), drop = g1.scratch(256, 2);
    g1.slot(keep).kept = true;
    g1.compute({{keep, W, kStageCompute}, {drop, W, kStageCompute}});
    auto r1 = f.record(frame, g1.build());
    f.submitAll(r1);
    std::memset(f.t->bytes(*r1, keep).data(), 0x11, 256);
    f.t->completeAll();
    EXPECT_EQ(frame->used(), 256u) << "the kept slot, and only it";
    Builder g2;
    const uint32_t k2 = g2.scratch(256, 1);
    g2.slot(k2).carried = true;
    g2.compute({{k2, R, kStageCompute}, {g2.scratch(256, 3), W, kStageCompute}});
    auto r2 = f.record(frame, g2.build());
    EXPECT_EQ(uint8_t(f.t->bytes(*r2, k2)[0]), 0x11);
    Builder g3;  // key 2 was not kept
    const uint32_t k3 = g3.scratch(256, 2);
    g3.slot(k3).carried = true;
    g3.compute({{k3, R, kStageCompute}});
    EXPECT_EQ(f.d().record(frame, g3.build())->state(), RecordingState::Refused);
}

TEST(Frame, PoisonFillsWhatIsNeitherCarriedNorStream) {
    DeviceOptions o;
    o.poison = true, o.poisonPattern = 0xA5A5A5A5u;
    Fixture f(DeviceClass::VulkanCore, o);
    auto frame = f.admit(8 * KiB, 1 * KiB);
    auto region = frame->stream(9, 256);
    std::memset(region.data(), 0, 256);
    Builder g;
    const uint32_t s = g.stream(256, 9), out = g.scratch(256, 1);
    g.compute({{s, R, kStageCompute}, {out, W, kStageCompute}});
    auto r = f.record(frame, g.build());
    uint32_t v = 0;
    std::memcpy(&v, f.t->bytes(*r, out).data(), 4);
    EXPECT_EQ(v, 0xA5A5A5A5u);
    std::memcpy(&v, f.t->bytes(*r, s).data(), 4);
    EXPECT_EQ(v, 0u);
}

// ---- Surfaces -------------------------------------------------------------------------------------------------------

struct SurfaceCase {
    PassGraph g;
    uint32_t slot;
    SurfaceCase() {
        Builder b;
        slot = b.surface(Format::R8Unorm, 16, 16);
        b.compute({{slot, W, kStageCompute}});
        b.handOff({slot});
        g = b.build();
    }
};

TEST(Surface, IsGivenOnlyAfterCompletionAndIsWrittenAgainWhenItWasNot) {
    Fixture f;
    auto ring = f.t->surfaces(Format::R8Unorm, 16, 16, 1);
    auto s = ring[0];
    EXPECT_FALSE(f.d().admit(f.d().frameBudget(), {1 * KiB, 0, 0, 0, {s, s}}).frame) << "one surface, two names";
    auto frame = f.admit(1 * KiB, 0, 0, 0, {s});
    EXPECT_EQ(s->state(), SurfaceState::Held);
    EXPECT_FALSE(f.d().admit(f.d().frameBudget(), {1 * KiB, 0, 0, 0, {s}}).frame) << "the ring bounds frames in flight";
    SurfaceCase c;
    auto r = f.record(frame, c.g, Bindings{{{nullptr, 0, s, 0}}});
    EXPECT_EQ(s->state(), SurfaceState::Bound);
    const Serial serial = f.submitAll(r);
    EXPECT_EQ(s->state(), SurfaceState::Finished);
    EXPECT_EQ(s->finishedBy(), serial);
    EXPECT_FALSE(s->give()) << "not before its serial completed";
    EXPECT_EQ(f.d().record(frame, c.g, Bindings{{{nullptr, 0, s, 0}}})->state(), RecordingState::Refused)
        << "not written again before its serial completed";
    f.t->completeAll();
    // The frame loop judged the frame wrong: not given; its retry writes the same surface again.
    auto retry = f.record(frame, c.g, Bindings{{{nullptr, 0, s, 0}}});
    ASSERT_EQ(retry->state(), RecordingState::Recording) << retry->refusal();
    f.submitAll(retry);
    f.t->completeAll();
    EXPECT_TRUE(s->give());
    EXPECT_EQ(s->state(), SurfaceState::ConsumerHeld);
    frame->release();
    EXPECT_EQ(s->state(), SurfaceState::ConsumerHeld) << "the consumer holds it";
    EXPECT_TRUE(s->released());
    EXPECT_EQ(s->state(), SurfaceState::Free);
}

TEST(Surface, ARejectedSegmentsSurfaceIsNotGiven) {
    Fixture f;
    auto s = f.t->surfaces(Format::R8Unorm, 16, 16, 1)[0];
    auto frame = f.admit(1 * KiB, 0, 0, 0, {s});
    SurfaceCase c;
    auto r = f.record(frame, c.g, Bindings{{{nullptr, 0, s, 0}}});
    r->onSegment([](SegmentEvent& e) { e.reject("overflow"); });
    f.submitAll(r);
    f.t->completeAll();
    EXPECT_FALSE(s->give());
    EXPECT_EQ(f.record(frame, c.g, Bindings{{{nullptr, 0, s, 0}}})->state(), RecordingState::Recording);
}

// ---- Release at the completion of the last submitted segment --------------------------------------------------------

TEST(Release, WhatARecordingHoldsGoesAtItsLastSubmittedSegmentsCompletion) {
    for (int how = 0; how < 3; ++how) {  // finished, refused, dropped
        Fixture f;
        auto range = f.d().allocate(f.d().residentBudget(), 1 * KiB, "lut");
        range->publish();
        auto frame = f.admit(8 * KiB, 1 * KiB);
        ASSERT_FALSE(frame->stream(5, 256).empty());
        Builder b;
        const uint32_t st = b.stream(256, 5), s = b.scratch(1 * KiB, 1);
        b.compute({{st, R, kStageCompute}, {s, W, kStageCompute}});
        b.compute({{s, RW, kStageCompute}});
        const PassGraph g = b.lists({1}).segments({1}).build();
        auto r = f.d().record(frame, g);
        ASSERT_TRUE(r->pin(range).ok());
        r->list(0)->compute(0)->end();
        ASSERT_TRUE(r->list(0)->end());
        std::vector<std::pair<uint32_t, Outcome>> seen;
        r->onSegment([&](SegmentEvent& e) { seen.push_back({e.segment(), e.completion().outcome}); });
        f.submit(r, 0);
        bool done = false;
        r->onDone([&](const Completion&) { done = true; });
        range->retire();
        if (how == 0) {
            r->list(1)->compute(1)->end();
            r->list(1)->end();
            f.submit(r, 1);
        }
        if (how == 1) {
            EXPECT_FALSE(r->list(1)->compute(0)) << "out of order";
            EXPECT_EQ(r->state(), RecordingState::Refused);
        }
        if (how == 2) r->drop();
        frame->release();
        EXPECT_FALSE(done) << "a submitted segment still reads and writes them";
        EXPECT_GT(f.d().frameBudget().used(), 0u);
        EXPECT_EQ(range->state(), RangeState::Retired);
        f.t->completeAll();
        EXPECT_TRUE(done) << how;
        EXPECT_EQ(f.d().frameBudget().used(), 0u) << how;
        EXPECT_EQ(outcomes(seen), how == 0 ? "0:completed 1:completed " : "0:completed ") << how;
    }
}

// A recording refused or dropped after its first segment was submitted: that segment completes as it would have, and
// what it wrote (a product, a kept slot, a Readback slot) is settled as it would have been.
TEST(Release, ASegmentSubmittedBeforeARefusalOrADropCompletesAsItWouldHave) {
    for (bool refuse : {true, false}) {
        Fixture f;
        auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
        auto frame = f.admit();
        ThreeSegments t(0, 0);
        auto r = f.record(frame, t.g, Bindings{{{p, 0, nullptr, 0}, {}, {}, {}}}, false);
        PassEncoder* e = r->list(0)->compute(0);
        ASSERT_TRUE(e);
        e->end();
        ASSERT_TRUE(r->list(0)->end());
        std::vector<std::pair<uint32_t, Outcome>> seen;
        size_t readbackInHook = 0;
        r->onSegment([&](SegmentEvent& e) {
            seen.push_back({e.segment(), e.completion().outcome});
            readbackInHook = r->readback(t.readback).size();
        });
        Completion done;
        r->onDone([&](const Completion& c) { done = c; });
        ASSERT_NE(f.submit(r, 0), 0u);
        if (refuse) {
            EXPECT_FALSE(r->list(2)->compute(1)) << "out of order";
            EXPECT_EQ(r->state(), RecordingState::Refused);
        } else {
            r->drop();
        }
        f.t->completeAll();
        EXPECT_EQ(outcomes(seen), "0:completed ") << refuse;
        EXPECT_EQ(readbackInHook, 256u) << refuse;
        EXPECT_EQ(p->state(), ProductState::Complete) << refuse;
        // The kept slot was last written in segment 0: the frame's next graph carries it.
        Builder next;
        const uint32_t k = next.scratch(256, 40);
        next.slot(k).carried = true;
        next.compute({{k, R, kStageCompute}, {next.scratch(256, 1), W, kStageCompute}});
        EXPECT_EQ(f.d().record(frame, next.build())->state(), RecordingState::Recording) << refuse;
    }
}

TEST(Release, ARecordingWhoseLastHandleGoesIsDropped) {
    Fixture f;
    auto frame = f.admit(8 * KiB);
    Builder b;
    b.compute({{b.scratch(1 * KiB, 1), W, kStageCompute}});
    bool done = false;
    {
        auto r = f.record(frame, b.build());
        r->onDone([&](const Completion& c) { done = c.outcome == Outcome::Failed; });
        EXPECT_EQ(frame->used(), 1 * KiB);
    }
    EXPECT_EQ(frame->used(), 0u) << "its memory went back to the frame";
    // Its hook runs by the device's next call at the latest (a destructor may run where no callback may).
    auto again = f.record(frame, b.build());
    EXPECT_TRUE(done);
    // A frame released with such a recording finishes, and its reservation returns to the budget.
    again.reset();
    const uint64_t before = f.d().frameBudget().used();
    frame->release();
    EXPECT_LT(f.d().frameBudget().used(), before);
}

TEST(Release, NothingOutlivesTheHandlesToIt) {
    // A product's producer, a kept slot's last writer and a surface's finisher refer to segments of recordings that
    // hold the frame, the product and the surface in turn: none of it may hold the rest alive.
    Fixture f;
    const uint64_t before = f.t->liveAllocations();
    {
        auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
        auto surfaces = f.t->surfaces(Format::R8Unorm, 16, 16, 1);
        auto frame = f.admit(8 * KiB, 0, 0, 0, surfaces);
        Builder a;
        const uint32_t made = a.product(true), k = a.scratch(256, 40), sf = a.surface();
        a.slot(k).kept = true;
        a.compute({{made, W, kStageCompute}, {k, W, kStageCompute}, {sf, W, kStageCompute}});
        a.handOff({sf});
        auto r1 = f.record(frame, a.build(), Bindings{{{p, 0, nullptr, 0}, {}, {nullptr, 0, surfaces[0], 0}}});
        Builder b;
        const uint32_t c = b.scratch(256, 40);
        b.slot(c).carried = true;
        b.compute({{c, R, kStageCompute}, {b.scratch(256, 1), W, kStageCompute}});
        auto r2 = f.record(frame, b.build());
        // One submitted and completed, one never submitted, a second producer never submitted.
        EXPECT_NE(f.submitAll(r1), 0u);
        f.t->completeAll();
        auto q = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "q");
        Builder m;
        m.compute({{m.product(true), W, kStageCompute}});
        auto r3 = f.record(f.admit(), m.build(), Bindings{{{q, 0, nullptr, 0}}});
    }
    f.t->completeAll();
    EXPECT_EQ(f.t->liveAllocations(), before);
    EXPECT_EQ(f.d().frameBudget().used(), 0u);
    EXPECT_EQ(f.d().derivedBudget().used(), 0u);
}

// A recording holds the products it binds only until its last submitted segment completes, like its other memory.
TEST(Release, AProductItsOwnerDroppedReturnsAtItsLastRecordingsCompletion) {
    Fixture f;
    auto p = f.d().product(f.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "a"}}, "p");
    Builder b;
    b.compute({{b.product(true), W, kStageCompute}});
    auto r = f.record(f.admit(), b.build(), Bindings{{{p, 0, nullptr, 0}}});
    ASSERT_NE(f.submitAll(r), 0u);
    p.reset();
    EXPECT_GT(f.d().derivedBudget().used(), 0u) << "the submitted segment still writes it";
    f.t->completeAll();
    EXPECT_EQ(r->state(), RecordingState::Done);
    EXPECT_EQ(f.d().derivedBudget().used(), 0u) << "the recording, still held, holds it no more";
    EXPECT_TRUE(f.t->bytes(*r, 0).empty()) << "and hands back no view of the memory it released";
}

// The same for a surface: once the recording is done, its slot gives no view of the plane.
TEST(Release, ADoneRecordingGivesNoViewOfASurfaceItBound) {
    Fixture f;
    auto surfaces = f.t->surfaces(Format::R8Unorm, 16, 16, 1);
    auto frame = f.admit(8 * KiB, 0, 0, 0, surfaces);
    Builder b;
    const uint32_t sf = b.surface();
    b.compute({{sf, W, kStageCompute}});
    b.handOff({sf});
    auto r = f.record(frame, b.build(), Bindings{{{nullptr, 0, surfaces[0], 0}}});
    EXPECT_FALSE(f.t->bytes(*r, sf).empty());
    ASSERT_NE(f.submitAll(r), 0u);
    f.t->completeAll();
    EXPECT_EQ(r->state(), RecordingState::Done);
    EXPECT_TRUE(f.t->bytes(*r, sf).empty());
}

TEST(Release, ARecordingThatSubmittedNothingReleasesAtOnce) {
    Fixture f;
    auto frame = f.admit(8 * KiB);
    Builder b;
    b.compute({{b.scratch(1 * KiB, 1), W, kStageCompute}});
    auto r = f.record(frame, b.build());
    EXPECT_EQ(frame->used(), 1 * KiB);
    bool done = false;
    r->onDone([&](const Completion&) { done = true; });
    r->drop();
    EXPECT_TRUE(done);
    EXPECT_EQ(r->state(), RecordingState::Dropped);
    EXPECT_EQ(frame->used(), 0u);
    EXPECT_EQ(f.submit(r, 0), 0u) << "what it had not submitted never has a serial";
}

}  // namespace
}  // namespace palladion::gpu
