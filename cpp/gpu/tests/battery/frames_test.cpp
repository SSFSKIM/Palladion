// A frame's work over many submissions, resident data moved or evicted, and staged copies on a GPU (the plan's M3: "A
// frame over many submissions (B12)", "Resident data moved or evicted (B6)", "Staged copies"; gpu.h, NX4's "Any cut is
// the same bytes", ResidentRange, Staged, Device::flushUploads).
#include "flow.h"

#include <chrono>
#include <cstdlib>
#include <thread>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;
constexpr uint32_t kN = 4096;

// ---- B12: one workload accumulated over k passes, cut three ways ---------------------------------------------------

// The accumulation: pass 0 writes acc with csWrite's words for salt 100; pass j > 0 makes acc = acc * 3 + (100 + j)
// (csScaleAdd, reading and writing acc in place). The CPU's value after pass j.
std::vector<uint32_t> accumulated(uint32_t j) {
    std::vector<uint32_t> v = written(kN, 100);
    for (uint32_t p = 1; p <= j; ++p)
        for (uint32_t& x : v) x = x * 3 + (100 + p);
    return v;
}

struct Accumulate {
    std::shared_ptr<Pipeline> write, scaleAdd;
    // Step `p` of the workload, as graph pass `pass`, over the slot its use `use` names.
    bool record(List& l, uint32_t pass, uint32_t p, uint32_t use) const {
        PassEncoder* e = l.compute(pass);
        if (!e) return false;
        WritePush w;
        w.dst = e->address(use), w.n = kN;
        if (p == 0) {
            w.salt = 100;
            e->dispatch(write.get(), &w, sizeof w, kN / 64);
        } else {
            w.src = w.dst, w.scale = 3, w.salt = 100 + p;
            e->dispatch(scaleAdd.get(), &w, sizeof w, kN / 64);
        }
        e->end();
        return true;
    }
};

// Another frame's work, submitted between a frame's own segments or graphs: a write of its own scratch.
Serial otherFrame(Device& d, Pipeline& write, std::vector<std::shared_ptr<Frame>>& keep) {
    Builder b;
    b.compute({{b.scratch(kN * 4), W, kStageCompute}});
    const PassGraph g = b.build();
    auto f = testkit::admit(d, g);
    if (!f) return 0;
    keep.push_back(f);
    auto r = d.record(f, g);
    const Serial s = recordAndSubmit(d, r, g, 0, *f, [&](List& l, uint32_t p, Frame&) {
        PassEncoder* e = l.compute(p);
        if (!e) return false;
        WritePush w;
        w.dst = e->address(0), w.n = kN, w.salt = 77, w.iters = 200;
        e->dispatch(&write, &w, sizeof w, kN / 64);
        e->end();
        return true;
    });
    f->release();
    return s;
}

