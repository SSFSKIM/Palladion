// The delivery group on a GPU (the plan's M3d; gpu.h, Incident, SegmentEvent's final settlement, ProductState's
// record-time refusals, ResidentRange::uploadSerial, Recording::holdReadback): the frame loop's named cases that live at
// the layer's boundary, on every executor (the trace device's flows in pld_gpu_battery_flow, and the GPUs' battery).
// core_test.cpp's Delivery.* hold the cases only a test that plays the GPU can force (a device's verdict of several
// errors, a timeout, a count held before its delivery).
#include "flow.h"

#include <atomic>
#include <cstdlib>
#include <thread>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;
constexpr uint32_t kN = 4096;

struct ProducerG {  // writes product slot P (produced)
    PassGraph g;
    uint32_t P = 0;
    ProducerG() {
        Builder b;
        P = b.product(true, kN * 4);
        b.compute({{P, W, kStageCompute}});
        g = b.build();
    }
};
struct ReaderG {  // copies product slot P (read-only) into Readback slot RB
    PassGraph g;
    uint32_t P = 0, RB = 0;
    ReaderG() {
        Builder b;
        P = b.product(false, kN * 4);
        RB = b.readback(kN * 4);
        b.copy(P, RB);
        g = b.build();
    }
};
struct WriterG {  // writes Readback slot RB
    PassGraph g;
    uint32_t RB = 0;
    WriterG() {
        Builder b;
        RB = b.readback(kN * 4);
        b.compute({{RB, W, kStageCompute}});
        g = b.build();
    }
};

Bindings bindOne(const PassGraph& g, uint32_t slot, const std::shared_ptr<Product>& p) {
    Bindings b;
    b.slots.resize(g.slots.size());
    b.slots[slot].product = p;
    return b;
}
std::shared_ptr<Product> productOf(Device& d, const char* label) {
    return d.product(d.derivedBudget(), {{SlotKind::Bytes, kN * 4, {}, "words"}}, label);
}
RecordFn writeSalt(Pipeline& write, uint32_t salt) {
    return [&write, salt](List& l, uint32_t p, Frame&) {
        PassEncoder* e = l.compute(p);
        if (!e) return false;
        WritePush w;
        w.dst = e->address(0), w.n = kN, w.salt = salt;
        e->dispatch(&write, &w, sizeof w, kN / 64);
        e->end();
        return true;
    };
}
const RecordFn copyWords = [](List& l, uint32_t p, Frame&) { return l.copy(p, 0, 0, kN * 4); };

// A product's words, read back by a reader recorded and submitted alone (empty: not Completed).
std::vector<uint32_t> readProduct(Device& d, const std::shared_ptr<Product>& p) {
    const ReaderG rd;
    auto f = testkit::admit(d, rd.g);
    auto r = d.record(f, rd.g, bindOne(rd.g, rd.P, p));
    auto cap = Captured::on(r, {rd.RB});
    const Serial s = recordAndSubmit(d, r, rd.g, 0, *f, copyWords);
    const Outcome o = s ? outcomeOf(d, s) : Outcome::Failed;
    f->release();
    return o == Outcome::Completed ? words(cap->get()[0]) : std::vector<uint32_t>{};
}

