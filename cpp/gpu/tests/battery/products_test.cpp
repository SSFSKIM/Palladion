// Shared-derived products on a GPU (the plan's M3, "Products"; gpu.h, Product and SegmentEvent): a second producer and
// a reader submitted before its producer are refused; a producing segment that fails, or that its owner rejects,
// invalidates every reader, whose bytes are never returned, and the product is produced again; a product whose last
// write is in its recording's first segment is read as complete while that recording's later segments run, and their
// rejection does not fail it; a kept slot settled before a rejection is carried with its bytes. The generator's
// products in their three states are in differential_test.cpp.
#include "flow.h"

#include <atomic>
#include <chrono>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;
constexpr uint32_t kN = 4096;

// A graph that writes product slot P (produced) with csWrite's words for a salt.
struct Producer {
    PassGraph g;
    uint32_t P = 0;
    Producer() {
        Builder b;
        P = b.product(true, kN * 4);
        b.compute({{P, W, kStageCompute}});
        g = b.build();
    }
};
// A graph that copies product slot P (read-only) into its Readback slot RB.
struct Reader {
    PassGraph g;
    uint32_t P = 0, RB = 0;
    Reader() {
        Builder b;
        P = b.product(false, kN * 4);
        RB = b.readback(kN * 4);
        b.copy(P, RB);
        g = b.build();
    }
};

Bindings bindProduct(const PassGraph& g, uint32_t slot, const std::shared_ptr<Product>& p) {
    Bindings b;
    b.slots.resize(g.slots.size());
    b.slots[slot].product = p;
    return b;
}

RecordFn writeWith(Pipeline& write, uint32_t salt) {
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
const RecordFn copyAll = [](List& l, uint32_t p, Frame&) { return l.copy(p, 0, 0, kN * 4); };

std::shared_ptr<Product> makeProduct(Device& d, const char* label) {
    return d.product(d.derivedBudget(), {{SlotKind::Bytes, kN * 4, {}, "words"}}, label);
}

TEST(Products, ASecondProducerAndAReaderSubmittedBeforeItsProducerAreRefused) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    auto P = makeProduct(*d, "p");
    const Producer prod;
    const Reader rd;
    // A reader recorded before any producer: its segment cannot be submitted, and its refusal names no producer.
    auto f0 = testkit::admit(*d, rd.g);
    auto early = d->record(f0, rd.g, bindProduct(rd.g, rd.P, P));
    ASSERT_EQ(early->state(), RecordingState::Recording) << early->refusal();
    EXPECT_EQ(recordAndSubmit(*d, early, rd.g, 0, *f0, copyAll), 0u);
    EXPECT_NE(early->refusal().find("which nothing had produced when this recording bound it"), std::string::npos)
        << early->refusal();
    // The producer, recorded; a second one is refused at record.
    auto fp = testkit::admit(*d, prod.g);
    auto rp = d->record(fp, prod.g, bindProduct(prod.g, prod.P, P));
    ASSERT_EQ(rp->state(), RecordingState::Recording) << rp->refusal();
    EXPECT_EQ(P->state(), ProductState::Producing);
    auto fp2 = testkit::admit(*d, prod.g);
    auto second = d->record(fp2, prod.g, bindProduct(prod.g, prod.P, P));
    EXPECT_EQ(second->state(), RecordingState::Refused);
    EXPECT_NE(second->refusal().find("already has a producer"), std::string::npos) << second->refusal();
    // A reader recorded now, submitted before the producer: refused.
    auto f1 = testkit::admit(*d, rd.g);
    auto r1 = d->record(f1, rd.g, bindProduct(rd.g, rd.P, P));
    EXPECT_EQ(recordAndSubmit(*d, r1, rd.g, 0, *f1, copyAll), 0u);
    EXPECT_NE(r1->refusal().find("before its producer is submitted"), std::string::npos) << r1->refusal();
    // The producer, then a reader: its bytes.
    ASSERT_NE(recordAndSubmit(*d, rp, prod.g, 0, *fp, writeWith(*write, 17)), 0u) << rp->refusal();
    auto f2 = testkit::admit(*d, rd.g);
    auto r2 = d->record(f2, rd.g, bindProduct(rd.g, rd.P, P));
    auto cap = Captured::on(r2, {rd.RB});
    const Serial s2 = recordAndSubmit(*d, r2, rd.g, 0, *f2, copyAll);
    ASSERT_NE(s2, 0u) << r2->refusal();
    EXPECT_EQ(outcomeOf(*d, s2), Outcome::Completed);
    EXPECT_EQ(P->state(), ProductState::Complete);
    if (testkit::runsKernels(*d)) EXPECT_EQ(words(cap->get()[0]), written(kN, 17));
    // A complete product has its producer: a third is refused.
    auto f3 = testkit::admit(*d, prod.g);
    EXPECT_EQ(d->record(f3, prod.g, bindProduct(prod.g, prod.P, P))->state(), RecordingState::Refused);
    for (auto& f : {f0, fp, fp2, f1, f2, f3}) f->release();
    // Four refusals by rule, each a counted error: the early reader's submit, the second producer, the reader
    // submitted before its producer, the third producer.
    EXPECT_EQ(d->errorCount(), 4u);
}