TEST(SplitFrame, AnAccumulationOverKPassesIsTheSameInOneSubmissionInKSegmentsAndInKSuccessiveGraphs) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    Accumulate acc{k.compute(shaders::basics(), "csWrite"), k.compute(shaders::basics(), "csScaleAdd")};
    ASSERT_TRUE(acc.write && acc.scaleAdd);
    const bool values = testkit::runsKernels(*d);
    std::vector<std::shared_ptr<Frame>> others;
    for (uint32_t K : {1u, 2u, 3u, 5u, 8u}) {
        const std::vector<uint32_t> expect = accumulated(K - 1);
        // One graph: k passes and the copy out, in one segment, in lists of one pass (k segments: the same, each
        // segment submitted alone with another frame's between).
        for (bool segments : {false, true}) {
            Builder b;
            const uint32_t A = b.scratch(kN * 4), RB = b.readback(kN * 4);
            for (uint32_t p = 0; p < K; ++p) b.compute({{A, p == 0 ? W : RW, kStageCompute}});
            b.copy(A, RB);
            PassGraph cut = b.build();
            if (segments) {
                cut.lists.clear(), cut.segments.clear();
                for (uint32_t p = 0; p <= K; ++p) cut.lists.push_back({p, 1});
                for (uint32_t s = 0; s < K; ++s) cut.segments.push_back({s, s + 1 == K ? 2u : 1u});
            }
            ASSERT_EQ(validate(cut), "");
            auto f = testkit::admit(*d, cut);
            ASSERT_TRUE(f);
            auto r = d->record(f, cut);
            auto cap = Captured::on(r, {RB});
            const RecordFn rec = [&](List& l, uint32_t p, Frame&) {
                if (p == K) return l.copy(p, 0, 0, kN * 4);
                return acc.record(l, p, p, 0);
            };
            Serial last = 0;
            for (uint32_t s = 0; s < cut.segments.size(); ++s) {
                last = recordAndSubmit(*d, r, cut, s, *f, rec);
                ASSERT_NE(last, 0u) << r->refusal();
                if (segments) ASSERT_NE(otherFrame(*d, *acc.write, others), 0u);
            }
            EXPECT_EQ(outcomeOf(*d, last), Outcome::Completed);
            if (values) EXPECT_EQ(words(cap->get()[0]), expect) << "k " << K << (segments ? ", k segments" : ", one segment");
            f->release();
        }
        // k successive graphs on one frame: acc kept by each graph but the last and carried by each but the first;
        // each graph copies acc to a Readback slot of its own, which the CPU reads between graphs (in the hook).
        constexpr uint32_t kAcc = 5;
        std::vector<PassGraph> graphs;
        for (uint32_t p = 0; p < K; ++p) {
            Builder b;
            const uint32_t A = b.scratch(kN * 4, kAcc), RB = b.readback(kN * 4, 100 + p);
            b.slot(A).carried = p > 0;
            b.slot(A).kept = p + 1 < K;
            b.compute({{A, p == 0 ? W : RW, kStageCompute}});
            b.copy(A, RB);
            graphs.push_back(b.build());
            ASSERT_EQ(validate(graphs.back()), "");
        }
        Reservation res;
        for (const PassGraph& g : graphs) {
            const Reservation n = d->need(g);
            res.scratch += n.scratch, res.readback += n.readback;
        }
        Admission adm = d->admit(d->frameBudget(), res);
        ASSERT_TRUE(adm.frame) << adm.what;
        std::vector<std::shared_ptr<Recording>> recs;
        std::vector<std::shared_ptr<Captured>> caps;
        Serial last = 0;
        for (uint32_t p = 0; p < K; ++p) {
            auto r = d->record(adm.frame, graphs[p]);
            ASSERT_EQ(r->state(), RecordingState::Recording) << "graph " << p << ": " << r->refusal();
            caps.push_back(Captured::on(r, {1}));
            last = recordAndSubmit(*d, r, graphs[p], 0, *adm.frame, [&](List& l, uint32_t q, Frame&) {
                return q == 1 ? l.copy(q, 0, 0, kN * 4) : acc.record(l, q, p, 0);
            });
            ASSERT_NE(last, 0u) << r->refusal();
            recs.push_back(r);
            ASSERT_NE(otherFrame(*d, *acc.write, others), 0u);
        }
        EXPECT_EQ(outcomeOf(*d, last), Outcome::Completed);
        d->wait(d->mark());
        if (values)
            for (uint32_t p = 0; p < K; ++p)
                EXPECT_EQ(words(caps[p]->get()[0]), accumulated(p)) << "k " << K << ", graph " << p << " of " << K;
        adm.frame->release();
    }
    d->wait(d->mark());
    EXPECT_TRUE(testkit::noErrors(*d));
}

// ---- B6: resident data moved or evicted --------------------------------------------------------------------------

constexpr uint32_t kTexN = 256, kWidth = 16;

struct ResidentPair {
    std::shared_ptr<ResidentRange> bytes, texture;
};

// A byte range of kTexN words (i * 7 + 1, a mapped write where the range is mapped, else staged) and a texture of
// kTexN texels (1000 + i, staged): the same content every time it is loaded.
ResidentPair load(Device& d, const char* tag) {
    ResidentPair r;
    r.bytes = d.allocate(d.residentBudget(), kTexN * 4, std::string("words ") + tag);
    if (r.bytes->cpu()) {
        for (uint32_t i = 0; i < kTexN; ++i) reinterpret_cast<uint32_t*>(r.bytes->cpu())[i] = i * 7 + 1;
        r.bytes->publish();
    } else {
        auto st = d.stage(r.bytes);
        for (uint32_t i = 0; i < kTexN; ++i) reinterpret_cast<uint32_t*>(st->bytes().data())[i] = i * 7 + 1;
        st->commit();
    }
    TextureDesc td;
    td.format = Format::R32Uint, td.width = kWidth, td.height = kTexN / kWidth, td.usage = kTexSampled | kTexCopyDst;
    r.texture = d.allocateTexture(d.residentBudget(), td, std::string("texels ") + tag);
    auto st = d.stage(r.texture);
    for (uint32_t i = 0; i < kTexN; ++i) reinterpret_cast<uint32_t*>(st->bytes().data())[i] = 1000 + i;
    st->commit();
    d.wait(d.flushUploads());
    return r;
}