// late-error-seeds-reader: an error with no scope counted inside a later hook of the producer's submission fails the
// product and the staged copy that submission carried (neither was Complete or Published before), and the submission;
// a reader recorded after is refused uncounted, and the range's pin refused.
TEST(Delivery, LateErrorSeedsReader) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    auto P = productOf(*d, "p");
    auto range = d->allocate(d->residentBudget(), kN * 4, "lut");
    auto staged = d->stage(range);
    ASSERT_FALSE(staged->bytes().empty());
    ASSERT_TRUE(staged->commit());
    const ProducerG pg;
    const WriterG wg;
    auto fp = testkit::admit(*d, pg.g), fw = testkit::admit(*d, wg.g);
    auto prod = d->record(fp, pg.g, bindOne(pg.g, pg.P, P));
    auto other = d->record(fw, wg.g);
    std::atomic<int> producingInHook{0};
    other->onSegment([&](SegmentEvent&) {
        producingInHook = P->state() == ProductState::Producing;
        testkit::raiseUnscoped(*d, "late, after the producer's hook (the battery's)");
    });
    ASSERT_TRUE(recordList(*prod, pg.g, 0, *fp, writeSalt(*write, 5)));
    ASSERT_TRUE(recordList(*other, wg.g, 0, *fw, writeSalt(*write, 6)));
    const SegmentRef pack[] = {{prod, 0}, {other, 0}};
    const Serial s = d->submit(pack);
    ASSERT_NE(s, 0u);
    // The copy rides this submission, or the transfer queue's own where it took it at commit.
    EXPECT_NE(range->uploadSerial(), 0u);
    EXPECT_EQ(outcomeOf(*d, s), Outcome::Failed);
    d->wait(d->mark());
    EXPECT_EQ(producingInHook.load(), 1) << "the product was Complete before the final settlement";
    EXPECT_EQ(P->state(), ProductState::Failed);
    if (range->uploadSerial() == s) EXPECT_EQ(range->state(), RangeState::Failed);
    const uint64_t counted = d->errorCount();
    EXPECT_EQ(counted, 1u);
    const ReaderG rd;
    auto fr = testkit::admit(*d, rd.g);
    auto reader = d->record(fr, rd.g, bindOne(rd.g, rd.P, P));
    EXPECT_EQ(reader->state(), RecordingState::Refused);
    if (range->uploadSerial() == s) EXPECT_FALSE(reader->pin(range).ok());
    EXPECT_EQ(d->errorCount(), counted) << "a dependent's refusal was counted";
    for (auto& f : {fp, fw, fr}) f->release();
}

// The same injection inside the producer's onDone comes after the final settlement: the submission is Completed, its
// product Complete with its bytes, and the error is the next submission of work's.
TEST(Delivery, AnErrorInsideOnDoneComesAfterTheSettlement) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    auto P = productOf(*d, "p");
    const ProducerG pg;
    auto fp = testkit::admit(*d, pg.g);
    auto prod = d->record(fp, pg.g, bindOne(pg.g, pg.P, P));
    std::atomic<int> completeAtDone{0};
    prod->onDone([&](const Completion&) {
        completeAtDone = P->state() == ProductState::Complete;
        testkit::raiseUnscoped(*d, "inside onDone (the battery's)");
    });
    const Serial s = recordAndSubmit(*d, prod, pg.g, 0, *fp, writeSalt(*write, 11));
    ASSERT_NE(s, 0u);
    EXPECT_EQ(outcomeOf(*d, s), Outcome::Completed);
    d->wait(d->mark());
    EXPECT_EQ(completeAtDone.load(), 1);
    EXPECT_EQ(P->state(), ProductState::Complete);
    const IncidentRead rd = d->errors(0);
    ASSERT_EQ(rd.incidents.size(), 1u);
    EXPECT_TRUE(rd.incidents[0].pendingNext);
    EXPECT_TRUE(readProduct(*d, P).empty()) << "the next submission did not carry the pending incident";
    EXPECT_FALSE(d->errors(0).incidents[0].pendingNext);
    fp->release();
}

