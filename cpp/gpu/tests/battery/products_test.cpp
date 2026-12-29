// Shared-derived products on a GPU (the plan's M3, "Products"; gpu.h, Product and SegmentEvent): a second producer and
// a reader submitted before its producer are refused; a producing segment that fails, or that its owner rejects,
// invalidates every reader, whose bytes are never returned, and the product is produced again; a product whose last
// write is in its recording's first segment is read as complete while that recording's later segments run, and their
// rejection does not fail it; a kept slot settled before a rejection is carried with its bytes. The generator's
// products in their three states are in differential_test.cpp.
#include "flow.h"

#include <atomic>
#include <chrono>
#include <deque>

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
    // A reader recorded before any producer: refused at record, counted (its caller could know), naming no producer.
    auto f0 = testkit::admit(*d, rd.g);
    auto early = d->record(f0, rd.g, bindProduct(rd.g, rd.P, P));
    EXPECT_EQ(early->state(), RecordingState::Refused);
    EXPECT_EQ(early->lists(), 0u);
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
    // Four refusals by rule, each a counted error: the early reader's record, the second producer, the reader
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
// product Failed names no producer: it is refused at record, uncounted (it depends on another recording's failure);
// the owner records the reader again, behind the new producer.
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
    // Recorded after the product Failed: refused at record, by the product's name, with no error counted.
    const uint64_t beforeLate = d->errorCount();
    auto fl = testkit::admit(*d, rd.g);
    auto late = d->record(fl, rd.g, bindProduct(rd.g, rd.P, P));
    EXPECT_EQ(late->state(), RecordingState::Refused);
    EXPECT_EQ(late->lists(), 0u);
    EXPECT_NE(late->refusal().find("product 'p', which had failed when this recording bound it"), std::string::npos)
        << late->refusal();
    EXPECT_EQ(d->errorCount(), beforeLate) << "a reader of a Failed product counted an error";
    std::printf("[gpu-battery] %s: a reader recorded after its product failed: %s\n", testkit::executor().c_str(),
                late->refusal().c_str());
    // Produced again: a reader recorded behind the new producer reads its bytes.
    auto fq = testkit::admit(*d, prod.g);
    auto rq = d->record(fq, prod.g, bindProduct(prod.g, prod.P, P));
    ASSERT_NE(recordAndSubmit(*d, rq, prod.g, 0, *fq, writeWith(*write, 6)), 0u) << rq->refusal();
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
    EXPECT_EQ(d->errorCount(), 1u) << "the refused product's reader alone: a reader of a Failed product is refused "
                                      "uncounted, and a rejection is a verdict, not an error";
    for (auto& f : {fp, fa, fl, fq, f2, fr}) f->release();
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