// One frame reading both by what long-lived data may hold: the byte range by its pin's address, the texture by its
// table index (csPointers turns it into a handle). What it read, and the address and index it read through.
struct Read {
    Captures out;
    uint64_t address = 0;
    TableIndex index = kNoTableIndex;
};
Read readResident(Device& d, Pipeline& scaleAdd, Pipeline& pointers, const ResidentPair& r) {
    Builder b;
    const uint32_t O1 = b.readback(kTexN * 4), NODES = b.stream(kTexN * sizeof(Node)), O2 = b.readback(kTexN * 4);
    b.compute({{O1, W, kStageCompute}});
    b.compute({{NODES, R, kStageCompute}, {O2, W, kStageCompute}});
    const PassGraph g = b.build();
    Read out;
    auto f = testkit::admit(d, g);
    if (!f) return out;
    auto nodes = f->stream(g.slots[NODES].key, kTexN * sizeof(Node));
    auto rec = d.record(f, g);
    auto cap = Captured::on(rec, {O1, O2});
    const Pin pb = rec->pin(r.bytes), pt = rec->pin(r.texture);
    if (!pb.ok() || !pt.ok()) {
        ADD_FAILURE() << "a resident pin was refused: " << rec->refusal();
        return out;
    }
    out.address = pb.address, out.index = pt.index;
    const Serial s = recordAndSubmit(d, rec, g, 0, *f, [&](List& l, uint32_t p, Frame&) {
        PassEncoder* e = l.compute(p);
        if (!e) return false;
        if (p == 0) {
            WritePush w;
            w.dst = e->address(0), w.src = pb.address, w.n = kTexN, w.scale = 2, w.salt = 5;
            e->dispatch(&scaleAdd, &w, sizeof w, kTexN / 64);
        } else {
            auto* n = reinterpret_cast<Node*>(nodes.data());
            for (uint32_t i = 0; i < kTexN; ++i) n[i] = {i * 5 + 2, 0, e->address(1)};
            PointerPush pp{e->address(0), d.tableAddress(), kTexN, pt.index, kWidth, 0};
            e->dispatch(&pointers, &pp, sizeof pp, kTexN / 64);
        }
        e->end();
        return true;
    });
    EXPECT_EQ(outcomeOf(d, s), Outcome::Completed);
    out.out = cap->get();
    f->release();
    return out;
}

TEST(Resident, ARangeAndATableEntryMovedOrEvictedBetweenFramesChangeNoResult) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto scaleAdd = k.compute(shaders::basics(), "csScaleAdd"), pointers = k.compute(shaders::forms(), "csPointers");
    ASSERT_TRUE(scaleAdd && pointers);
    const bool values = testkit::runsKernels(*d);
    ResidentPair first = load(*d, "first");
    const Read a = readResident(*d, *scaleAdd, *pointers, first);
    ASSERT_EQ(a.out.size(), 2u);
    if (values)
        for (uint32_t i = 0; i < kTexN; ++i) {
            ASSERT_EQ(words(a.out[0])[i], (i * 7 + 1) * 2 + 5) << i;
            ASSERT_EQ(words(a.out[1])[i], (i * 5 + 2) * 3 + 1000 + i) << i;
        }
    // Moved: the same content loaded again while the first is alive (so at another address and index); the first's
    // memory poisoned where the CPU reaches it, and both retired.
    ResidentPair moved = load(*d, "moved");
    if (first.bytes->cpu()) std::memset(first.bytes->cpu(), 0xEF, kTexN * 4);
    first.bytes->retire(), first.texture->retire();
    first = {};
    const Read b = readResident(*d, *scaleAdd, *pointers, moved);
    EXPECT_NE(b.address, a.address);
    EXPECT_NE(b.index, a.index);
    if (values) EXPECT_EQ(testkit::difference(a.out, b.out), "") << "moved";
    // Evicted: retired and released, then loaded again (wherever the device puts it now).
    moved.bytes->retire(), moved.texture->retire();
    moved = {};
    d->wait(d->mark());
    ResidentPair again = load(*d, "again");
    const Read c = readResident(*d, *scaleAdd, *pointers, again);
    if (values) EXPECT_EQ(testkit::difference(a.out, c.out), "") << "evicted and loaded again";
    std::printf("[gpu-battery] %s: moved to another address and index; loaded again %s address, %s index\n",
                testkit::executor().c_str(), c.address == b.address ? "at the same" : "at another",
                c.index == b.index ? "the same" : "another");
    EXPECT_TRUE(testkit::noErrors(*d));
}

