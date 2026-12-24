// The guard mode (gpu.h, DeviceOptions::guard): a kernel that uses the byte past the end of what it was given is
// reported, whatever kind of memory it was, and the last byte passes. Every kernel here uses the same words; what
// changes is whether the memory was asked for whole or a byte short of them.
#include "flow.h"

#include <sys/resource.h>

#include <string>
#include <vector>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;

constexpr uint32_t kN = 256;  // words
constexpr uint64_t kWhole = kN * 4;

enum class Where { Scratch, Readback, Stream, Range, Product };
const char* name(Where w) {
    switch (w) {
        case Where::Scratch: return "scratch slot";
        case Where::Readback: return "readback slot";
        case Where::Stream: return "stream region";
        case Where::Range: return "resident range";
        case Where::Product: return "product component";
    }
    return "?";
}

struct Use {
    Where where = Where::Scratch;
    bool write = false;     // the kernel's writes reach the last word; else its reads
    uint64_t bytes = kWhole;
    int64_t from = 0;       // where the kernel starts, from the memory's start
};

// One frame: `bytes` of the kind, written by a kernel where a kernel may write it and read by another into a readback
// slot. All kN words by the one asked about, half of them by the other. The incidents it was reported by.
std::vector<std::string> run(Device& d, Pipeline& write, Pipeline& read, const Use& u) {
    const uint64_t before = d.errorCount();
    Builder b;
    std::shared_ptr<ResidentRange> range;
    uint32_t S = ~0u;
    switch (u.where) {
        case Where::Scratch: S = b.scratch(u.bytes); break;
        case Where::Readback: S = b.readback(u.bytes); break;
        case Where::Stream: S = b.stream(u.bytes); break;
        case Where::Product: S = b.product(true, u.bytes); break;
        case Where::Range: {
            range = d.allocate(d.residentBudget(), u.bytes, "guarded");
            auto st = d.stage(range);
            for (std::byte& x : st->bytes()) x = std::byte(7);
            EXPECT_TRUE(st->commit());
        }
    }
    const bool written = u.where != Where::Stream && u.where != Where::Range;
    const bool readBack = u.where != Where::Readback;
    const uint32_t O = b.readback(kWhole);
    if (written) b.compute({{S, W, kStageCompute}});
    if (!readBack) b.compute({{O, W, kStageCompute}});
    else if (range) b.compute({{O, W, kStageCompute}});
    else b.compute({{S, R, kStageCompute}, {O, W, kStageCompute}});
    const PassGraph g = b.build();
    Bindings bind;
    if (u.where == Where::Product) {
        bind.slots.resize(g.slots.size());
        bind.slots[S].product = d.product(d.derivedBudget(), {{SlotKind::Bytes, u.bytes, {}, "words"}}, "guarded");
    }
    auto f = testkit::admit(d, g);
    EXPECT_TRUE(f);
    if (u.where == Where::Stream) {
        const auto s = f->stream(g.slots[S].key, u.bytes).bytes;
        EXPECT_EQ(s.size(), u.bytes);
        for (std::byte& x : s) x = std::byte(7);
    }
    auto r = d.record(f, g, bind);
    EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    const Pin pin = range ? r->pin(range) : Pin{};
    const Serial s = recordAndSubmit(d, r, g, 0, *f, [&](List& l, uint32_t p, Frame&) {
        PassEncoder* e = l.compute(p);
        if (!e) return false;
        WritePush w;
        if (written && p == 0) {
            w.dst = uint64_t(int64_t(e->address(0)) + u.from), w.n = u.write ? kN : kN / 2;
            e->dispatch(&write, &w, sizeof w, w.n / 64);
        } else if (!readBack) {
            w.dst = e->address(0), w.n = kN;
            e->dispatch(&write, &w, sizeof w, w.n / 64);
        } else {
            w.src = range ? pin.address : e->address(0), w.dst = e->address(range ? 0 : 1);
            w.src = uint64_t(int64_t(w.src) + (u.write ? 0 : u.from));
            w.n = u.write ? kN / 2 : kN, w.scale = 1;
            e->dispatch(&read, &w, sizeof w, w.n / 64);
        }
        e->end();
        return true;
    });
    EXPECT_NE(s, 0u) << r->refusal();
    if (s) (void)outcomeOf(d, s);  // a report fails what was in flight, as any error does
    f->release();
    std::vector<std::string> out;
    for (const Incident& i : d.errors(before).incidents) out.push_back(i.codeName + ": " + i.text);
    return out;
}

