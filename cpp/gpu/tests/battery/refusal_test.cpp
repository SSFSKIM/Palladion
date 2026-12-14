// What a refusal does on a GPU (the plan's M3, "Refusal" and "Refusal and drop with work in flight"; the design's
// binding item "A refused upload fails its dependents"; gpu.h, "Uploads, and what a refusal does"): an upload that
// cannot be staged leaves its range with no address, so the pass that reads it cannot be opened and the recording is
// Refused by name; nothing of it runs and nothing stale is read; the next frame, after memory returns, renders the right
// bytes from the range uploaded afresh. A recording refused, or dropped, with a segment in flight releases nothing that
// segment uses before it completes.
#include "flow.h"

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;
constexpr uint32_t kSmall = 16384;  // words: 64 KiB
constexpr uint32_t kPoison = 0xDEADBEEFu;

std::shared_ptr<ResidentRange> stagedWords(Device& d, uint32_t words, uint32_t mul, uint32_t add, const char* label) {
    auto r = d.allocate(d.residentBudget(), uint64_t(words) * 4, label);
    EXPECT_EQ(r->state(), RangeState::Allocated) << r->refusal();
    auto st = d.stage(r);
    EXPECT_EQ(st->bytes().size(), uint64_t(words) * 4) << label;
    if (st->bytes().empty()) return r;
    for (uint32_t i = 0; i < words; ++i) reinterpret_cast<uint32_t*>(st->bytes().data())[i] = i * mul + add;
    st->commit();
    return r;
}