TEST(Resident, APinOfARangeThatIsNotPublishedIsRefused) {
    PLD_GPU_OPEN(d, testkit::options());
    auto range = d->allocate(d->residentBudget(), 1024, "never written");
    ASSERT_EQ(range->state(), RangeState::Allocated);
    Builder b;
    b.compute({{b.readback(1024), W, kStageCompute}});
    const PassGraph g = b.build();
    auto f = testkit::admit(*d, g);
    auto r = d->record(f, g);
    EXPECT_FALSE(r->pin(range).ok());
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("never written"), std::string::npos) << r->refusal();
    EXPECT_FALSE(r->list(0)->compute(0)) << "a refused recording opens no pass";
    f->release();
    EXPECT_TRUE(testkit::noErrors(*d)) << "a refusal for memory is not an error";
}

// ---- Staged copies ------------------------------------------------------------------------------------------------

// A reader of a resident byte range: csScaleAdd from its pin into a Readback slot, submitted; what it read.
Captures readRange(Device& d, Pipeline& scaleAdd, const std::shared_ptr<ResidentRange>& range, bool flushFirst) {
    Builder b;
    const uint32_t O = b.readback(kN * 4);
    b.compute({{O, W, kStageCompute}});
    const PassGraph g = b.build();
    auto f = testkit::admit(d, g);
    auto r = d.record(f, g);
    auto cap = Captured::on(r, {O});
    const Pin pin = r->pin(range);
    EXPECT_TRUE(pin.ok()) << r->refusal();
    EXPECT_TRUE(recordList(*r, g, 0, *f, [&](List& l, uint32_t p, Frame&) {
        PassEncoder* e = l.compute(p);
        if (!e) return false;
        WritePush w;
        w.dst = e->address(0), w.src = pin.address, w.n = kN, w.scale = 1, w.salt = 0;
        e->dispatch(&scaleAdd, &w, sizeof w, kN / 64);
        e->end();
        return true;
    }));
    // The copy is queued: the reader's submission carries it at its head, or flushUploads submits it first.
    if (flushFirst) EXPECT_NE(d.flushUploads(), 0u);
    const SegmentRef ref{r, 0};
    const Serial s = d.submit({&ref, 1});
    EXPECT_EQ(outcomeOf(d, s), Outcome::Completed);
    f->release();
    return cap->get();
}

std::shared_ptr<ResidentRange> staged(Device& d, uint32_t salt, const char* label) {
    auto range = d.allocate(d.residentBudget(), kN * 4, label);
    auto st = d.stage(range);
    EXPECT_EQ(st->bytes().size(), kN * 4u);
    for (uint32_t i = 0; i < kN; ++i) reinterpret_cast<uint32_t*>(st->bytes().data())[i] = i * salt + 3;
    EXPECT_TRUE(st->commit());
    EXPECT_EQ(range->state(), RangeState::Uploading);
    return range;
}

TEST(Uploads, AStagedCopyWithNoFrameAfterItCompletesThroughFlushUploads) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto scaleAdd = k.compute(shaders::basics(), "csScaleAdd");
    ASSERT_TRUE(scaleAdd);
    // Nothing queued: a mark.
    d->wait(d->flushUploads());
    auto range = staged(*d, 9, "flushed");
    const Serial s = d->flushUploads();
    ASSERT_NE(s, 0u);
    EXPECT_EQ(outcomeOf(*d, s), Outcome::Completed);
    EXPECT_EQ(range->state(), RangeState::Published) << "the flush's serial publishes the range";
    const Captures c = readRange(*d, *scaleAdd, range, false);
    if (testkit::runsKernels(*d))
        for (uint32_t i = 0; i < kN; ++i) ASSERT_EQ(words(c[0])[i], i * 9 + 3) << i;
    EXPECT_TRUE(testkit::noErrors(*d));
}