// A producing segment that fails (the device's verdict) or that its owner rejects: every reader submitted behind it is
// Invalidated and gets no bytes; the product is Failed and is produced again, at the same size, by a new recording.
void failedProducer(bool reject) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    auto P = makeProduct(*d, "p");
    const Producer prod;
    const Reader rd;
    // Work ahead of the producer keeps it in flight while its readers are recorded; submitted before the failure is
    // armed, so the failure falls on the producer. Its hook holds delivery until the readers are submitted (delivery is
    // in serial order, so the producer settles after them on every device, the trace flow under a slow host included).
    const auto readersIn = std::make_shared<std::atomic<bool>>(false);
    struct Let {  // a failed assertion below returns early: the hold goes then too, so the device can drain
        std::atomic<bool>& in;
        ~Let() { in = true; }
    } let{*readersIn};
    const Busy busy = submitBusy(*d, *write, 1u << 18, 20000, [readersIn](SegmentEvent&) {
        while (!readersIn->load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    });
    ASSERT_NE(busy.serial, 0u);
    auto fp = testkit::admit(*d, prod.g);
    auto rp = d->record(fp, prod.g, bindProduct(prod.g, prod.P, P));
    if (reject) rp->onSegment([](SegmentEvent& e) { e.reject("the owner's verdict: its overflow word said so"); });
    else ASSERT_TRUE(testkit::armNext(*d, testkit::Hook::FailSubmission));
    const Serial sp = recordAndSubmit(*d, rp, prod.g, 0, *fp, writeWith(*write, 5));
    ASSERT_NE(sp, 0u) << rp->refusal();
    // Two readers, recorded while it is in flight, in one submission behind it.
    std::vector<std::shared_ptr<Frame>> frames;
    std::vector<std::shared_ptr<Recording>> readers;
    std::vector<std::shared_ptr<Captured>> caps;
    std::vector<SegmentRef> refs;
    for (int i = 0; i < 2; ++i) {
        frames.push_back(testkit::admit(*d, rd.g));
        readers.push_back(d->record(frames.back(), rd.g, bindProduct(rd.g, rd.P, P)));
        caps.push_back(Captured::on(readers.back(), {rd.RB}));
        ASSERT_TRUE(recordList(*readers.back(), rd.g, 0, *frames.back(), copyAll)) << readers.back()->refusal();
        refs.push_back({readers.back(), 0});
    }
    const Serial sr = d->submit(refs);
    *readersIn = true;
    ASSERT_NE(sr, 0u) << readers[0]->refusal();
    EXPECT_EQ(outcomeOf(*d, busy.serial), Outcome::Completed);
    EXPECT_EQ(outcomeOf(*d, sp), Outcome::Failed);
    EXPECT_EQ(outcomeOf(*d, sr), Outcome::Invalidated);
    EXPECT_EQ(P->state(), ProductState::Failed);
    for (int i = 0; i < 2; ++i) {
        EXPECT_TRUE(caps[i]->get()[0].empty()) << "an invalidated reader's bytes were returned";
        EXPECT_TRUE(readers[i]->readback(rd.RB).empty());
    }
    EXPECT_EQ(d->errorCount(), reject ? 0u : 1u) << "a rejection is a verdict, not an error";
    // Produced again: its readers' bytes are the new producer's.
    auto fq = testkit::admit(*d, prod.g);
    auto rq = d->record(fq, prod.g, bindProduct(prod.g, prod.P, P));
    ASSERT_EQ(rq->state(), RecordingState::Recording) << rq->refusal();
    ASSERT_NE(recordAndSubmit(*d, rq, prod.g, 0, *fq, writeWith(*write, 6)), 0u) << rq->refusal();
    auto f2 = testkit::admit(*d, rd.g);
    auto r2 = d->record(f2, rd.g, bindProduct(rd.g, rd.P, P));
    auto cap = Captured::on(r2, {rd.RB});
    const Serial s2 = recordAndSubmit(*d, r2, rd.g, 0, *f2, copyAll);
    EXPECT_EQ(outcomeOf(*d, s2), Outcome::Completed);
    EXPECT_EQ(P->state(), ProductState::Complete);
    if (testkit::runsKernels(*d)) EXPECT_EQ(words(cap->get()[0]), written(kN, 6));
    for (auto& f : frames) f->release();
    for (auto& f : {fp, fq, f2}) f->release();
}