// Products come and go beside others in their root's chunks (gpu.h, "A product's memory"), buffers and textures of many sizes,
// with work in flight all the while: each keeps its own bytes and pixels until it goes, whoever had its place before and
// whoever is made beside it. Two of the sizes are past what a shared chunk takes, so that kept chunks and images serve too.
TEST(Products, EachKeepsItsOwnBytesBesideOthersThatComeAndGo) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    struct Live {
        std::shared_ptr<Product> p;
        uint32_t w = 0, h = 0, salt = 0;
    };
    const auto textureOf = [](uint32_t w, uint32_t h) {
        TextureDesc t;
        t.format = Format::R32Uint, t.width = w, t.height = h, t.usage = kTexSampled | kTexCopySrc | kTexCopyDst;
        return t;
    };
    std::deque<Live> live;
    std::deque<Serial> flight;
    uint32_t checked = 0;
    const auto check = [&](const Live& x) {
        const uint64_t n = uint64_t(x.w) * x.h * 4;
        Builder b;
        const uint32_t P = b.product(false, n), T = b.product(false, 0), RP = b.readback(n), RT = b.readback(n);
        b.slot(T).kind = SlotKind::Texture, b.slot(T).texture = textureOf(x.w, x.h);
        b.copy(P, RP), b.copy(T, RT);
        const PassGraph g = b.build();
        Bindings at = bindProduct(g, P, x.p);
        at.slots[T].product = x.p, at.slots[T].component = 1;
        auto f = testkit::admit(*d, g);
        auto r = d->record(f, g, at);
        auto cap = Captured::on(r, {RP, RT});
        const Serial s = recordAndSubmit(*d, r, g, 0, *f, [&](List& l, uint32_t p, Frame&) { return l.copy(p, 0, 0, p ? 0 : n); });
        ASSERT_NE(s, 0u) << r->refusal();
        ASSERT_EQ(outcomeOf(*d, s), Outcome::Completed);
        f->release();
        ++checked;
        if (!testkit::runsKernels(*d)) return;
        const std::vector<uint32_t> want = written(x.w * x.h, x.salt);
        ASSERT_EQ(words(cap->get()[0]), want) << "the bytes of product " << x.salt;
        ASSERT_EQ(words(cap->get()[1]), want) << "the pixels of product " << x.salt;
    };
    uint32_t rnd = 5;
    for (uint32_t i = 0; i < 160; ++i) {
        rnd = rnd * 1664525u + 1013904223u;
        const uint32_t r = rnd >> 8;
        Live x;
        x.w = 64u << (r % 3), x.h = 16 + r / 8 % 200, x.salt = 100 + i;
        if (i % 20 == 19) x.w = 2048, x.h = 1088 + 64 * (r / 8 % 2);  // 8.5 or 9 MiB
        const uint64_t n = uint64_t(x.w) * x.h * 4;
        x.p = d->product(d->derivedBudget(), {{SlotKind::Bytes, n, {}, "words"}, {SlotKind::Texture, 0, textureOf(x.w, x.h), "pixels"}},
                         "p" + std::to_string(i));
        ASSERT_EQ(x.p->state(), ProductState::Empty) << x.p->refusal();
        Builder b;
        const uint32_t P = b.product(true, n), T = b.product(true, 0);
        b.slot(T).kind = SlotKind::Texture, b.slot(T).texture = textureOf(x.w, x.h);
        b.compute({{P, W, kStageCompute}});
        b.copy(P, T);
        const PassGraph g = b.build();
        Bindings at = bindProduct(g, P, x.p);
        at.slots[T].product = x.p, at.slots[T].component = 1;
        auto f = testkit::admit(*d, g);
        auto rec = d->record(f, g, at);
        const Serial s = recordAndSubmit(*d, rec, g, 0, *f, [&](List& l, uint32_t p, Frame&) {
            if (p == 1) return l.copy(p, 0, 0, 0);
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            WritePush w;
            w.dst = e->address(0), w.n = x.w * x.h, w.salt = x.salt;
            e->dispatch(write.get(), &w, sizeof w, (x.w * x.h + 63) / 64);
            e->end();
            return true;
        });
        ASSERT_NE(s, 0u) << rec->refusal();
        f->release();
        flight.push_back(s);
        if (flight.size() > 3) ASSERT_EQ(outcomeOf(*d, flight.front()), Outcome::Completed), flight.pop_front();
        live.push_back(std::move(x));
        if (live.size() <= 24) continue;
        const size_t goes = r % 12;
        check(live[goes]);
        live.erase(live.begin() + std::ptrdiff_t(goes));
        if (::testing::Test::HasFatalFailure()) return;
    }
    for (const Live& x : live) {
        check(x);
        if (::testing::Test::HasFatalFailure()) return;
    }
    EXPECT_EQ(checked, 160u);
    const testkit::ProductMemory m = testkit::productMemory(*d, d->derivedBudget());
    if (!d->options().guard && !d->options().poison) EXPECT_GT(m.chunks, 0u) << "nothing lay beside anything";
    std::printf("[products] %.1f MiB held for %.1f charged, %llu shared chunks with %.1f MiB free\n", double(m.held) / 1048576.0,
                double(m.charged) / 1048576.0, (unsigned long long)m.chunks, double(m.gapBytes) / 1048576.0);
    EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::gpu::battery