TEST(Uploads, AReaderRecordedWhileItsCopyIsQueuedReadsTheNewBytes) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto scaleAdd = k.compute(shaders::basics(), "csScaleAdd");
    ASSERT_TRUE(scaleAdd);
    for (bool flushFirst : {false, true}) {
        const uint32_t salt = flushFirst ? 13 : 11;
        auto range = staged(*d, salt, flushFirst ? "flushed before its reader" : "riding its reader");
        const Captures c = readRange(*d, *scaleAdd, range, flushFirst);
        EXPECT_EQ(range->state(), RangeState::Published);
        if (testkit::runsKernels(*d))
            for (uint32_t i = 0; i < kN; ++i) ASSERT_EQ(words(c[0])[i], i * salt + 3) << i << (flushFirst ? ", flushed first" : "");
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

// ---- Frame memory past the spare bound, under validation (the plan's M3 item G) -------------------------------------

// One device's life through 5 GiB of frame memory where no two frames take memory of the same size: frame i fills a
// scratch slot of 4 MiB + i * 320 KiB and clears and stores a placed RGBA16F target of 1024 + 8i texels square, is
// submitted, completes and is released, and the reclaim step runs. Another lane saw Apple's GPU validation crash inside
// a queue's commit in such a life (MetalTools HeapUsageTable::processHeapEntry from MTL4GPUDebugCommandQueue
// preCommit). The case runs on two lines of its own, each for one path that frees heaps and buffers under validation:
//  - on main (its own form of this case, on a branch off main): the Metal backend's spare list keeps a freed
//    allocation for reuse at its exact kind and size up to 2 GiB; sizes that never repeat fill it within the first
//    2 GiB, and from then on every heap and buffer a frame frees is removed from the residency set (the spare-bound
//    eviction), the removal committed with the next submission;
//  - here (M3): the frame pool takes chunks of 8 sizes per doubling, and the reclaim step after each frame frees the
//    idle ones past its floor of 16 MiB, so heaps and buffers are removed and the removals committed there, all along.
// Asserts that every frame completed with no error and that the reclaim step freed heaps. Prints a flushed progress line every 8 frames and a last line:
// frames, GiB, the frame pool's chunks made, freed and reused (of made and freed, the heaps), device memory made and
// freed and residency changes and commits as the driver calls count them. The 180 s assertion bounds the loop between
// frames; a hang inside a frame is the delivery watchdog's (it aborts by name). Only when PALLADION_GPU_FRAME_CHURN=1
// (not one of the battery's own passes) and under validation.
TEST(FrameChurn, VariedFramesPastTheSpareBoundOnOneDeviceUnderValidation) {
    const char* on = std::getenv("PALLADION_GPU_FRAME_CHURN");
    if (!on || std::string(on) != "1") GTEST_SKIP() << "a run of its own: PALLADION_GPU_FRAME_CHURN=1, validated";
    if (!testkit::options().validation) GTEST_SKIP() << "the validated pass only";
    PLD_GPU_OPEN(d, testkit::options());
    constexpr uint64_t KiB = 1024, MiB = KiB * KiB, kTotal = uint64_t(5) << 30;
    testkit::resetDriverCounts();
    const auto t0 = std::chrono::steady_clock::now();
    const auto seconds = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    const auto line = [&](const char* what, uint32_t frames, uint64_t passed) {
        const testkit::DriverCounts c = testkit::driverCounts();
        uint64_t made = 0, released = 0, residency = 0;
        for (size_t role = 0; role < testkit::kRoles; ++role) {
            made += c.madeOf[size_t(testkit::DriverClass::Memory)][role];
            released += c.releasedOf[size_t(testkit::DriverClass::Memory)][role];
            residency += c.residency[role];
        }
        const testkit::FramePool pool = testkit::framePool(*d);
        std::printf("[gpu-battery] %s: %s; frame churn %s: %u frames, %.2f GiB in %.1f s; the frame pool made %llu "
                    "chunks (%llu heaps), freed %llu (%llu heaps), reused %llu; device memory made %llu, freed %llu; "
                    "residency changes and commits %llu\n",
                    testkit::executor().c_str(), testkit::validationTag(*d).c_str(), what, frames,
                    double(passed) / double(uint64_t(1) << 30), seconds(), (unsigned long long)pool.made,
                    (unsigned long long)pool.textureMade, (unsigned long long)pool.freed,
                    (unsigned long long)pool.textureFreed, (unsigned long long)pool.reused, (unsigned long long)made,
                    (unsigned long long)released, (unsigned long long)residency);
        std::fflush(stdout);
    };
    uint64_t passed = 0;
    uint32_t frames = 0;
    for (; passed < kTotal; ++frames) {
        ASSERT_LT(seconds(), 180.0) << "past the bound after " << frames << " frames, " << passed / MiB << " MiB";
        Builder b;
        const uint64_t bytes = 4 * MiB + uint64_t(frames) * 320 * KiB;
        const uint32_t side = 1024 + 8 * frames;
        const uint32_t S = b.scratch(bytes), T = b.texture(kTexColorTarget, Format::RGBA16Float, side, side);
        b.fill(S);
        b.render({{T, W, kStageColorTarget}});
        const PassGraph g = b.build();
        auto f = testkit::admit(*d, g);
        ASSERT_TRUE(f) << "frame " << frames;
        auto r = d->record(f, g);
        ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        const Serial s = recordAndSubmit(*d, r, g, 0, *f, [&](List& l, uint32_t p, Frame&) {
            if (p == 0) return l.fill(p, 0, bytes, 0x01020304u);
            Attachment at;
            at.use = 0, at.clear[0] = float(frames % 7) / 7.0f, at.clear[3] = 1.0f;
            PassEncoder* e = l.render(p, {&at, 1});
            if (!e) return false;
            e->end();
            return true;
        });
        ASSERT_NE(s, 0u) << r->refusal();
        ASSERT_EQ(outcomeOf(*d, s), Outcome::Completed) << "frame " << frames;
        f->release();
        r.reset();
        f.reset();
        d->reclaim();
        passed += bytes + uint64_t(side) * side * 8;
        if ((frames + 1) % 8 == 0) line("so far", frames + 1, passed);
    }
    line("done", frames, passed);
    EXPECT_GT(testkit::framePool(*d).textureFreed, 0u) << "the reclaim step freed no heap: the case has no power on M3";
    EXPECT_TRUE(testkit::noErrors(*d));
}

// The residency hold's bound (item G): what the reclaim step removes from Metal's residency set is kept alive past the
// removal's commit only while a submission is outstanding, so a device that goes quiet after a large job holds none of
// it. Three frames of memory past the frame pool's floor, each completed and released, then the reclaim step on the
// idle device: the backend holds nothing removed. Then one more frame and its completion: still nothing. Metal only (no
// other backend has the hold).
TEST(Release, NothingRemovedFromTheResidencySetStaysHeldOnAnIdleDevice) {
    if (testkit::executor() != "metal") GTEST_SKIP() << "Metal's residency hold";
    PLD_GPU_OPEN(d, testkit::options());
    constexpr uint64_t MiB = uint64_t(1) << 20;
    const auto frame = [&](uint64_t bytes) {
        Builder b;
        const uint32_t S = b.scratch(bytes);
        b.fill(S);
        const PassGraph g = b.build();
        auto f = testkit::admit(*d, g);
        if (!f) return false;
        auto r = d->record(f, g);
        const Serial s = recordAndSubmit(*d, r, g, 0, *f, [&](List& l, uint32_t p, Frame&) {
            return l.fill(p, 0, bytes, 0x01020304u);
        });
        if (s == 0 || outcomeOf(*d, s) != Outcome::Completed) return false;
        f->release();
        return true;
    };
    // A completion is delivered before the completion thread counts its submission done, so the check allows that
    // thread a bounded moment (2 s) to get there; the old hold keeps them until a later submission, never this soon.
    const auto heldWhenQuiet = [&] {
        const auto t0 = std::chrono::steady_clock::now();
        uint64_t n = testkit::residency(*d).holding;
        while (n && std::chrono::steady_clock::now() - t0 < std::chrono::seconds(2)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            n = testkit::residency(*d).holding;
        }
        return n;
    };
    for (uint64_t mb : {40, 56, 72}) ASSERT_TRUE(frame(mb * MiB)) << mb << " MiB";
    d->reclaim();  // the idle step: the chunks past the floor removed, and the removals committed
    ASSERT_GT(testkit::residency(*d).removed, 0u) << "the reclaim step removed nothing: the case has no power";
    EXPECT_EQ(heldWhenQuiet(), 0u) << "removed objects are held on an idle device";
    ASSERT_TRUE(frame(24 * MiB));
    d->reclaim();
    EXPECT_EQ(heldWhenQuiet(), 0u) << "removed objects are held after the next frame completed";
    EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::gpu::battery