TEST(Products, AFailedProducingSegmentInvalidatesItsReadersAndTheProductIsProducedAgain) { failedProducer(false); }
TEST(Products, ARejectedProducingSegmentInvalidatesItsReadersAndTheProductIsProducedAgain) { failedProducer(true); }

// The other orders of a reader and a failing producer, each made certain by holding delivery behind the work ahead
// (delivery is in serial order). A reader recorded while its product was Producing names that producer: submitted after
// the producer was delivered Failed, it is accepted and Invalidated, and gets no bytes. A reader recorded after the
// product Failed names no producer: its segment is refused at submit, and stays refused once a new producer has begun
// (the product was produced again after it bound it); the owner records the reader again, behind the new producer.
TEST(Products, AReaderSubmittedAfterItsProducerFailedIsInvalidatedOrRefusedByWhenItWasRecorded) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    auto P = makeProduct(*d, "p");
    const Producer prod;
    const Reader rd;
    const auto release = std::make_shared<std::atomic<bool>>(false);
    struct Let {  // a failed assertion below returns early: the hold goes then too, so the device can drain
        std::atomic<bool>& go;
        ~Let() { go = true; }
    } let{*release};
    const Busy busy = submitBusy(*d, *write, 1u << 18, 20000, [release](SegmentEvent&) {
        while (!release->load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    });
    ASSERT_NE(busy.serial, 0u);
    auto fp = testkit::admit(*d, prod.g);
    auto rp = d->record(fp, prod.g, bindProduct(prod.g, prod.P, P));
    rp->onSegment([](SegmentEvent& e) { e.reject("the owner's verdict"); });
    const Serial sp = recordAndSubmit(*d, rp, prod.g, 0, *fp, writeWith(*write, 5));
    ASSERT_NE(sp, 0u) << rp->refusal();
    // Recorded while the product is Producing (its producer submitted and held behind the work ahead).
    auto fa = testkit::admit(*d, rd.g);
    auto early = d->record(fa, rd.g, bindProduct(rd.g, rd.P, P));
    auto capEarly = Captured::on(early, {rd.RB});
    EXPECT_EQ(P->state(), ProductState::Producing);
    ASSERT_TRUE(recordList(*early, rd.g, 0, *fa, copyAll)) << early->refusal();
    // The producer is delivered, Failed, before the reader is submitted.
    *release = true;
    EXPECT_EQ(outcomeOf(*d, sp), Outcome::Failed);
    ASSERT_EQ(P->state(), ProductState::Failed);
    const SegmentRef earlyRef{early, 0};
    const Serial se = d->submit({&earlyRef, 1});
    ASSERT_NE(se, 0u) << "a reader recorded while its producer was in flight is refused: " << early->refusal();
    EXPECT_EQ(outcomeOf(*d, se), Outcome::Invalidated);
    EXPECT_TRUE(capEarly->get()[0].empty()) << "an invalidated reader's bytes were returned";
    // Recorded after the product Failed: refused at submit, by the product's name.
    auto fl = testkit::admit(*d, rd.g);
    auto late = d->record(fl, rd.g, bindProduct(rd.g, rd.P, P));
    EXPECT_EQ(recordAndSubmit(*d, late, rd.g, 0, *fl, copyAll), 0u);
    EXPECT_NE(late->refusal().find("product 'p', which had failed when this recording bound it"), std::string::npos)
        << late->refusal();
    EXPECT_EQ(late->refusal().find("before its producer is submitted"), std::string::npos) << late->refusal();
    std::printf("[gpu-battery] %s: a reader recorded after its product failed: %s\n", testkit::executor().c_str(),
                late->refusal().c_str());
    // A second late reader, recorded now (the product Failed) and submitted after the new producer below.
    auto fl2 = testkit::admit(*d, rd.g);
    auto late2 = d->record(fl2, rd.g, bindProduct(rd.g, rd.P, P));
    ASSERT_TRUE(recordList(*late2, rd.g, 0, *fl2, copyAll)) << late2->refusal();
    // Produced again: a reader recorded behind the new producer reads its bytes.
    auto fq = testkit::admit(*d, prod.g);
    auto rq = d->record(fq, prod.g, bindProduct(prod.g, prod.P, P));
    ASSERT_NE(recordAndSubmit(*d, rq, prod.g, 0, *fq, writeWith(*write, 6)), 0u) << rq->refusal();
    // The second late reader, recorded while the product was Failed, submitted once the new producer has begun: still
    // refused, as bound to a production the product has moved past.
    const SegmentRef late2Ref{late2, 0};
    EXPECT_EQ(d->submit({&late2Ref, 1}), 0u);
    EXPECT_NE(late2->refusal().find("was produced again after this recording bound it"), std::string::npos)
        << late2->refusal();
    auto f2 = testkit::admit(*d, rd.g);
    auto r2 = d->record(f2, rd.g, bindProduct(rd.g, rd.P, P));
    auto cap = Captured::on(r2, {rd.RB});
    const Serial s2 = recordAndSubmit(*d, r2, rd.g, 0, *f2, copyAll);
    ASSERT_NE(s2, 0u) << r2->refusal();
    EXPECT_EQ(outcomeOf(*d, s2), Outcome::Completed);
    if (testkit::runsKernels(*d)) EXPECT_EQ(words(cap->get()[0]), written(kN, 6));
    // A Refused product stays so (no resize or producer revives it): a reader of one is refused when it is recorded,
    // with the product's own refusal; its owner makes another product.
    auto Q = d->product(d->derivedBudget(), {{SlotKind::Bytes, 0, {}, "none"}}, "q");
    ASSERT_EQ(Q->state(), ProductState::Refused);
    auto fr = testkit::admit(*d, rd.g);
    auto ofRefused = d->record(fr, rd.g, bindProduct(rd.g, rd.P, Q));
    EXPECT_EQ(ofRefused->state(), RecordingState::Refused);
    EXPECT_NE(ofRefused->refusal().find("product 'q' was refused: component 'none' has no bytes"), std::string::npos)
        << ofRefused->refusal();
    EXPECT_EQ(ofRefused->refusal().find("before its producer is submitted"), std::string::npos) << ofRefused->refusal();
    EXPECT_EQ(d->errorCount(), 3u) << "the late readers' two refusals and the refused product's reader; a rejection is "
                                      "a verdict, not an error";
    for (auto& f : {fp, fa, fl, fl2, fq, f2, fr}) f->release();
}

