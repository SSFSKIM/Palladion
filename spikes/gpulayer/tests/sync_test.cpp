// The derivation (src/common/sync.h) without a GPU: what each list records and what each join needs, including the
// cases the negative controls reopen.
#include <gtest/gtest.h>

#include <algorithm>

#include "common/sync.h"

namespace gpu = palladion::gpu;
using namespace palladion::gpu::detail;

namespace {

UseRec use(ResourceSync& r, uint32_t stages, gpu::Access a) {
    const bool read = a == gpu::Access::Read || a == gpu::Access::ReadWrite;
    const bool write = a != gpu::Access::Read;
    return {&r, stages, accessFor(stages, read, write), write, a == gpu::Access::Overwrite};
}

TEST(Sync, IntraListReadAfterWriteGetsOneBarrier) {
    ResourceSync a, b;
    ListSync l;
    const UseRec p0[] = {use(a, gpu::kStageCompute, gpu::Access::Overwrite)};
    EXPECT_FALSE(l.pass(p0).any());  // a list's first use is a requirement, not a barrier
    const UseRec p1[] = {use(a, gpu::kStageCompute, gpu::Access::Read), use(b, gpu::kStageCompute, gpu::Access::Overwrite)};
    const Dep d1 = l.pass(p1);
    EXPECT_EQ(d1.srcStages, uint32_t(gpu::kStageCompute));
    EXPECT_EQ(d1.dstStages, uint32_t(gpu::kStageCompute));
    EXPECT_TRUE(d1.srcAccess & kAccShaderWrite);
    // The same read again at the same stage is covered.
    const UseRec p2[] = {use(a, gpu::kStageCompute, gpu::Access::Read)};
    EXPECT_FALSE(l.pass(p2).any());
    // A read at another stage is not.
    const UseRec p3[] = {use(a, gpu::kStageCopy, gpu::Access::Read)};
    EXPECT_TRUE(l.pass(p3).any());
}

TEST(Sync, WriteAfterReadInAListIsOrdered) {
    ResourceSync a;
    ListSync l;
    const UseRec p0[] = {use(a, gpu::kStageCompute, gpu::Access::Read)};
    l.pass(p0);
    const UseRec p1[] = {use(a, gpu::kStageCopy, gpu::Access::Write)};
    const Dep d = l.pass(p1);
    EXPECT_EQ(d.srcStages, uint32_t(gpu::kStageCompute));
    EXPECT_EQ(d.dstStages, uint32_t(gpu::kStageCopy));
}

TEST(Sync, JoinForReadOfEarlierWriteEvenWhenComplete) {
    ResourceSync a;
    ListSync w;
    const UseRec pw[] = {use(a, gpu::kStageCompute, gpu::Access::Overwrite)};
    w.pass(pw);
    EXPECT_FALSE(w.join(0).any());  // nothing owed yet
    w.commit(1);
    ListSync r;
    const UseRec pr[] = {use(a, gpu::kStageCopy, gpu::Access::Read)};
    r.pass(pr);
    EXPECT_TRUE(r.join(0).any());  // in flight
    ListSync r2;
    r2.pass(pr);
    EXPECT_TRUE(r2.join(1).any());  // completed: completion is not visibility
    ListSync r3(gpu::SyncMode::RetireWritesForReads);
    r3.pass(pr);
    EXPECT_FALSE(r3.join(1).any());  // the negative control drops it: this test is what catches it
}

TEST(Sync, OverwriteOfCompletedWorkNeedsNoJoin) {
    ResourceSync a;
    ListSync w;
    const UseRec pw[] = {use(a, gpu::kStageCompute, gpu::Access::Overwrite)};
    w.pass(pw);
    w.join(0);
    w.commit(1);
    ListSync rd;
    const UseRec pr[] = {use(a, gpu::kStageCompute, gpu::Access::Read)};
    rd.pass(pr);
    EXPECT_TRUE(rd.join(0).any());
    rd.commit(2);
    // Serial 1 wrote it and serial 2 read it. A new frame overwrites it.
    ListSync o1;
    o1.pass(pw);
    EXPECT_TRUE(o1.join(1).any());  // the read (serial 2) still runs: write after read
    ListSync o2;
    o2.pass(pw);
    EXPECT_FALSE(o2.join(2).any());  // both complete: none
    // A plain Write (old contents kept) after a completed write still joins (its later reads may see old bytes).
    // (Not on `a`: the reader's join above already discharged its write for every later stage.)
    ResourceSync b;
    ListSync wb;
    const UseRec pwb[] = {use(b, gpu::kStageCompute, gpu::Access::Overwrite)};
    wb.pass(pwb);
    wb.join(2);
    wb.commit(3);
    ListSync o3;
    const UseRec pwr[] = {use(b, gpu::kStageCompute, gpu::Access::Write)};
    o3.pass(pwr);
    EXPECT_TRUE(o3.join(3).any());
}

TEST(Sync, JoinDischargesEverythingOlder) {
    ResourceSync a;
    ListSync w;
    const UseRec pw[] = {use(a, gpu::kStageCompute, gpu::Access::Overwrite)};
    w.pass(pw);
    w.join(0);
    w.commit(1);
    ListSync r;
    const UseRec pr[] = {use(a, gpu::kStageCompute, gpu::Access::Read)};
    r.pass(pr);
    EXPECT_TRUE(r.join(0).any());
    r.commit(2);
    // A second reader after the first reader's join: the join covered the write for every stage.
    ListSync r2;
    const UseRec pc[] = {use(a, gpu::kStageCopy, gpu::Access::Read)};
    r2.pass(pc);
    EXPECT_FALSE(r2.join(0).any());
}

TEST(Sync, OracleAndDropModes) {
    ResourceSync a;
    ListSync o(gpu::SyncMode::Oracle);
    const UseRec p[] = {use(a, gpu::kStageCompute, gpu::Access::Overwrite)};
    EXPECT_FALSE(o.pass(p).any());  // the first pass: the join covers it
    EXPECT_TRUE(o.pass(p).any());
    EXPECT_TRUE(o.join(0).any());
    ListSync d(gpu::SyncMode::DropPassBarriers);
    d.pass(p);
    EXPECT_FALSE(d.pass(p).any());
    o.commit(1);
    ListSync j(gpu::SyncMode::DropListJoins);
    const UseRec pr[] = {use(a, gpu::kStageCompute, gpu::Access::Read)};
    j.pass(pr);
    EXPECT_FALSE(j.join(0).any());
}

}  // namespace