// mixed-pack-innocent-head: an innocent producer packed with a producer its owner rejects and a reader of the rejected
// one: the innocent product is Complete with the bytes it has when submitted alone; the dependent is Invalidated,
// uncounted, in the pack and in a later submission; the submission is Failed with no incident.
TEST(Delivery, MixedPackInnocentHead) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    const ProducerG pg;
    const ReaderG rd;
    // Alone.
    auto alone = productOf(*d, "alone");
    {
        auto f = testkit::admit(*d, pg.g);
        auto r = d->record(f, pg.g, bindOne(pg.g, pg.P, alone));
        ASSERT_EQ(outcomeOf(*d, recordAndSubmit(*d, r, pg.g, 0, *f, writeSalt(*write, 9))), Outcome::Completed);
        f->release();
    }
    const std::vector<uint32_t> aloneWords = readProduct(*d, alone);
    ASSERT_FALSE(aloneWords.empty());
    if (testkit::runsKernels(*d)) EXPECT_EQ(aloneWords, written(kN, 9));
    for (bool rejectedFirst : {false, true}) {
        SCOPED_TRACE(rejectedFirst ? "the rejected producer first" : "the innocent producer first");
        auto A = productOf(*d, "innocent"), B = productOf(*d, "rejected");
        auto fa = testkit::admit(*d, pg.g), fb = testkit::admit(*d, pg.g), fd = testkit::admit(*d, rd.g),
             fl = testkit::admit(*d, rd.g);
        auto innocent = d->record(fa, pg.g, bindOne(pg.g, pg.P, A));
        auto rejected = d->record(fb, pg.g, bindOne(pg.g, pg.P, B));
        auto dependent = d->record(fd, rd.g, bindOne(rd.g, rd.P, B));
        auto later = d->record(fl, rd.g, bindOne(rd.g, rd.P, B));
        rejected->onSegment([](SegmentEvent& e) { e.reject("the pool overflowed (the battery's)"); });
        std::atomic<int> innocentSeg{-1}, dependentSeg{-1}, innocentDone{-1};
        innocent->onSegment([&](SegmentEvent& e) { innocentSeg = int(e.completion().outcome); });
        dependent->onSegment([&](SegmentEvent& e) { dependentSeg = int(e.completion().outcome); });
        innocent->onDone([&](const Completion& c) { innocentDone = int(c.outcome); });
        ASSERT_TRUE(recordList(*innocent, pg.g, 0, *fa, writeSalt(*write, 9)));
        ASSERT_TRUE(recordList(*rejected, pg.g, 0, *fb, writeSalt(*write, 3)));
        ASSERT_TRUE(recordList(*dependent, rd.g, 0, *fd, copyWords));
        ASSERT_TRUE(recordList(*later, rd.g, 0, *fl, copyWords));
        std::vector<SegmentRef> pack;
        if (rejectedFirst) pack = {{rejected, 0}, {innocent, 0}, {dependent, 0}};
        else pack = {{innocent, 0}, {rejected, 0}, {dependent, 0}};
        const Serial s = d->submit(pack);
        ASSERT_NE(s, 0u);
        Completion c;
        try {
            c = d->wait(s);
        } catch (const SubmissionFailed& e) {
            c.outcome = e.outcome;
        }
        d->wait(d->mark());
        EXPECT_EQ(c.outcome, Outcome::Failed);
        EXPECT_EQ(innocentSeg.load(), int(Outcome::Completed));
        EXPECT_EQ(innocentDone.load(), int(Outcome::Completed));
        EXPECT_EQ(dependentSeg.load(), int(Outcome::Invalidated));
        EXPECT_EQ(A->state(), ProductState::Complete);
        EXPECT_EQ(B->state(), ProductState::Failed);
        const SegmentRef laterRef{later, 0};
        const Serial sl = d->submit({&laterRef, 1});
        ASSERT_NE(sl, 0u) << later->refusal();
        EXPECT_EQ(outcomeOf(*d, sl), Outcome::Invalidated);
        EXPECT_EQ(readProduct(*d, A), aloneWords) << "the innocent neighbour's bytes differ from its own alone";
        for (auto& f : {fa, fb, fd, fl}) f->release();
    }
    EXPECT_EQ(d->errorCount(), 0u) << "a rejection and its dependents count nothing";
}

// One verdict of the device over a pack of three recordings is one incident, carried by each segment's event by the
// same id (observations in hooks are not added up).
TEST(Delivery, OneVerdictOverAPackIsOneIncident) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    const WriterG wg;
    std::vector<std::shared_ptr<Frame>> fs;
    std::vector<std::shared_ptr<Recording>> rs;
    std::vector<std::vector<uint64_t>> seen(3);
    std::vector<SegmentRef> pack;
    for (int i = 0; i < 3; ++i) {
        fs.push_back(testkit::admit(*d, wg.g));
        rs.push_back(d->record(fs.back(), wg.g));
        rs.back()->onSegment([&seen, i](SegmentEvent& e) { seen[size_t(i)] = e.completion().incidents; });
        ASSERT_TRUE(recordList(*rs.back(), wg.g, 0, *fs.back(), writeSalt(*write, uint32_t(20 + i))));
        pack.push_back({rs.back(), 0});
    }
    ASSERT_TRUE(testkit::armNext(*d, testkit::Hook::FailSubmission));
    const Serial s = d->submit(pack);
    ASSERT_NE(s, 0u);
    EXPECT_EQ(outcomeOf(*d, s), Outcome::Failed);
    d->wait(d->mark());
    const IncidentRead rd = d->errors(0);
    ASSERT_EQ(rd.incidents.size(), 1u);
    EXPECT_EQ(rd.incidents[0].scope, IncidentScope::Submission);
    EXPECT_EQ(rd.incidents[0].serials, std::vector<Serial>{s});
    for (const auto& v : seen) EXPECT_EQ(v, std::vector<uint64_t>{rd.incidents[0].id});
    std::printf("[gpu-battery] %s: the device's verdict: %s, %s %lld (%s)\n", testkit::executor().c_str(),
                incidentSourceName(rd.incidents[0].source), incidentDomainName(rd.incidents[0].domain),
                (long long)rd.incidents[0].code, rd.incidents[0].codeName.c_str());
    for (auto& f : fs) f->release();
}