// The producer's recording: segment 0 writes the product; segment 1, a long one, writes a word its owner judges. Once
// segment 0 has settled the product is complete: another graph reads it while segment 1 still runs, and segment 1's
// rejection does not reach back.
TEST(Products, AProductSettledInAnEarlierSegmentIsReadWhileTheLaterOnesRunAndOutlivesTheirRejection) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    auto P = makeProduct(*d, "p");
    constexpr uint32_t kBusyN = 1u << 18;
    Builder b;
    const uint32_t PS = b.product(true, kN * 4), BUSY = b.scratch(kBusyN * 4), VERDICT = b.readback(256);
    b.compute({{PS, W, kStageCompute}});
    b.compute({{BUSY, W, kStageCompute}});
    b.compute({{VERDICT, W, kStageCompute}});
    b.lists({1}).segments({1});
    const PassGraph g = b.build();
    auto fp = testkit::admit(*d, g);
    auto rp = d->record(fp, g, bindProduct(g, PS, P));
    rp->onSegment([](SegmentEvent& e) {
        if (e.segment() == 1) e.reject("the second segment's count did not fit");
    });
    const RecordFn rec = [&](List& l, uint32_t p, Frame&) {
        PassEncoder* e = l.compute(p);
        if (!e) return false;
        WritePush w;
        w.dst = e->address(0);
        w.n = p == 0 ? kN : p == 1 ? kBusyN : 64;
        w.iters = p == 1 ? 20000 : 0;
        w.salt = 9;
        e->dispatch(write.get(), &w, sizeof w, w.n / 64);
        e->end();
        return true;
    };
    const Serial s0 = recordAndSubmit(*d, rp, g, 0, *fp, rec);
    const Serial s1 = recordAndSubmit(*d, rp, g, 1, *fp, rec);
    ASSERT_TRUE(s0 && s1) << rp->refusal();
    EXPECT_EQ(outcomeOf(*d, s0), Outcome::Completed);
    EXPECT_EQ(P->state(), ProductState::Complete) << "settled when segment 0's hook returned";
    const bool laterRunning = d->finished() < s1;
    const Reader rd;
    auto fr = testkit::admit(*d, rd.g);
    auto rr = d->record(fr, rd.g, bindProduct(rd.g, rd.P, P));
    auto cap = Captured::on(rr, {rd.RB});
    const Serial sr = recordAndSubmit(*d, rr, rd.g, 0, *fr, copyAll);
    ASSERT_NE(sr, 0u) << rr->refusal();
    EXPECT_EQ(outcomeOf(*d, s1), Outcome::Failed) << "rejected by its owner";
    EXPECT_EQ(outcomeOf(*d, sr), Outcome::Completed);
    EXPECT_EQ(P->state(), ProductState::Complete) << "a rejection does not reach back";
    if (testkit::runsKernels(*d)) {
        EXPECT_TRUE(laterRunning) << "segment 1 had finished before the reader was recorded: the case says less";
        EXPECT_EQ(words(cap->get()[0]), written(kN, 9));
    }
    std::printf("[gpu-battery] %s: the reader was recorded while the producer's later segment %s\n",
                testkit::executor().c_str(), laterRunning ? "still ran" : "had finished");
    fp->release();
    fr->release();
    EXPECT_TRUE(testkit::noErrors(*d));
}