TEST(Refusal, AnUploadThatCannotBeStagedFailsItsDependentPassAndNothingStaleIsRead) {
    DeviceOptions o = testkit::options();
    o.poison = true, o.poisonPattern = kPoison;
    o.budgets.resident = 3ull << 20;  // small: the large upload's staging memory does not fit beside what is resident
    PLD_GPU_OPEN(d, o);
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite"), scaleAdd = k.compute(shaders::basics(), "csScaleAdd");
    ASSERT_TRUE(write && scaleAdd);
    const bool values = testkit::runsKernels(*d);
    // The small uploads fit and are published.
    auto small1 = stagedWords(*d, kSmall, 3, 1, "small 1"), small2 = stagedWords(*d, kSmall, 4, 2, "small 2");
    d->wait(d->flushUploads());
    ASSERT_EQ(small1->state(), RangeState::Published);
    // The large one: its range is made, with the pattern in it where the CPU reaches it (what it held before), and its
    // staging memory is refused by the resident budget.
    constexpr uint32_t kLarge = 3u << 17;  // words: 1.5 MiB
    auto large = d->allocate(d->residentBudget(), uint64_t(kLarge) * 4, "large");
    ASSERT_EQ(large->state(), RangeState::Allocated) << large->refusal();
    if (large->cpu())
        for (uint32_t i = 0; i < kLarge; ++i) reinterpret_cast<uint32_t*>(large->cpu())[i] = kPoison;
    EXPECT_TRUE(d->stage(large)->bytes().empty()) << "the large upload's staging memory was not refused";
    EXPECT_EQ(large->state(), RangeState::Allocated);
    // A frame: segment 0 reads a small range, segment 1 the large one.
    Builder b;
    const uint32_t O0 = b.readback(kSmall * 4), O1 = b.readback(kSmall * 4);
    b.compute({{O0, W, kStageCompute}});
    b.compute({{O1, W, kStageCompute}});
    b.lists({1}).segments({1});
    const PassGraph g = b.build();
    const Busy busy = submitBusy(*d, *write);
    auto f = testkit::admit(*d, g);
    ASSERT_TRUE(f);
    auto rec = d->record(f, g);
    std::vector<uint32_t> o1InHook;
    std::vector<std::string> events;
    std::mutex m;
    Recording* raw = rec.get();
    Device* dev = d.get();
    auto cap = Captured::on(rec, {O0}, [&, raw, dev](SegmentEvent& e) {
        std::lock_guard<std::mutex> l(m);
        events.push_back("segment " + std::to_string(e.segment()));
        auto bytes = testkit::slotBytes(*dev, *raw, O1);
        o1InHook.assign(reinterpret_cast<const uint32_t*>(bytes.data()),
                        reinterpret_cast<const uint32_t*>(bytes.data()) + bytes.size() / 4);
    });
    rec->onDone([&](const Completion&) {
        std::lock_guard<std::mutex> l(m);
        events.push_back("done");
    });
    const Pin p1 = rec->pin(small1);
    ASSERT_TRUE(p1.ok());
    auto scale = [&](uint64_t src) {
        return [&, src](List& l, uint32_t p, Frame&) {
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            WritePush w;
            w.dst = e->address(0), w.src = src, w.n = kSmall, w.scale = 1, w.salt = 0;
            e->dispatch(scaleAdd.get(), &w, sizeof w, kSmall / 64);
            e->end();
            return true;
        };
    };
    const Serial s0 = recordAndSubmit(*d, rec, g, 0, *f, scale(p1.address));
    ASSERT_NE(s0, 0u) << rec->refusal();
    // The large range has no address: its pin is refused, the recording with it, by name, and its pass cannot open.
    const Pin pl = rec->pin(large);
    EXPECT_FALSE(pl.ok());
    EXPECT_EQ(pl.address, 0u);
    EXPECT_EQ(rec->state(), RecordingState::Refused);
    EXPECT_NE(rec->refusal().find("'large'"), std::string::npos) << rec->refusal();
    EXPECT_FALSE(rec->list(1)->compute(1)) << "the dependent pass was opened";
    EXPECT_EQ(outcomeOf(*d, s0), Outcome::Completed) << "a segment submitted before the refusal completes as it would have";
    d->wait(d->mark());
    {
        std::lock_guard<std::mutex> l(m);
        EXPECT_EQ(events, (std::vector<std::string>{"segment 0", "done"}));
        ASSERT_EQ(o1InHook.size(), kSmall);
        for (uint32_t i = 0; i < kSmall; ++i) ASSERT_EQ(o1InHook[i], kPoison) << "the refused pass's output, word " << i;
    }
    if (values)
        for (uint32_t i = 0; i < kSmall; ++i) ASSERT_EQ(words(cap->get()[0])[i], i * 3 + 1) << i;
    f->release();
    // Memory returns (the small ranges retired, their last pins gone with the recording): the next frame uploads the
    // large range afresh and renders the right bytes.
    small1->retire(), small2->retire();
    small1.reset(), small2.reset();
    {
        auto st = d->stage(large);
        ASSERT_EQ(st->bytes().size(), uint64_t(kLarge) * 4) << "the staging memory still does not fit";
        for (uint32_t i = 0; i < kLarge; ++i) reinterpret_cast<uint32_t*>(st->bytes().data())[i] = i * 5 + 7;
        ASSERT_TRUE(st->commit());
    }
    Builder nb;
    const uint32_t NO = nb.readback(kSmall * 4);
    nb.compute({{NO, W, kStageCompute}});
    const PassGraph ng = nb.build();
    auto nf = testkit::admit(*d, ng);
    auto nr = d->record(nf, ng);
    auto ncap = Captured::on(nr, {NO});
    const Pin np = nr->pin(large);
    ASSERT_TRUE(np.ok()) << nr->refusal();
    EXPECT_EQ(outcomeOf(*d, recordAndSubmit(*d, nr, ng, 0, *nf, scale(np.address))), Outcome::Completed);
    EXPECT_EQ(large->state(), RangeState::Published);
    if (values)
        for (uint32_t i = 0; i < kSmall; ++i) ASSERT_EQ(words(ncap->get()[0])[i], i * 5 + 7) << i;
    nf->release();
    (void)busy;
    EXPECT_TRUE(testkit::noErrors(*d)) << "a refusal for memory is not an error";
}