// unscoped-idle: an error with nothing outstanding is pending, passes a mark by, and the next submission of work
// carries it (its serial added once, not counted again).
TEST(Delivery, UnscopedIdle) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    d->wait(d->mark());
    testkit::raiseUnscoped(*d, "with nothing outstanding (the battery's)");
    ASSERT_TRUE(d->errors(0).incidents.at(0).pendingNext);
    EXPECT_NO_THROW(d->wait(d->mark()));
    const WriterG wg;
    auto f = testkit::admit(*d, wg.g);
    auto r = d->record(f, wg.g);
    const Serial s = recordAndSubmit(*d, r, wg.g, 0, *f, writeSalt(*write, 2));
    ASSERT_NE(s, 0u);
    EXPECT_EQ(outcomeOf(*d, s), Outcome::Failed);
    const IncidentRead rd = d->errors(0);
    ASSERT_EQ(rd.incidents.size(), 1u);
    EXPECT_FALSE(rd.incidents[0].pendingNext);
    EXPECT_EQ(rd.incidents[0].serials, std::vector<Serial>{s});
    EXPECT_EQ(d->errorCount(), 1u);
    f->release();
}

// debt-ride: a queued copy rides the next submission of work, whoever's (or the transfer queue's own at commit), which
// uploadSerial names from then; the range is Published at that submission's final outcome.
TEST(Delivery, DebtRide) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    auto range = d->allocate(d->residentBudget(), kN * 4, "lut");
    auto staged = d->stage(range);
    ASSERT_FALSE(staged->bytes().empty());
    ASSERT_TRUE(staged->commit());
    EXPECT_FALSE(staged->commit()) << "nothing to commit";
    const Serial atCommit = range->uploadSerial();
    const WriterG wg;
    auto f = testkit::admit(*d, wg.g);
    auto r = d->record(f, wg.g);
    const Serial s = recordAndSubmit(*d, r, wg.g, 0, *f, writeSalt(*write, 4));
    ASSERT_NE(s, 0u);
    if (atCommit) EXPECT_LT(atCommit, s) << "the transfer queue's own submission";
    else EXPECT_EQ(range->uploadSerial(), s) << "the frame's submission carries the queued copy";
    std::printf("[gpu-battery] %s: the copy rode %s\n", testkit::executor().c_str(),
                atCommit ? "the transfer queue's own submission" : "the next frame's submission");
    EXPECT_EQ(outcomeOf(*d, s), Outcome::Completed);
    d->wait(range->uploadSerial());
    EXPECT_EQ(range->state(), RangeState::Published);
    auto r2 = d->allocate(d->residentBudget(), kN * 4, "lut2");
    auto st2 = d->stage(r2);
    ASSERT_TRUE(st2->commit());
    const Serial fl = d->flushUploads();
    EXPECT_EQ(r2->uploadSerial(), fl);
    d->wait(fl);
    EXPECT_EQ(r2->state(), RangeState::Published);
    f->release();
}