namespace {

// Frames recorded phase by phase: each barrier is paid once for the pack (a barrier is global), whatever its size.
TEST(Pack, PhaseOrderPaysEachBarrierOnce) {
    for (int frames : {1, 2, 7}) {
        std::vector<ResourceSync> y5(frames), target(frames), rb(frames);
        ListSync l;
        l.useMemo(nullptr);
        int barriers = 0;
        for (int k = 0; k < frames; ++k) {
            const UseRec p[] = {{&y5[k], gpu::kStageCompute, kAccShaderWrite, true, true, gpu::Ownership::FrameLocal}};
            barriers += l.pass(p).any();
        }
        for (int k = 0; k < frames; ++k) {
            const UseRec p[] = {{&y5[k], gpu::kStageCompute, kAccShaderRead, false, false, gpu::Ownership::FrameLocal},
                                {&target[k], gpu::kStageCompute, kAccShaderWrite, true, true, gpu::Ownership::FrameLocal}};
            barriers += l.pass(p).any();
        }
        for (int k = 0; k < frames; ++k) {
            const UseRec p[] = {{&target[k], gpu::kStageCopy, kAccCopyRead, false, false, gpu::Ownership::FrameLocal},
                                {&rb[k], gpu::kStageCopy, kAccCopyWrite, true, true, gpu::Ownership::FrameLocal}};
            barriers += l.pass(p).any();
        }
        EXPECT_EQ(barriers, 2) << frames;
        EXPECT_FALSE(l.join(0).any());  // frame memory: nothing to join, even with the earlier frames in flight
    }
}

// Frame memory joins nothing right after its slot is acquired, and joins the same frame's earlier list otherwise.
TEST(Pack, FrameLocalJoinsOnlyItsOwnFrame) {
    ResourceSync y5;
    y5.dead = true;  // a fresh or just-acquired slot
    ListSync a;
    a.useMemo(nullptr);
    const UseRec w[] = {{&y5, gpu::kStageCompute, kAccShaderWrite, true, false, gpu::Ownership::FrameLocal}};
    a.pass(w);
    EXPECT_FALSE(a.join(0).any());
    a.commit(1);
    // The same frame's next list reads it while list 1 is in flight: it joins.
    ListSync b;
    b.useMemo(nullptr);
    const UseRec r[] = {{&y5, gpu::kStageCompute, kAccShaderRead, false, false, gpu::Ownership::FrameLocal}};
    b.pass(r);
    EXPECT_TRUE(b.join(0).any());
    b.commit(2);
    // Even once the writing list completed: completion is not visibility.
    ResourceSync z;
    z.dead = true;
    ListSync c1, c2;
    c1.useMemo(nullptr);
    c2.useMemo(nullptr);
    const UseRec wz[] = {{&z, gpu::kStageCompute, kAccShaderWrite, true, false, gpu::Ownership::FrameLocal}};
    const UseRec rz[] = {{&z, gpu::kStageCompute, kAccShaderRead, false, false, gpu::Ownership::FrameLocal}};
    c1.pass(wz);
    c1.join(2);
    c1.commit(3);
    c2.pass(rz);
    EXPECT_TRUE(c2.join(3).any());
    c2.commit(4);
    // The slot acquired for the next frame (its last frame completed): nothing to join, read or write.
    z.dead = true;
    ListSync d;
    d.useMemo(nullptr);
    d.pass(wz);
    EXPECT_FALSE(d.join(4).any());
}

// The memo's barriers equal a fresh derivation's, over random shapes from a small vocabulary (compute passes reading
// and writing random buffers of random ownership, copies), each shape recorded twice (the second from the memo).
TEST(Memo, RandomShapesMatchFreshDerivation) {
    ShapeMemo memo;
    uint64_t rng = 12345;
    auto next = [&](uint32_t n) {
        rng = rng * 6364136223846793005ull + 1442695040888963407ull;
        return uint32_t(rng >> 33) % n;
    };
    for (int shape = 0; shape < 400; ++shape) {
        const uint32_t nres = 2 + next(6), npass = 1 + next(12);
        std::vector<std::vector<UseRec>> passes;
        std::vector<ResourceSync> res(nres);
        for (uint32_t p = 0; p < npass; ++p) {
            std::vector<UseRec> uses;
            const uint32_t nu = 1 + next(3);
            const uint32_t stage = next(4) == 0 ? gpu::kStageCopy : gpu::kStageCompute;
            for (uint32_t u = 0; u < nu; ++u) {
                ResourceSync* r = &res[next(nres)];
                if (std::any_of(uses.begin(), uses.end(), [&](const UseRec& x) { return x.res == r; })) continue;
                const bool write = next(2) == 0;
                const gpu::Ownership own = next(3) == 0 ? gpu::Ownership::Tracked : gpu::Ownership::FrameLocal;
                uses.push_back({r, stage, accessFor(stage, !write, write), write, false, own});
            }
            passes.push_back(uses);
        }
        for (int round = 0; round < 2; ++round) {
            ListSync fresh, memoised;
            fresh.useMemo(nullptr);
            memoised.useMemo(&memo);
            for (const auto& p : passes) {
                const Dep a = fresh.pass(p), b = memoised.pass(p);
                ASSERT_EQ(a.srcStages, b.srcStages) << shape;
                ASSERT_EQ(a.dstStages, b.dstStages) << shape;
                ASSERT_EQ(a.srcAccess, b.srcAccess) << shape;
                ASSERT_EQ(a.dstAccess, b.dstAccess) << shape;
            }
        }
    }
    EXPECT_GT(memo.hits(), 0u);
}

}  // namespace