const Use kUses[] = {{Where::Scratch, true},  {Where::Scratch, false}, {Where::Readback, true}, {Where::Stream, false},
                     {Where::Range, false},   {Where::Product, true},  {Where::Product, false}};

DeviceOptions guarded() {
    DeviceOptions o = testkit::options();
    o.guard = true;
    return o;
}

#define PLD_GUARD_OPEN(d)                                                                                              \
    if (testkit::options().backend != Backend::Vulkan || !testkit::options().validation)                               \
        GTEST_SKIP() << "the guard is Vulkan's, under validation";                                                     \
    PLD_GPU_OPEN(d, guarded());                                                                                        \
    Kernels k(*d);                                                                                                     \
    auto write = k.compute(shaders::basics(), "csWrite"), read = k.compute(shaders::basics(), "csScaleAdd");           \
    ASSERT_TRUE(write && read)

TEST(Guard, OneThatCannotGuardSaysSoAndDoesNotOpen) {
    DeviceOptions o = guarded();
    if (o.backend == Backend::Vulkan) o.validation = false;
    std::string why;
    EXPECT_EQ(Device::create(o, &why), nullptr);
    EXPECT_NE(why.find("DeviceOptions::guard"), std::string::npos) << why;
}

TEST(Guard, TheLastBytePasses) {
    PLD_GUARD_OPEN(d);
    for (const Use& u : kUses) {
        const auto said = run(*d, *write, *read, u);
        EXPECT_TRUE(said.empty()) << name(u.where) << (u.write ? ", written: " : ", read: ") << said.front();
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

TEST(Guard, OneBytePastIsReportedInEveryKindOfMemory) {
    PLD_GUARD_OPEN(d);
    for (Use u : kUses) {
        u.bytes = kWhole - 1;
        const auto said = run(*d, *write, *read, u);
        EXPECT_FALSE(said.empty()) << name(u.where) << (u.write ? ", written" : ", read");
        if (!said.empty()) EXPECT_NE(said.front().find("Out of bounds"), std::string::npos) << said.front();
    }
}

TEST(Guard, AWordBeforeTheStartIsReported) {
    PLD_GUARD_OPEN(d);
    for (Use u : kUses) {
        u.from = -4;
        const auto said = run(*d, *write, *read, u);
        EXPECT_FALSE(said.empty()) << name(u.where) << (u.write ? ", written" : ", read");
    }
}

// The same of a fragment's read and of a kernel's atomic, which are other instructions than a kernel's load and store.
TEST(Guard, AFragmentsReadAndAnAtomicAreCheckedToo) {
    PLD_GUARD_OPEN(d);
    auto draw = k.render(shaders::basics(), "vsFull", "fsValue", Format::R32Uint);
    auto bump = k.compute(shaders::forms(), "csBump");
    ASSERT_TRUE(draw && bump);
    uint32_t salt = 0;  // of a counter that is past its capacity, so that the request is refused and only counted
    while (mix(0, 0, salt, 0) <= mix(1, 0, salt, 1)) ++salt;
    const auto reports = [&](uint64_t word, uint64_t counter) {
        const uint64_t before = d->errorCount();
        Builder b;
        const uint32_t S = b.stream(word), C = b.scratch(counter), P = b.scratch(64);
        const uint32_t T = b.texture(kTexColorTarget | kTexCopySrc, Format::R32Uint, 16, 16), RB = b.readback(16 * 16 * 4);
        b.render({{T, W, kStageColorTarget}, {S, R, kStageFragment}});
        b.copy(T, RB);
        b.compute({{C, W, kStageCompute}});
        b.compute({{C, RW, kStageCompute}, {P, W, kStageCompute}});
        const PassGraph g = b.build();
        auto f = testkit::admit(*d, g);
        for (std::byte& x : f->stream(g.slots[S].key, word).bytes) x = std::byte(1);
        auto r = d->record(f, g);
        EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        const Serial s = recordAndSubmit(*d, r, g, 0, *f, [&](List& l, uint32_t p, Frame&) {
            if (p == 1) return l.copy(p, 0, 0, 0);
            Attachment a;
            PassEncoder* e = p == 0 ? l.render(p, {&a, 1}, {0, 0, 16, 16}) : l.compute(p);
            if (!e) return false;
            if (p == 0) {
                const DrawPush w{e->address(1), 0, 1};
                e->draw(draw.get(), &w, sizeof w, 3);
            } else if (p == 2) {
                WritePush w;
                w.dst = e->address(0), w.n = 2, w.salt = salt;
                e->dispatch(write.get(), &w, sizeof w, 1);
            } else {
                const BumpPush w{e->address(0), e->address(1), 1, 2};
                e->dispatch(bump.get(), &w, sizeof w, 1);
            }
            e->end();
            return true;
        });
        EXPECT_NE(s, 0u) << r->refusal();
        if (s) (void)outcomeOf(*d, s);
        f->release();
        std::string said;
        for (const Incident& i : d->errors(before).incidents) said += i.text + "\n";
        return said;
    };
    EXPECT_EQ(reports(4, 16), "");
    EXPECT_NE(reports(3, 16), "") << "a fragment's read past the end";
    EXPECT_NE(reports(4, 11), "") << "an atomic past the end";
}

// An owner that waits for room records into the same frame again and again. What a refused recording placed goes with it.
TEST(Guard, AFrameRefusedAgainAndAgainGathersNoBuffers) {
    PLD_GUARD_OPEN(d);
    Builder small, large;
    small.compute({{small.scratch(kWhole), W, kStageCompute}});
    const uint32_t A = large.scratch(kWhole), B = large.scratch(uint64_t(1) << 20);
    large.compute({{A, W, kStageCompute}, {B, W, kStageCompute}});
    const PassGraph fits = small.build(), doesNot = large.build();
    auto f = testkit::admit(*d, fits);
    ASSERT_TRUE(f);
    const size_t buffers = size_t(testkit::DriverClass::Buffer);
    const auto held = [&] {
        d->reclaim();
        const testkit::DriverCounts c = testkit::driverCounts();
        int64_t n = 0;
        for (size_t r = 0; r < testkit::kRoles; ++r) n += int64_t(c.madeOf[buffers][r]) - int64_t(c.releasedOf[buffers][r]);
        return n;
    };
    ASSERT_EQ(d->record(f, doesNot)->state(), RecordingState::Refused);
    const uint64_t made = testkit::driverCounts().madeOnFramePath(testkit::DriverClass::Buffer);
    const int64_t first = held();
    for (int i = 0; i < 20; ++i) ASSERT_EQ(d->record(f, doesNot)->state(), RecordingState::Refused);
    EXPECT_GE(testkit::driverCounts().madeOnFramePath(testkit::DriverClass::Buffer), made + 20)
        << "no recording placed its first slot: the case shows nothing";
    EXPECT_EQ(held(), first);
    f->release();
}

// In a process of its own, whose limits these are. 0: two devices at once each did a frame's work with no report, from
// a soft limit that holds one's fences at most. 1: not so.
[[noreturn]] void twoDevicesFromALowSoftLimit() {
    rlimit l{};
    getrlimit(RLIMIT_NOFILE, &l);
    l.rlim_cur = std::min<rlim_t>(l.rlim_max, 768);
    setrlimit(RLIMIT_NOFILE, &l);
    std::string why;
    auto a = testkit::open(guarded(), &why), b = testkit::open(guarded(), &why);
    if (!a || !b) std::fprintf(stderr, "no device: %s\n", why.c_str()), std::_Exit(1);
    for (Device* d : {a.get(), b.get(), a.get()}) {
        auto write = d->computePipeline({shaders::basics(), "csWrite", "w"});
        auto read = d->computePipeline({shaders::basics(), "csScaleAdd", "r"});
        if (!run(*d, *write, *read, {Where::Scratch, true}).empty()) std::_Exit(1);
        d->wait(d->mark());
    }
    std::_Exit(0);
}
[[noreturn]] void openUnderAHardLimitOf600() {
    const rlimit l{600, 600};
    setrlimit(RLIMIT_NOFILE, &l);
    std::string why;
    auto d = testkit::open(guarded(), &why);
    std::fprintf(stderr, "%s\n", d ? "opened" : why.c_str());
    std::_Exit(d ? 1 : 0);
}

TEST(GuardDeathTest, TheLayersFencesFitTheProcessLimitOnOpenFilesOrTheDeviceDoesNotOpen) {
    {
        PLD_GUARD_OPEN(d);
        if (d->facts().executor == Executor::Cpu) GTEST_SKIP() << "a CPU driver's fences are no files";
    }
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(twoDevicesFromALowSoftLimit(), ::testing::ExitedWithCode(0), "");
    EXPECT_EXIT(openUnderAHardLimitOf600(), ::testing::ExitedWithCode(0), "RLIMIT_NOFILE\\) is 600");
}

}  // namespace
}  // namespace palladion::gpu::battery
