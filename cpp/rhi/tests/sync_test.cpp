// Derived synchronisation (src/common.cpp), without a GPU: what each declared use needs before it, per resource and
// queue, and what it needs nothing for. The backends record exactly this (Vulkan barriers, Metal queue barriers, queue
// waits); the battery proves on the GPU that it gives the oracle's frames.
#include "../src/common.h"

#include <gtest/gtest.h>

#include <map>
#include <vector>

namespace palladion::rhi::detail {
namespace {

struct Tex : TextureBase {
    SyncState sync;
};
struct Buf : Buffer {
    SyncState sync;
};
SyncState& stateOf(const Use& u) {
    return u.texture ? static_cast<Tex*>(u.texture)->sync : static_cast<Buf*>(u.buffer)->sync;
}

Use bufferUse(Buf* b, uint32_t stages, uint32_t access, bool write) {
    Use u;
    u.buffer = b;
    u.stages = stages;
    u.access = access;
    u.write = write;
    return u;
}
Use textureUse(Tex* t, uint32_t stages, uint32_t access, bool write, TextureState s, bool discard = false) {
    Use u;
    u.texture = t;
    u.stages = stages;
    u.access = access;
    u.write = write;
    u.state = s;
    u.discard = discard;
    return u;
}

class Sync : public ::testing::Test {
protected:
    Buf x, y;
    Tex t;
    uint64_t batch = 1;
    Derived pass(std::vector<Use> uses, uint32_t queue = 0, SameLayout same = sameVulkanLayout) {
        EXPECT_EQ(mergeUses(uses), nullptr);
        Derived d;
        derive(d, uses, queue, batch, true, same, stateOf);
        return d;
    }
    void submit() { ++batch; }  // the next pass belongs to the next submission
};

// Metal 4's ordering for an encoder `scope`; 0 stands for a queue-wide barrier (Vulkan's).
Ordering metal(uint64_t scope) { return {scope}; }

const Use kWriteX(Buf* b) { return bufferUse(b, kUseComputeShader, kAccShaderRead | kAccShaderWrite, true); }

TEST_F(Sync, NothingPendingNeedsNothing) {
    EXPECT_FALSE(pass({kWriteX(&x)}).barrier());
    EXPECT_FALSE(pass({kWriteX(&y)}).barrier()) << "an unrelated resource is no hazard";
}

TEST_F(Sync, ReadAfterWriteIsOneStagePreciseMemoryDependency) {
    pass({kWriteX(&x)});
    Derived d = pass({bufferUse(&x, kUseVertexInput, kAccVertexAttribute, false)});
    ASSERT_EQ(d.memory.size(), 1u);
    EXPECT_EQ(d.memory[0].srcStages, uint32_t(kUseComputeShader));
    EXPECT_EQ(d.memory[0].srcAccess, uint32_t(kAccShaderWrite));
    EXPECT_EQ(d.memory[0].dstStages, uint32_t(kUseVertexInput));
    EXPECT_EQ(d.memory[0].dstAccess, uint32_t(kAccVertexAttribute));
    EXPECT_TRUE(d.transitions.empty());
    EXPECT_FALSE(pass({bufferUse(&x, kUseVertexInput, kAccVertexAttribute, false)}).barrier())
        << "the write is already visible to vertex input";
    Derived f = pass({bufferUse(&x, kUseFragmentShader, kAccShaderRead, false)});
    ASSERT_EQ(f.memory.size(), 1u) << "visible to vertex input is not visible to the fragment shader";
    EXPECT_EQ(f.memory[0].dstStages, uint32_t(kUseFragmentShader));
}

// Where a barrier orders only its own encoder (Metal 4's consumer barrier), each further encoder reading the write
// waits for it again, and with the cache flush again: an execution barrier is one that does not flush, and a flush in
// another encoder's barrier is not ordered before this encoder's work (barriers order work, not other barriers).
// Within one encoder, once is enough.
TEST_F(Sync, AnEncoderScopedBarrierIsRepeatedPerReadingEncoder) {
    auto read = [&](uint64_t scope) {
        std::vector<Use> uses = {bufferUse(&x, kUseComputeShader, kAccShaderRead, false)};
        Derived d;
        derive(d, uses, 0, batch, true, noLayouts, stateOf, metal(scope));
        return d;
    };
    pass({kWriteX(&x)}, 0, noLayouts);
    Derived first = read(1);
    ASSERT_EQ(first.memory.size(), 1u);
    EXPECT_NE(first.memory[0].srcAccess, 0u) << "the first reader makes the write visible";
    EXPECT_FALSE(read(1).barrier()) << "the same encoder is ordered already";
    Derived second = read(2);
    ASSERT_EQ(second.memory.size(), 1u) << "another encoder is not ordered by the first one's barrier";
    EXPECT_EQ(second.memory[0].srcStages, uint32_t(kUseComputeShader));
    EXPECT_NE(second.memory[0].srcAccess, 0u) << "and its flush did not reach this encoder";
    EXPECT_FALSE(read(2).barrier()) << "the same encoder is ordered already";
    pass({kWriteX(&x)}, 0, noLayouts);
    EXPECT_TRUE(read(3).barrier());
    EXPECT_TRUE(read(4).barrier()) << "after the next write, each encoder waits again";
}

// A declared write adds its stages to the earlier writes' and readers' instead of replacing them: the write may run no
// work (a pass that draws nothing), and barriers order work only through operations that ran in the stages they name
// (Vulkan's chains form over operations, not stage masks), so a later barrier must name the earlier producer's own
// stage. The same holds for queue-wide barriers (Vulkan, scope 0).
TEST_F(Sync, AWriteKeepsTheEarlierProducers) {
    auto use = [&](Use u, uint64_t scope) {
        std::vector<Use> uses = {u};
        Derived d;
        derive(d, uses, 0, batch, true, noLayouts, stateOf, metal(scope));
        return d;
    };
    const Use computeWrite = kWriteX(&x);
    const Use fragmentWrite = bufferUse(&x, kUseFragmentShader, kAccShaderRead | kAccShaderWrite, true);
    const Use copyRead = bufferUse(&x, kUseCopy, kAccTransferRead, false);
    use(computeWrite, 1);
    Derived idle = use(fragmentWrite, 2);  // declared; it may run nothing
    ASSERT_EQ(idle.memory.size(), 1u);
    EXPECT_EQ(idle.memory[0].srcStages, uint32_t(kUseComputeShader));
    Derived read = use(copyRead, 3);
    ASSERT_EQ(read.memory.size(), 1u);
    EXPECT_EQ(read.memory[0].srcStages, uint32_t(kUseComputeShader | kUseFragmentShader))
        << "the reader names the compute write's own stage";
    Derived war = use(computeWrite, 4);
    ASSERT_EQ(war.memory.size(), 1u);
    EXPECT_EQ(war.memory[0].srcStages, uint32_t(kUseComputeShader | kUseFragmentShader | kUseCopy))
        << "a later write waits for every earlier writer and reader";

    y.sync = {};
    use(kWriteX(&y), 0);
    use(bufferUse(&y, kUseFragmentShader, kAccShaderRead | kAccShaderWrite, true), 0);
    Derived queueWide = use(bufferUse(&y, kUseCopy, kAccTransferRead, false), 0);
    ASSERT_EQ(queueWide.memory.size(), 1u);
    EXPECT_EQ(queueWide.memory[0].srcStages, uint32_t(kUseComputeShader | kUseFragmentShader))
        << "a queue-wide barrier names the compute write's own stage too";
}

// A semaphore wait orders the other queue's batch before this queue's commands in the stages it names (its batch and
// every later one), so a use at another stage waits for that batch itself rather than chaining from an earlier use:
// even after this queue's own write, which may have run nothing.
TEST_F(Sync, AUseAtAnotherStageWaitsForTheOtherQueuesWriteItself) {
    pass({copyDestinationUse(&x)}, 1);  // the copy queue writes x (batch 1)
    submit();
    Derived a = pass({bufferUse(&x, kUseFragmentShader, kAccShaderRead, false)});
    ASSERT_EQ(a.waits.size(), 1u);
    EXPECT_EQ(a.waits[0].batch, 1u);
    EXPECT_EQ(a.waits[0].dstStages, uint32_t(kUseFragmentShader));
    Derived b = pass({bufferUse(&x, kUseComputeShader, kAccShaderRead, false)});
    ASSERT_EQ(b.waits.size(), 1u) << "the fragment reader may have run nothing to chain from";
    EXPECT_EQ(b.waits[0].dstStages, uint32_t(kUseComputeShader));
    EXPECT_TRUE(b.memory.empty());
    EXPECT_TRUE(pass({bufferUse(&x, kUseComputeShader, kAccShaderRead, false)}).waits.empty())
        << "covered in this submission";
    pass({kWriteX(&x)});  // this queue's own write
    submit();
    EXPECT_TRUE(pass({bufferUse(&x, kUseFragmentShader, kAccShaderRead, false)}).waits.empty())
        << "a later submission at a stage the wait covered";
    Derived c = pass({bufferUse(&x, kUseVertexShader, kAccShaderRead, false)});
    ASSERT_EQ(c.waits.size(), 1u) << "a stage the wait did not cover";
    EXPECT_EQ(c.waits[0].batch, 1u);
    ASSERT_EQ(c.memory.size(), 1u);
    EXPECT_EQ(c.memory[0].srcStages, uint32_t(kUseComputeShader));
}

TEST_F(Sync, WriteAfterReadOnlyOrders) {
    pass({bufferUse(&x, kUseFragmentShader, kAccShaderRead, false)});  // read, never written
    Derived d = pass({copyDestinationUse(&x)});
    ASSERT_EQ(d.memory.size(), 1u);
    EXPECT_EQ(d.memory[0].srcStages, uint32_t(kUseFragmentShader));
    EXPECT_EQ(d.memory[0].srcAccess, 0u) << "write after read needs no memory made visible";
    EXPECT_EQ(d.memory[0].dstStages, uint32_t(kUseCopy));
}

TEST_F(Sync, WriteAfterWriteWaitsForTheWriteAndItsReaders) {
    pass({kWriteX(&x)});
    pass({bufferUse(&x, kUseFragmentShader, kAccShaderRead, false)});
    Derived d = pass({clearUse(&x)});
    ASSERT_EQ(d.memory.size(), 1u);
    EXPECT_EQ(d.memory[0].srcStages, uint32_t(kUseComputeShader | kUseFragmentShader));
    EXPECT_EQ(d.memory[0].dstStages, uint32_t(kUseClear));
}

TEST_F(Sync, DependenciesWithOneStagePairMerge) {
    pass({kWriteX(&x), kWriteX(&y)});
    Derived d = pass({bufferUse(&x, kUseFragmentShader, kAccShaderRead, false),
                      bufferUse(&y, kUseFragmentShader, kAccUniform, false)});
    ASSERT_EQ(d.memory.size(), 1u);
    EXPECT_EQ(d.memory[0].dstAccess, uint32_t(kAccShaderRead | kAccUniform));
}

TEST_F(Sync, AStorageTextureIsAWriteAndChangesLayout) {
    Derived w = pass({textureUse(&t, kUseComputeShader, kAccShaderRead | kAccShaderWrite, true, TextureState::Storage)});
    ASSERT_EQ(w.transitions.size(), 1u);
    EXPECT_TRUE(w.transitions[0].fromUndefined);
    EXPECT_EQ(w.transitions[0].dep.srcStages, 0u) << "nothing to wait for";
    Derived r = pass({textureUse(&t, kUseFragmentShader, kAccShaderRead, false, TextureState::Sampled)});
    ASSERT_EQ(r.transitions.size(), 1u);
    EXPECT_TRUE(r.memory.empty()) << "the layout change carries the dependency";
    const Transition& tr = r.transitions[0];
    EXPECT_FALSE(tr.fromUndefined);
    EXPECT_EQ(tr.from, TextureState::Storage);
    EXPECT_EQ(tr.to, TextureState::Sampled);
    // From the first change's whole second scope (the general layout's users), through which it is ordered.
    EXPECT_EQ(tr.dep.srcStages, uint32_t(kUseVertexShader | kUseFragmentShader | kUseComputeShader));
    EXPECT_EQ(tr.dep.srcAccess, uint32_t(kAccShaderWrite));
    // Its second scope is every stage that can use the read-only layout.
    EXPECT_EQ(tr.dep.dstStages,
              uint32_t(kUseVertexShader | kUseFragmentShader | kUseComputeShader | kUseDepthAttachment));
    EXPECT_EQ(tr.dep.dstAccess & kAccShaderRead, uint32_t(kAccShaderRead));
    // That orders a later reader after this change, but not after the first one (the change to the general layout),
    // which no barrier orders except through work that ran in its second scope after it: every later reader keeps a
    // barrier from the changes' second scopes, at the change's own stage too, and again after a barrier (work of
    // another resource may run in that scope after it).
    for (const uint32_t stage : {kUseComputeShader, kUseFragmentShader, kUseFragmentShader}) {
        Derived c = pass({textureUse(&t, stage, kAccShaderRead, false, TextureState::Sampled)});
        ASSERT_EQ(c.memory.size(), 1u);
        EXPECT_EQ(c.memory[0].srcStages,
                  uint32_t(kUseVertexShader | kUseFragmentShader | kUseComputeShader | kUseDepthAttachment));
    }
}

TEST_F(Sync, AFirstLayoutChangesWiderScopeCoversLaterUses) {
    Tex u;
    Derived r = pass({textureUse(&u, kUseFragmentShader, kAccShaderRead, false, TextureState::Sampled)});
    ASSERT_EQ(r.transitions.size(), 1u);
    EXPECT_FALSE(pass({textureUse(&u, kUseComputeShader, kAccShaderRead, false, TextureState::Sampled)}).barrier())
        << "the only change orders every obligation before it";
}

TEST_F(Sync, WithoutLayoutsATextureIsLikeABuffer) {
    pass({textureUse(&t, kUseComputeShader, kAccShaderRead | kAccShaderWrite, true, TextureState::Storage)}, 0,
         noLayouts);
    Derived r = pass({textureUse(&t, kUseFragmentShader, kAccShaderRead, false, TextureState::Sampled)}, 0, noLayouts);
    EXPECT_TRUE(r.transitions.empty());
    ASSERT_EQ(r.memory.size(), 1u);
    EXPECT_EQ(r.memory[0].srcStages, uint32_t(kUseComputeShader));
}

TEST_F(Sync, AClearedAttachmentDiscardsTheOldContents) {
    pass({textureUse(&t, kUseColorAttachment, kAccColorRead | kAccColorWrite, true, TextureState::ColorAttachment)});
    pass({textureUse(&t, kUseFragmentShader, kAccShaderRead, false, TextureState::Sampled)});
    Derived d = pass({textureUse(&t, kUseColorAttachment, kAccColorRead | kAccColorWrite, true,
                                 TextureState::ColorAttachment, true)});
    ASSERT_EQ(d.transitions.size(), 1u);
    EXPECT_TRUE(d.transitions[0].fromUndefined);
    EXPECT_EQ(d.transitions[0].dep.srcStages, uint32_t(kUseVertexShader | kUseFragmentShader | kUseComputeShader |
                                                       kUseColorAttachment | kUseDepthAttachment))
        << "after the earlier changes' second scopes, and so the write and its readers";
}

TEST_F(Sync, MergedUsesOfOneTexture) {
    std::vector<Use> uses = {textureUse(&t, kUseDepthAttachment, kAccDepthRead, false, TextureState::DepthReadOnly),
                             textureUse(&t, kUseFragmentShader, kAccShaderRead, false, TextureState::Sampled)};
    EXPECT_EQ(mergeUses(uses), nullptr) << "a read-only depth attachment may be sampled";
    ASSERT_EQ(uses.size(), 1u);
    EXPECT_EQ(uses[0].stages, uint32_t(kUseDepthAttachment | kUseFragmentShader));
    std::vector<Use> bad = {textureUse(&t, kUseFragmentShader, kAccShaderRead, false, TextureState::Sampled),
                            textureUse(&t, kUseComputeShader, kAccShaderWrite, true, TextureState::Storage)};
    EXPECT_EQ(mergeUses(bad), &t);
}

TEST_F(Sync, AnotherQueueWaitsForTheBatchItDependsOn) {
    pass({kWriteX(&x)});  // batch 1, main
    submit();
    Derived c = pass({copySourceUse(&x)}, 1);  // batch 2, copy queue
    EXPECT_FALSE(c.barrier()) << "the wait makes the write visible";
    ASSERT_EQ(c.waits.size(), 1u);
    EXPECT_EQ(c.waits[0].batch, 1u);
    EXPECT_EQ(c.waits[0].dstStages, uint32_t(kUseCopy));
    submit();
    // The main queue reads it too: its own write, not yet visible to the fragment shader there.
    Derived m = pass({bufferUse(&x, kUseFragmentShader, kAccShaderRead, false)});
    EXPECT_TRUE(m.waits.empty()) << "a read after a read on the other queue";
    ASSERT_EQ(m.memory.size(), 1u);
    submit();
    // Writing it again waits for the copy queue's read.
    Derived w = pass({kWriteX(&x)});
    ASSERT_EQ(w.waits.size(), 1u);
    EXPECT_EQ(w.waits[0].batch, 2u);
    EXPECT_EQ(w.waits[0].dstStages, uint32_t(kUseComputeShader));
}

TEST_F(Sync, ALayoutChangeAfterAQueueWaitChainsFromTheWait) {
    pass({textureUse(&t, kUseColorAttachment, kAccColorRead | kAccColorWrite, true, TextureState::ColorAttachment)});
    submit();
    Derived c = pass({copySourceUse(&t)}, 1);
    ASSERT_EQ(c.waits.size(), 1u);
    ASSERT_EQ(c.transitions.size(), 1u);
    EXPECT_FALSE(c.transitions[0].fromUndefined);
    EXPECT_EQ(c.transitions[0].dep.srcStages, uint32_t(kUseCopy)) << "the wait's stages, so the change follows it";
    EXPECT_EQ(c.transitions[0].dep.srcAccess, 0u);
}

TEST_F(Sync, ALayoutChangeWaitsForTheOtherQueuesReads) {
    pass({textureUse(&t, kUseColorAttachment, kAccColorRead | kAccColorWrite, true, TextureState::ColorAttachment)});
    submit();
    pass({copySourceUse(&t)});  // batch 2, main: the change to the copy-source layout
    submit();
    Derived c = pass({copySourceUse(&t)}, 1);  // batch 3, copy queue: reads in that layout
    EXPECT_TRUE(c.transitions.empty());
    submit();
    // Sampling on the main queue changes the layout under the copy queue's read: it must wait for it.
    Derived m = pass({textureUse(&t, kUseFragmentShader, kAccShaderRead, false, TextureState::Sampled)});
    ASSERT_EQ(m.transitions.size(), 1u);
    ASSERT_EQ(m.waits.size(), 1u);
    EXPECT_EQ(m.waits[0].batch, 3u);
    EXPECT_EQ(m.waits[0].dstStages, uint32_t(kUseFragmentShader));
    EXPECT_EQ(m.transitions[0].dep.srcStages & kUseFragmentShader, uint32_t(kUseFragmentShader))
        << "the change follows the wait";
}

TEST_F(Sync, UploadsDependOnEarlierSubmissionsAndOnEachOther) {
    pass({bufferUse(&x, kUseFragmentShader, kAccShaderRead, false)});  // batch 1
    submit();                                                          // batch 2 holds the uploads
    UploadSync a;
    deriveUpload(a, uploadUse(&x), batch, 0, sameVulkanLayout, x.sync);
    ASSERT_EQ(a.leading.memory.size(), 1u);
    EXPECT_EQ(a.leading.memory[0].srcStages, uint32_t(kUseFragmentShader));
    EXPECT_EQ(a.intra.srcStages, 0u);
    UploadSync b;
    deriveUpload(b, uploadUse(&x), batch, 0, sameVulkanLayout, x.sync);
    EXPECT_FALSE(b.leading.barrier());
    EXPECT_EQ(b.intra.srcStages, uint32_t(kUseCopy)) << "two copies into one buffer in call order";
    UploadSync c;
    deriveUpload(c, uploadUse(&y), batch, 0, sameVulkanLayout, y.sync);
    EXPECT_FALSE(c.leading.barrier());
    EXPECT_EQ(c.intra.srcStages, 0u);
    // The encoder that follows them sees the upload as a copy write.
    Derived d = pass({bufferUse(&x, kUseComputeShader, kAccUniform, false)});
    ASSERT_EQ(d.memory.size(), 1u);
    EXPECT_EQ(d.memory[0].srcStages, uint32_t(kUseCopy));
}

TEST_F(Sync, AnUploadIntoWhatTheOpenEncoderUsedRunsBeforeThatUse) {
    pass({kWriteX(&x)});  // batch 1
    submit();
    // The open encoder (batch 2) reads x, then x is uploaded (batch 3, which runs first).
    Derived r = pass({bufferUse(&x, kUseFragmentShader, kAccShaderRead, false)});
    ASSERT_EQ(r.memory.size(), 1u);
    UploadSync u;
    deriveUpload(u, uploadUse(&x), 3, 2, sameVulkanLayout, x.sync);
    ASSERT_EQ(u.leading.memory.size(), 1u) << "after the earlier submission's write";
    EXPECT_EQ(u.leading.memory[0].srcStages, uint32_t(kUseComputeShader));
    EXPECT_TRUE(u.encoderUsed);
    EXPECT_EQ(u.trailing.srcStages, uint32_t(kUseCopy));
    EXPECT_EQ(u.trailing.dstStages, uint32_t(kUseFragmentShader));
    EXPECT_EQ(u.trailing.dstAccess, uint32_t(kAccShaderRead));
    // The upload is now the last write; a later read at another stage waits for it.
    Derived c = pass({bufferUse(&x, kUseComputeShader, kAccShaderRead, false)});
    ASSERT_EQ(c.memory.size(), 1u);
    EXPECT_EQ(c.memory[0].srcStages & kUseCopy, uint32_t(kUseCopy));
}

// An upload staged after the open encoder wrote the resource runs before the encoder. The encoder's declared write may
// run nothing, so the trailing barrier (copy before the declared stage) does not carry the upload on to a later reader:
// the upload joins the producers and the reader names its copy stage too, with queue-wide and per-encoder barriers.
TEST_F(Sync, ALateUploadAfterTheEncodersWriteJoinsTheProducers) {
    for (const uint64_t scope : {0u, 1u}) {
        SCOPED_TRACE(scope ? "per encoder" : "queue-wide");
        Buf b;
        const Ordering o{scope};
        std::vector<Use> write = {bufferUse(&b, kUseFragmentShader, kAccShaderRead | kAccShaderWrite, true)};
        Derived w;
        derive(w, write, 0, 2, true, noLayouts, stateOf, o);  // the open encoder (batch 2) declares a write
        UploadSync u;
        deriveUpload(u, uploadUse(&b), 3, 2, noLayouts, b.sync, {});
        EXPECT_EQ(u.trailing.srcStages, uint32_t(kUseCopy));
        EXPECT_EQ(u.trailing.dstStages, uint32_t(kUseFragmentShader));
        std::vector<Use> read = {bufferUse(&b, kUseComputeShader, kAccShaderRead, false)};
        Derived r;
        derive(r, read, 0, 2, true, noLayouts, stateOf, o);
        ASSERT_EQ(r.memory.size(), 1u);
        EXPECT_EQ(r.memory[0].srcStages, uint32_t(kUseFragmentShader | kUseCopy));
        EXPECT_NE(r.memory[0].srcAccess & kAccTransferWrite, 0u) << "the copy's write is made visible";
    }
}

// Completion drops a set's readers (a later write need not wait for finished reads), never its producers: completion
// is not a device-side visibility operation, so a write is an obligation until a dependency that names it is encoded.
TEST_F(Sync, CompletionDropsReadersButNotAWritesObligation) {
    auto use = [&](Use u, SubmitSerial serial, SubmitSerial completed) {
        std::vector<Use> uses = {u};
        Derived d;
        derive(d, uses, 0, serial, true, noLayouts, stateOf, {0, serial, completed});
        return d;
    };
    const Use read = bufferUse(&x, kUseCopy, kAccTransferRead, false);
    use(kWriteX(&x), 1, 0);
    use(bufferUse(&y, kUseCopy, kAccTransferRead, false), 2, 0);  // an unrelated submission, which completes
    Derived r = use(read, 3, 2);
    ASSERT_EQ(r.memory.size(), 1u) << "submission 1's write is complete, but not yet visible to the copy";
    EXPECT_EQ(r.memory[0].srcStages, uint32_t(kUseComputeShader));
    EXPECT_NE(r.memory[0].srcAccess, 0u);
    Derived w = use(kWriteX(&x), 4, 2);
    ASSERT_EQ(w.memory.size(), 1u);
    EXPECT_EQ(w.memory[0].srcStages, uint32_t(kUseComputeShader | kUseCopy)) << "submission 3's read has not completed";
    use(read, 5, 4);
    Derived v = use(kWriteX(&x), 6, 5);
    ASSERT_EQ(v.memory.size(), 1u);
    EXPECT_EQ(v.memory[0].srcStages, uint32_t(kUseComputeShader)) << "the completed reads are dropped, the writes stay";
}

// The copy queue writes x (batch 1); one main submission (batch 2) records
// an empty native pass declaring a fragment write of x, then a compute read: the read must wait for batch 1 itself.
TEST_F(Sync, ACopyQueueWaitSurvivesADeclaredWrite) {
    std::vector<Use> copy = {copyDestinationUse(&x)};
    Derived c;
    derive(c, copy, 1, 1, true, noLayouts, stateOf);
    std::vector<Use> declared = {bufferUse(&x, kUseFragmentShader, kAccShaderRead | kAccShaderWrite, true)};
    std::vector<Use> read = {bufferUse(&x, kUseComputeShader, kAccShaderRead, false)};
    Derived a, b;
    derive(a, declared, 0, 2, true, noLayouts, stateOf);
    derive(b, read, 0, 2, true, noLayouts, stateOf);
    uint32_t waited = 0;
    for (const Derived* d : {&a, &b})
        for (const QueueWait& w : d->waits)
            if (w.batch == 1) waited |= w.dstStages;
    EXPECT_EQ(waited & kUseComputeShader, uint32_t(kUseComputeShader)) << "the declared write may have run nothing";
}

// A copy-queue encoder (batch 1) writes x; writeBuffer(x) while it is open (upload batch 2, run first, on the
// main queue); submit; a main-queue read of x (batch 3) must wait for the copy, which ran after the upload.
TEST_F(Sync, APrependedUploadDoesNotMaskACopyQueueWrite) {
    std::vector<Use> copy = {copyDestinationUse(&x)};
    Derived c;
    derive(c, copy, 1, 1, true, noLayouts, stateOf);
    UploadSync u;
    deriveUpload(u, uploadUse(&x), 2, 1, noLayouts, x.sync);
    std::vector<Use> read = {bufferUse(&x, kUseComputeShader, kAccShaderRead, false)};
    Derived r;
    derive(r, read, 0, 3, true, noLayouts, stateOf);
    bool waited = false;
    for (const QueueWait& w : r.waits) waited = waited || (w.batch == 1 && (w.dstStages & kUseComputeShader));
    EXPECT_TRUE(waited) << "the upload ran before the copy-queue write; the read must wait for that write";
}

// A copy-queue copy of x into y (batch 1) reads x; two main-queue clears of x (batches 2 and 3) must come after that
// read. The first waits for batch 1 at CLEAR; that wait's second scope takes in every later command of the main queue
// at CLEAR, so the second clear needs no wait of its own.
TEST_F(Sync, AWaitForTheOtherQueuesReadsCoversLaterSubmissions) {
    std::vector<Use> copy = {copySourceUse(&x), copyDestinationUse(&y)};
    Derived c;
    derive(c, copy, 1, 1, true, noLayouts, stateOf);
    std::vector<Use> clear = {clearUse(&x)};
    Derived first, second;
    derive(first, clear, 0, 2, true, noLayouts, stateOf);
    derive(second, clear, 0, 3, true, noLayouts, stateOf);
    ASSERT_EQ(first.waits.size(), 1u);
    EXPECT_EQ(first.waits[0].batch, 1u);
    EXPECT_EQ(first.waits[0].dstStages, uint32_t(kUseClear));
    EXPECT_TRUE(second.waits.empty()) << "the first clear's wait covers it";
    Derived compute;
    const std::vector<Use> write = {bufferUse(&x, kUseComputeShader, kAccShaderRead | kAccShaderWrite, true)};
    derive(compute, write, 0, 4, true, noLayouts, stateOf);
    ASSERT_EQ(compute.waits.size(), 1u) << "a write at another stage waits for it";
    EXPECT_EQ(compute.waits[0].dstStages, uint32_t(kUseComputeShader));
}

// A copy-queue write of x (batch 1); on the main queue a compute read of x (batch 2, waiting at COMPUTE);
// writeBuffer(x) before that encoder is submitted (upload batch 3, in the same submission, waiting at COPY); then a
// copy of x in the next submission (batch 4). The upload's wait covers it: no second wait at COPY.
TEST_F(Sync, AnUploadsWaitForTheOtherQueueCoversLaterUses) {
    Derived c;
    derive(c, std::vector<Use>{copyDestinationUse(&x)}, 1, 1, true, noLayouts, stateOf);
    Derived read;
    const std::vector<Use> computeRead = {bufferUse(&x, kUseComputeShader, kAccShaderRead, false)};
    derive(read, computeRead, 0, 2, true, noLayouts, stateOf);
    ASSERT_EQ(read.waits.size(), 1u);
    UploadSync u;
    deriveUpload(u, uploadUse(&x), 3, 2, noLayouts, x.sync);
    ASSERT_EQ(u.leading.waits.size(), 1u);
    EXPECT_EQ(u.leading.waits[0].dstStages, uint32_t(kUseCopy));
    Derived later;
    derive(later, std::vector<Use>{copySourceUse(&x), copyDestinationUse(&y)}, 0, 4, true, noLayouts, stateOf);
    EXPECT_TRUE(later.waits.empty()) << "the upload's wait at COPY covers the copy";
    EXPECT_FALSE(later.memory.empty()) << "the copy still needs the barrier after the upload's write";
}

}  // namespace
}  // namespace palladion::rhi::detail