// A recording keeps K1, last written in segment 0, and K2 and a shared product, last written in segment 1, which its
// owner rejects: the product is Failed, K2 is no longer kept, and the frame's next graph carries K1 with the bytes
// segment 0 wrote.
TEST(Products, AKeptSlotSettledBeforeARejectionIsCarriedWithItsBytes) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    auto P = makeProduct(*d, "shared");
    constexpr uint32_t kK1 = 11, kK2 = 12;
    Builder a;
    const uint32_t K1 = a.scratch(kN * 4, kK1), K2 = a.scratch(kN * 4, kK2), PS = a.product(true, kN * 4);
    a.slot(K1).kept = a.slot(K2).kept = true;
    a.compute({{K1, W, kStageCompute}});
    a.compute({{PS, W, kStageCompute}, {K2, W, kStageCompute}});
    a.lists({1}).segments({1});
    const PassGraph ga = a.build();
    // The next graphs: one carrying K1 and K2, one carrying K1 alone.
    Builder both, one;
    for (Builder* x : {&both, &one}) {
        const uint32_t c1 = x->scratch(kN * 4, kK1), rb = x->readback(kN * 4, 20);
        x->slot(c1).carried = true;
        if (x == &both) {
            const uint32_t c2 = x->scratch(kN * 4, kK2);
            x->slot(c2).carried = true;
            x->copy(c2, x->readback(kN * 4, 21));
        }
        x->copy(c1, rb);
    }
    const PassGraph gBoth = both.build(), gOne = one.build();
    Reservation r = d->need(ga);
    const Reservation r2 = d->need(gOne);
    r.readback += r2.readback + kN * 4;
    Admission adm = d->admit(d->frameBudget(), r);
    ASSERT_TRUE(adm.frame) << adm.what;
    auto f = adm.frame;
    auto ra = d->record(f, ga, bindProduct(ga, PS, P));
    ASSERT_EQ(ra->state(), RecordingState::Recording) << ra->refusal();
    ra->onSegment([](SegmentEvent& e) {
        if (e.segment() == 1) e.reject("the shared product's pool overflowed");
    });
    const RecordFn rec = [&](List& l, uint32_t p, Frame&) {
        PassEncoder* e = l.compute(p);
        if (!e) return false;
        for (uint32_t u = 0; u < (p == 0 ? 1u : 2u); ++u) {
            WritePush w;
            w.dst = e->address(u), w.n = kN, w.salt = 30 + p * 2 + u;
            e->dispatch(write.get(), &w, sizeof w, kN / 64);
        }
        e->end();
        return true;
    };
    recordAndSubmit(*d, ra, ga, 0, *f, rec);
    const Serial s1 = recordAndSubmit(*d, ra, ga, 1, *f, rec);
    ASSERT_NE(s1, 0u) << ra->refusal();
    EXPECT_EQ(outcomeOf(*d, s1), Outcome::Failed);
    EXPECT_EQ(P->state(), ProductState::Failed);
    auto rb = d->record(f, gBoth);
    EXPECT_EQ(rb->state(), RecordingState::Refused) << "K2's last write was in the rejected segment";
    EXPECT_NE(rb->refusal().find("is not kept"), std::string::npos) << rb->refusal();
    auto ro = d->record(f, gOne);
    ASSERT_EQ(ro->state(), RecordingState::Recording) << ro->refusal();
    auto cap = Captured::on(ro, {1});
    const Serial so = recordAndSubmit(*d, ro, gOne, 0, *f, copyAll);
    ASSERT_NE(so, 0u) << ro->refusal();
    EXPECT_EQ(outcomeOf(*d, so), Outcome::Completed) << "K1 settled before the rejection";
    if (testkit::runsKernels(*d)) EXPECT_EQ(words(cap->get()[0]), written(kN, 30));
    f->release();
    EXPECT_EQ(d->errorCount(), 1u) << "the refused carry, and nothing else";
}

}  // namespace
}  // namespace palladion::gpu::battery