// A recording whose first segment is submitted behind a delayed workload is refused (a growth under a small budget) or
// dropped. Another frame of the same reservation, admitted at once under the poison mode, would take any memory
// released early, and its binding would poison it; the first segment's readback still equals an undisturbed run's,
// onDone follows that segment's completion, and the surface the segment finished is not bound again before it.
void inFlight(bool drop) {
    DeviceOptions o = testkit::options();
    o.poison = true;
    PLD_GPU_OPEN(d, o);
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite"), mixK = k.compute(shaders::differential(), "csMix");
    ASSERT_TRUE(write && mixK);
    constexpr uint32_t kN = 4096, kStreamKey = 77, kWidth = 16;
    Budget* small = d->frameBudget().child("small", 1u << 20);
    auto surfaces = testkit::surfaces(*d, Format::R32Uint, kWidth, kWidth, 1);
    ASSERT_EQ(surfaces.size(), 1u);
    Builder b;
    const uint32_t S = b.scratch(kN * 4), RB0 = b.readback(kN * 4), SF = b.surface(Format::R32Uint, kWidth, kWidth);
    const uint32_t ST = b.stream(kN * 4, kStreamKey), RB1 = b.readback(kN * 4);
    b.compute({{S, W, kStageCompute}});
    b.copy(S, RB0);
    b.compute({{SF, W, kStageCompute}});
    b.handOff({SF});
    b.compute({{ST, R, kStageCompute}, {RB1, W, kStageCompute}});
    b.lists({4}).segments({1});
    const PassGraph g = b.build();
    Bindings bind;
    bind.slots.resize(g.slots.size());
    bind.slots[SF].surface = surfaces[0];
    Reservation need = d->need(g);
    const Reservation plain = need;
    need.surfaces = surfaces;
    const Busy busy = submitBusy(*d, *write);
    Admission a = d->admit(*small, need);
    ASSERT_TRUE(a.frame) << a.what;
    auto rec = d->record(a.frame, g, bind);
    ASSERT_EQ(rec->state(), RecordingState::Recording) << rec->refusal();
    std::vector<std::string> events;
    std::mutex m;
    auto cap = Captured::on(rec, {RB0}, [&](SegmentEvent& e) {
        std::lock_guard<std::mutex> l(m);
        events.push_back("segment " + std::to_string(e.segment()));
    });
    rec->onDone([&](const Completion&) {
        std::lock_guard<std::mutex> l(m);
        events.push_back("done");
    });
    Location sAt;
    const Serial s0 = recordAndSubmit(*d, rec, g, 0, *a.frame, [&](List& l, uint32_t p, Frame&) {
        if (p == 1) return l.copy(p, 0, 0, kN * 4);
        if (p == 3) return l.handOff(p);
        PassEncoder* e = l.compute(p);
        if (!e) return false;
        if (p == 0) {
            sAt = e->location(0);
            WritePush w;
            w.dst = e->address(0), w.n = kN, w.salt = 21;
            e->dispatch(write.get(), &w, sizeof w, kN / 64);
        } else {
            DiffPush dp;
            dp.n = kWidth * kWidth, dp.width = kWidth, dp.salt = 3, dp.flags = kWriteTex, dp.texOut = e->handle(0);
            e->dispatch(mixK.get(), &dp, sizeof dp, (kWidth * kWidth + 63) / 64);
        }
        e->end();
        return true;
    });
    ASSERT_NE(s0, 0u) << rec->refusal();
    if (drop) {
        rec->drop();
        EXPECT_EQ(rec->state(), RecordingState::Dropped);
    } else {
        // The CPU's stream data outgrew its estimate past what the small budget could ever hold.
        EXPECT_EQ(a.frame->grow(kStreamKey, 4u << 20, {}), Grow::Refused);
        EXPECT_EQ(rec->state(), RecordingState::Refused);
        EXPECT_NE(rec->refusal().find("stream slot"), std::string::npos) << rec->refusal();
    }
    const bool inFlightStill = d->finished() < s0;
    bool doneEarly = false;
    {
        std::lock_guard<std::mutex> l(m);
        doneEarly = !events.empty();
    }
    // Another frame of the same reservation, admitted at once, poisons what it binds; it takes other memory.
    Admission other = d->admit(*small, plain);
    ASSERT_TRUE(other.frame) << other.what;
    Builder ob;
    const uint32_t OS = ob.scratch(kN * 4), ORB = ob.readback(kN * 4);
    ob.compute({{OS, W, kStageCompute}});
    ob.copy(OS, ORB);
    const PassGraph og = ob.build();
    auto orec = d->record(other.frame, og);
    ASSERT_EQ(orec->state(), RecordingState::Recording) << orec->refusal();
    Location oAt;
    const Serial so = recordAndSubmit(*d, orec, og, 0, *other.frame, [&](List& l, uint32_t p, Frame&) {
        if (p == 1) return l.copy(p, 0, 0, kN * 4);
        PassEncoder* e = l.compute(p);
        if (!e) return false;
        oAt = e->location(0);
        WritePush w;
        w.dst = e->address(0), w.n = kN, w.salt = 22;
        e->dispatch(write.get(), &w, sizeof w, kN / 64);
        e->end();
        return true;
    });
    EXPECT_FALSE(sAt.buffer == oAt.buffer && sAt.offset == oAt.offset) << "the other frame took the in-flight frame's memory";
    // The surface the in-flight segment finished cannot be bound again before that segment completes.
    Builder cb;
    const uint32_t CSF = cb.surface(Format::R32Uint, kWidth, kWidth);
    cb.compute({{CSF, W, kStageCompute}});
    cb.handOff({CSF});
    const PassGraph cg = cb.build();
    Bindings cbind;
    cbind.slots.resize(1);
    cbind.slots[0].surface = surfaces[0];
    uint64_t expectedErrors = 0;
    bool boundEarly = false;
    {
        auto early = d->record(a.frame, cg, cbind);
        if (early->state() == RecordingState::Refused) {
            ++expectedErrors;
            EXPECT_NE(early->refusal().find("not held by this frame"), std::string::npos) << early->refusal();
        } else {
            // Only once the segment completed (a run where it was quick); then its owner lets it go.
            EXPECT_GE(d->finished(), s0) << "a surface was bound again before the segment that finished it completed";
            early->drop();
            boundEarly = true;
        }
    }
    EXPECT_EQ(outcomeOf(*d, s0), Outcome::Completed) << "the submitted segment completes as it would have";
    EXPECT_EQ(outcomeOf(*d, so), Outcome::Completed);
    d->wait(d->mark());
    {
        std::lock_guard<std::mutex> l(m);
        EXPECT_EQ(events, (std::vector<std::string>{"segment 0", "done"}));
    }
    if (inFlightStill) EXPECT_FALSE(doneEarly) << "onDone came before the submitted segment completed";
    if (testkit::runsKernels(*d)) {
        EXPECT_TRUE(inFlightStill) << "the segment had completed before the refusal: the case says less";
        EXPECT_EQ(words(cap->get()[0]), written(kN, 21)) << "the in-flight segment's readback was disturbed";
    }
    std::printf("[gpu-battery] %s: %s with its first segment %s\n", testkit::executor().c_str(), drop ? "dropped" : "refused",
                inFlightStill ? "in flight" : "already complete");
    // After it completed, the frame's next graph may write the surface again (it was not given).
    if (!boundEarly) EXPECT_EQ(surfaces[0]->state(), SurfaceState::Finished);
    auto again = d->record(a.frame, cg, cbind);
    EXPECT_EQ(again->state(), RecordingState::Recording) << again->refusal();
    again->drop();
    a.frame->release();
    other.frame->release();
    (void)busy;
    d->wait(d->mark());
    EXPECT_EQ(d->errorCount(), expectedErrors) << "the early binding's refusal, and nothing else";
}

TEST(Refusal, ARecordingRefusedWithASegmentInFlightReleasesNothingThatSegmentUsesBeforeItCompletes) { inFlight(false); }
TEST(Refusal, ARecordingDroppedWithASegmentInFlightReleasesNothingThatSegmentUsesBeforeItCompletes) { inFlight(true); }

}  // namespace
}  // namespace palladion::gpu::battery
