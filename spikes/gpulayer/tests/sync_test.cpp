// The derivation (src/common/sync.h) without a GPU: what each list records and what each join needs, including the
// cases the negative controls reopen.
#include <gtest/gtest.h>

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