// The readback hold on a GPU: bytes held in the hook stay the kernel's words while later frames of the same shape, which
// would take the chunk, run and write other words; the drop gives the chunk back.
TEST(Delivery, AReadbackHoldKeepsItsBytesWhileLaterFramesRun) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    const WriterG wg;
    auto f = testkit::admit(*d, wg.g);
    auto r = d->record(f, wg.g);
    std::unique_ptr<ReadbackHold> hold;
    r->onSegment([&](SegmentEvent&) { hold = r->holdReadback(wg.RB); });
    const Serial s = recordAndSubmit(*d, r, wg.g, 0, *f, writeSalt(*write, 7));
    ASSERT_EQ(outcomeOf(*d, s), Outcome::Completed);
    d->wait(d->mark());
    ASSERT_TRUE(hold);
    r.reset();
    f->release();
    f.reset();
    const auto heldWords = [&] {
        const auto b = hold->bytes();
        return words(std::vector<uint8_t>(reinterpret_cast<const uint8_t*>(b.data()),
                                          reinterpret_cast<const uint8_t*>(b.data()) + b.size()));
    };
    const std::vector<uint32_t> before = heldWords();
    if (testkit::runsKernels(*d)) EXPECT_EQ(before, written(kN, 7));
    for (uint32_t i = 0; i < 4; ++i) {
        auto fi = testkit::admit(*d, wg.g);
        auto ri = d->record(fi, wg.g);
        ASSERT_EQ(outcomeOf(*d, recordAndSubmit(*d, ri, wg.g, 0, *fi, writeSalt(*write, 100 + i))), Outcome::Completed);
        fi->release();
    }
    d->wait(d->mark());
    EXPECT_EQ(heldWords(), before) << "a held chunk was written by a later frame";
    std::thread([&] { hold.reset(); }).join();  // the drop, from another thread
    EXPECT_EQ(d->errorCount(), 0u);
}

// On demand, Metal under shader validation, the mini only (PALLADION_GPU_FEEDBACK_PROBE=1): a store far outside any
// allocation in each of the two commits one Timestamp pass splits a submission into. The question it answers is whether
// shader validation reports such a store as a commit-feedback error that is not a loss, one per commit; if it does,
// each is its own incident with Metal's native domain and code. Unvalidated, the stores would land wherever the address
// points, so the case refuses to run without shader validation.
TEST(Delivery, ProbeAFeedbackErrorPerCommit) {
    const char* on = std::getenv("PALLADION_GPU_FEEDBACK_PROBE");
    if (!on || std::string(on) != "1") GTEST_SKIP() << "on demand: PALLADION_GPU_FEEDBACK_PROBE=1 (Metal, the mini)";
    const char* sv = std::getenv("MTL_SHADER_VALIDATION");
    if (testkit::executor() != "metal" || !sv || std::string(sv) != "1")
        GTEST_SKIP() << "Metal under MTL_SHADER_VALIDATION=1 only";
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    Builder b;
    const uint32_t A = b.scratch(256), B = b.scratch(256);
    b.compute({{A, W, kStageCompute}});
    b.timestamp();
    b.compute({{B, W, kStageCompute}});
    const PassGraph g = b.build();
    auto f = testkit::admit(*d, g);
    ASSERT_TRUE(f);
    auto r = d->record(f, g);
    List& l = *r->list(0);
    const auto stray = [&](uint32_t pass) {
        PassEncoder* e = l.compute(pass);
        ASSERT_TRUE(e);
        WritePush w;
        w.dst = e->address(0) + (uint64_t(1) << 36), w.n = 64, w.salt = 1;  // 64 GiB past its slot
        e->dispatch(write.get(), &w, sizeof w, 1);
        e->end();
    };
    stray(0);
    ASSERT_TRUE(l.timestamp(1));
    stray(2);
    ASSERT_TRUE(l.end());
    const SegmentRef ref{r, 0};
    const Serial s = d->submit({&ref, 1});
    ASSERT_NE(s, 0u) << r->refusal();
    Completion c;
    try {
        c = d->wait(s);
    } catch (const SubmissionFailed& e) {
        c.outcome = e.outcome;
    }
    d->wait(d->mark());
    const IncidentRead rd = d->errors(0);
    std::printf("[gpu-battery] %s: feedback probe: outcome %d, %zu incident(s)\n", testkit::executor().c_str(),
                int(c.outcome), rd.incidents.size());
    for (const Incident& i : rd.incidents)
        std::printf("[gpu-battery]   #%llu %s %s %lld (%s) serials %zu: %s\n", (unsigned long long)i.id,
                    incidentSourceName(i.source), incidentDomainName(i.domain), (long long)i.code, i.codeName.c_str(),
                    i.serials.size(), i.text.c_str());
    f->release();
}

}  // namespace
}  // namespace palladion::gpu::battery
