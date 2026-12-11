// The Metal 4 backend of palladion/gpu/gpu.h: recorders, command lists, passes and the legacy binder (mtl.h).
#include "mtl.h"

#include <cstring>

namespace palladion::gpu::detail::mtl {

// ---------------------------------------------------------------------------------------------------------------------
// Recorder: an argument table, a pool of lists (each a command buffer with its own allocator) and a pool of Stream
// chunks for pushed data
// ---------------------------------------------------------------------------------------------------------------------

MtlRecorder::MtlRecorder(MtlDevice* d) : dev(d) {
    MTL4ArgumentTableDescriptor* ad = [MTL4ArgumentTableDescriptor new];
    ad.maxBufferBindCount = kTableSlots;
    ad.initializeBindings = YES;
    NSError* err = nil;
    table = [dev->device newArgumentTableWithDescriptor:ad error:&err];
    if (!table)
        dev->errors.report("recorder: argument table: %s", err ? err.localizedDescription.UTF8String : "failed");
}

// A list may still be in flight: its command buffer, allocator, chunks and the table are released once the work
// submitted so far completed (Device::destroy's rule), so destroying a recorder never blocks.
MtlRecorder::~MtlRecorder() {
    Pool pool;
    for (auto& l : lists) {
        l->abandon();
        dev->releaseLater(nil, l->allocator);
        dev->releaseLater(nil, l->cmd);
        for (LegacyGroup* g : l->groups) delete g;  // the GPU reads the argument buffer in a chunk, not the group
        l->groups.clear();
        giveChunks(l->chunks);
    }
    lists.clear();
    for (Arena* a : allChunks) dev->destroy(a);
    dev->releaseLater(nil, table);
}

CommandList* MtlRecorder::begin(const char* label) {
    Pool pool;
    if (!table) return nullptr;
    MtlList* pick = nullptr;
    for (auto& l : lists) {
        if (l->state == MtlList::State::Ended) {
            const SubmitSerial s = l->serial.load(std::memory_order_acquire);
            if (s && dev->completed(s)) l->recycle();
        }
        if (!pick && l->state == MtlList::State::Free) pick = l.get();
    }
    if (!pick) {
        lists.push_back(std::make_unique<MtlList>(dev, this));
        pick = lists.back().get();
    }
    pick->begin(label);
    return pick;
}

Arena* MtlRecorder::takeChunk() {
    if (freeChunks.empty())
        for (auto& l : lists)
            if (l->state == MtlList::State::Ended) {
                const SubmitSerial s = l->serial.load(std::memory_order_acquire);
                if (s && dev->completed(s)) l->recycle();
            }
    if (!freeChunks.empty()) {
        Arena* a = freeChunks.back();
        freeChunks.pop_back();
        return a;
    }
    Arena* a = dev->createArena({kPushChunkBytes, Memory::Stream, "pgl push"});
    if (a) allChunks.push_back(a);
    return a;
}

void MtlRecorder::giveChunks(std::vector<Arena*>& chunks) {
    freeChunks.insert(freeChunks.end(), chunks.begin(), chunks.end());
    chunks.clear();
}

// ---------------------------------------------------------------------------------------------------------------------
// The list's life
// ---------------------------------------------------------------------------------------------------------------------

MtlList::MtlList(MtlDevice* d, MtlRecorder* r) : dev(d), rec(r) {
    cp.list = this;
    rp.list = this;
    np.list = this;
}

MtlList::~MtlList() {
    for (LegacyGroup* g : groups) delete g;
}

void MtlList::begin(const char* label) {
    // Reused only once its submission completed (MtlRecorder::begin), so its allocator may be reset.
    if (allocator)
        [allocator reset];
    else
        allocator = [dev->device newCommandAllocator];
    if (!cmd) cmd = [dev->device newCommandBuffer];
    [cmd beginCommandBufferWithAllocator:allocator];
    if (dev->debugLayer && label && *label) cmd.label = str(label);
    sync.reset(dev->sync);
    state = State::Recording;
    serial.store(0, std::memory_order_relaxed);
    ce = nil;
    re = nil;
    encStages = earlierStages = 0;
    pendingQueue = {};
    boundCompute = nullptr;
    open = Open::None;
    chunkUsed = 0;
    handedOff.clear();
    names = {};
    passes = passBarriers = 0;
}

void MtlList::recycle() {
    rec->giveChunks(chunks);
    chunkUsed = 0;
    for (LegacyGroup* g : groups) delete g;
    groups.clear();
    serial.store(0, std::memory_order_relaxed);
    state = State::Free;
}

void MtlList::abandon() {
    if (state != State::Recording) return;
    open = Open::None;
    closeEncoder();
    [cmd endCommandBuffer];
    state = State::Ended;
}

void MtlList::end() {
    Pool pool;
    if (state != State::Recording) {
        dev->errors.report("CommandList::end on a list that is not being recorded");
        return;
    }
    if (open != Open::None) {
        dev->errors.report("CommandList::end with a pass open (its end() was not called)");
        open = Open::None;
    }
    closeEncoder();
    [cmd endCommandBuffer];
    state = State::Ended;
}

bool MtlList::passOpen(const char* call) {
    if (state != State::Recording) {
        dev->errors.report("%s on a list that is not being recorded", call);
        return true;
    }
    if (open != Open::None) {
        dev->errors.report("%s while a pass is open", call);
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------------------------------------------------
// Encoders and barriers
// ---------------------------------------------------------------------------------------------------------------------

id<MTL4ComputeCommandEncoder> MtlList::computeEncoder() {
    if (ce) return ce;
    closeEncoder();
    ce = [cmd computeCommandEncoder];
    [ce setArgumentTable:rec->table];
    boundCompute = nullptr;
    applyPendingQueue(ce, kComputeEncoderStages);
    return ce;
}

void MtlList::closeEncoder() {
    if (ce) [ce endEncoding];
    if (re) [re endEncoding];
    ce = nil;
    re = nil;
    earlierStages |= encStages;
    encStages = 0;
}

// The dependency `d` before the next command of `enc`: an intra-encoder barrier for the source stages this encoder has
// run, a consumer queue barrier for those the list's earlier encoders ran (Metal says a queue barrier may sit
// anywhere in an encoder: it holds back the encoder's later work at `before`). Work of earlier lists is ordered by the
// join at submit, never here. Device visibility when the source wrote.
void MtlList::barrier(id<MTL4CommandEncoder> enc, const Dep& d, MTLStages kind) {
    if (!d.any()) return;
    const MTLStages src = mtlStages(d.srcStages);
    MTLStages dst = mtlStages(d.dstStages) & kind;
    if (!dst) dst = kind;  // a consumer at stages this encoder lacks: hold all of it back
    const MTL4VisibilityOptions vis = visibilityOf(d);
    if (const MTLStages intra = src & encStages & kind) {
        [enc barrierAfterEncoderStages:intra beforeEncoderStages:dst visibilityOptions:vis];
        ++passBarriers;
    }
    if (const MTLStages queued = src & earlierStages) {
        [enc barrierAfterQueueStages:queued beforeStages:dst visibilityOptions:vis];
        ++passBarriers;
    }
}

// A stamped barrier recorded while no compute encoder was open: a queue barrier at the start of the next encoder,
// after every source stage of everything before it on the queue.
void MtlList::applyPendingQueue(id<MTL4CommandEncoder> enc, MTLStages kind) {
    if (!pendingQueue.any()) return;
    MTLStages dst = mtlStages(pendingQueue.dstStages) & kind;
    if (!dst) dst = kind;
    [enc barrierAfterQueueStages:mtlStages(pendingQueue.srcStages) beforeStages:dst
               visibilityOptions:visibilityOf(pendingQueue)];
    ++passBarriers;
    pendingQueue = {};
}

Dep MtlList::derive(std::span<const Use> u) {
    mergeUses(u, recs, resourceOf);
    ++passes;
    return sync.pass(recs);
}

void MtlList::stampBarrier(const Dep& d) {
    Pool pool;
    if (!d.any()) return;
    if (ce)
        barrier(ce, d, kComputeEncoderStages);
    else
        pendingQueue.merge(d);
}

// ---------------------------------------------------------------------------------------------------------------------
// Pushed data
// ---------------------------------------------------------------------------------------------------------------------

StreamAlloc MtlList::pushAlloc(uint64_t bytes) {
    if (bytes > kPushChunkBytes) {
        dev->errors.report("pushed data of %llu bytes (a chunk holds %llu)", (unsigned long long)bytes,
                           (unsigned long long)kPushChunkBytes);
        return {};
    }
    uint64_t at = (chunkUsed + kPushAlign - 1) & ~(kPushAlign - 1);
    if (chunks.empty() || at + bytes > kPushChunkBytes) {
        Arena* a = rec->takeChunk();
        if (!a) return {};
        chunks.push_back(a);
        at = 0;
    }
    chunkUsed = at + bytes;
    Arena* a = chunks.back();
    return {a->cpu + at, a->gpu + at, a, at};
}

void MtlList::bindPush(const void* push, uint32_t bytes, uint32_t slots) {
    if (!bytes || !slots) return;
    if (bytes > kMaxPushBytes || !push) {
        dev->errors.report("a pushed block of %u bytes (at most %u)", bytes, kMaxPushBytes);
        return;
    }
    const StreamAlloc a = pushAlloc(bytes);
    if (!a.cpu) return;
    std::memcpy(a.cpu, push, bytes);
    for (uint32_t s = slots; s; s &= s - 1) [rec->table setAddress:a.gpu atIndex:NSUInteger(__builtin_ctz(s))];
}

void MtlList::setComputePipeline(MtlComputePipeline* p) {
    if (p == boundCompute) return;
    [ce setComputePipelineState:p->state];
    boundCompute = p;
}

// ---------------------------------------------------------------------------------------------------------------------
// Compute passes
// ---------------------------------------------------------------------------------------------------------------------

ComputePass* MtlList::beginCompute(const PassDesc& d) {
    Pool pool;
    if (passOpen("beginCompute")) return nullptr;
    const Dep dep = derive(d.uses);
    id<MTL4ComputeCommandEncoder> enc = computeEncoder();
    barrier(enc, dep, kComputeEncoderStages);
    encStages |= MTLStageDispatch;
    fillAddresses(d, cp.addresses);
    names.add(d.label);
    open = Open::Compute;
    return &cp;
}

ComputePass* MtlList::beginComputeStamped(const char* label) {
    Pool pool;
    if (passOpen("beginComputeStamped")) return nullptr;
    computeEncoder();
    encStages |= MTLStageDispatch;
    ++passes;
    names.add(label);
    open = Open::Compute;
    return &cp;
}

void MtlComputePass::dispatch(ComputePipeline* pipe, const void* push, uint32_t pushBytes, uint32_t x, uint32_t y,
                              uint32_t z) {
    Pool pool;
    if (list->open != MtlList::Open::Compute || !pipe) {
        list->dev->errors.report("dispatch outside a compute pass, or without a pipeline");
        return;
    }
    if (!x || !y || !z) return;  // nothing to run (Metal refuses an empty grid)
    auto* p = static_cast<MtlComputePipeline*>(pipe);
    list->bindPush(push, pushBytes, p->slots);
    list->setComputePipeline(p);
    [list->ce dispatchThreadgroups:MTLSizeMake(x, y, z) threadsPerThreadgroup:p->threads];
}

void MtlComputePass::dispatchIndirect(ComputePipeline* pipe, const void* push, uint32_t pushBytes, Region* args,
                                      uint64_t offset) {
    Pool pool;
    if (list->open != MtlList::Open::Compute || !pipe || !args || offset % 4 || offset + 12 > args->size) {
        list->dev->errors.report("dispatchIndirect: outside a compute pass, without a pipeline, or arguments not "
                                 "three aligned words inside their region");
        return;
    }
    auto* p = static_cast<MtlComputePipeline*>(pipe);
    list->bindPush(push, pushBytes, p->slots);
    list->setComputePipeline(p);
    [list->ce dispatchThreadgroupsWithIndirectBuffer:args->arena->gpu + args->offset + offset
                               threadsPerThreadgroup:p->threads];
}

void MtlComputePass::end() {
    if (list->open != MtlList::Open::Compute) {
        list->dev->errors.report("ComputePass::end without an open compute pass");
        return;
    }
    list->open = MtlList::Open::None;  // the compute encoder stays open for the next compute pass, copy or fill
}

// ---------------------------------------------------------------------------------------------------------------------
// Copies and fills: on the compute encoder
// ---------------------------------------------------------------------------------------------------------------------

void MtlList::encodeCopy(MtlArena* src, uint64_t srcOffset, MtlArena* dst, uint64_t dstOffset, uint64_t size) {
    encStages |= MTLStageBlit;
    [ce copyFromBuffer:src->buf sourceOffset:srcOffset toBuffer:dst->buf destinationOffset:dstOffset size:size];
}

void MtlList::encodeCopy(MtlTexture* src, MtlArena* dst, uint64_t dstOffset, uint32_t bytesPerRow) {
    encStages |= MTLStageBlit;
    const uint32_t h = src->desc.height;
    [ce copyFromTexture:src->tex
                     sourceSlice:0
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(0, 0, 0)
                      sourceSize:MTLSizeMake(src->desc.width, h, 1)
                        toBuffer:dst->buf
               destinationOffset:dstOffset
          destinationBytesPerRow:bytesPerRow
        destinationBytesPerImage:uint64_t(bytesPerRow) * h];
}

namespace {
bool inside(uint64_t offset, uint64_t size, uint64_t total) { return offset <= total && size <= total - offset; }
}  // namespace

void MtlList::copy(Arena* src, uint64_t srcOffset, Region* dst, uint64_t dstOffset, uint64_t size) {
    Pool pool;
    if (passOpen("copy")) return;
    if (!src || !dst || !inside(srcOffset, size, src->desc.size) || !inside(dstOffset, size, dst->size)) {
        dev->errors.report("copy: a range outside its arena or region");
        return;
    }
    if (!size) return;
    const Use u[] = {{dst, nullptr, dstOffset == 0 && size == dst->size ? Access::Overwrite : Access::Write, kStageCopy}};
    const Dep dep = derive(u);
    barrier(computeEncoder(), dep, kComputeEncoderStages);
    encodeCopy(static_cast<MtlArena*>(src), srcOffset, static_cast<MtlArena*>(dst->arena), dst->offset + dstOffset,
               size);
    names.add("copy");
}

void MtlList::copy(Region* src, uint64_t srcOffset, Region* dst, uint64_t dstOffset, uint64_t size) {
    Pool pool;
    if (passOpen("copy")) return;
    if (!src || !dst || !inside(srcOffset, size, src->size) || !inside(dstOffset, size, dst->size)) {
        dev->errors.report("copy: a range outside its region");
        return;
    }
    if (!size) return;
    const Use u[] = {{src, nullptr, Access::Read, kStageCopy},
                     {dst, nullptr, dstOffset == 0 && size == dst->size ? Access::Overwrite : Access::Write, kStageCopy}};
    const Dep dep = derive(u);
    barrier(computeEncoder(), dep, kComputeEncoderStages);
    encodeCopy(static_cast<MtlArena*>(src->arena), src->offset + srcOffset, static_cast<MtlArena*>(dst->arena),
               dst->offset + dstOffset, size);
    names.add("copy");
}

void MtlList::copy(Texture* src, Region* dst, uint64_t dstOffset, uint32_t bytesPerRow) {
    Pool pool;
    if (passOpen("copy")) return;
    const uint64_t rowBytes = src ? uint64_t(src->desc.width) * bytesPerTexel(src->desc.format) : 0;
    if (!src || !dst || src->desc.samples != 1 || bytesPerRow < rowBytes || bytesPerRow % 256 ||
        !inside(dstOffset, uint64_t(bytesPerRow) * src->desc.height, dst->size)) {
        dev->errors.report("copy: texture to region needs one sample, rows of a multiple of 256 bytes holding a row, "
                           "and room in the region");
        return;
    }
    const uint64_t bytes = uint64_t(bytesPerRow) * src->desc.height;
    const bool whole = dstOffset == 0 && bytesPerRow == rowBytes && bytes == dst->size;
    const Use u[] = {{nullptr, src, Access::Read, kStageCopy},
                     {dst, nullptr, whole ? Access::Overwrite : Access::Write, kStageCopy}};
    const Dep dep = derive(u);
    barrier(computeEncoder(), dep, kComputeEncoderStages);
    encodeCopy(static_cast<MtlTexture*>(src), static_cast<MtlArena*>(dst->arena), dst->offset + dstOffset, bytesPerRow);
    names.add("copy");
}

// Metal's fillBuffer writes one byte value; a value whose four bytes differ is written by the device's 32-bit fill
// kernel, which is a dispatch (so the fill declares the compute stage, not the copy stage).
void MtlList::fill(Region* r, uint64_t offset, uint64_t size, uint32_t value) {
    Pool pool;
    if (passOpen("fill")) return;
    if (!r || offset % 4 || size % 4 || !inside(offset, size, r->size)) {
        dev->errors.report("fill: offset and size must be multiples of 4 inside the region");
        return;
    }
    if (!size) return;
    const bool bytewise = value == (value & 0xFFu) * 0x01010101u;
    const Use u[] = {{r, nullptr, offset == 0 && size == r->size ? Access::Overwrite : Access::Write,
                      bytewise ? uint32_t(kStageCopy) : uint32_t(kStageCompute)}};
    const Dep dep = derive(u);
    barrier(computeEncoder(), dep, kComputeEncoderStages);
    auto* a = static_cast<MtlArena*>(r->arena);
    if (bytewise) {
        encStages |= MTLStageBlit;
        [ce fillBuffer:a->buf range:NSMakeRange(r->offset + offset, size) value:uint8_t(value)];
    } else {
        encStages |= MTLStageDispatch;
        MtlComputePipeline* f = dev->fill32.get();
        uint64_t at = a->gpu + r->offset + offset, words = size / 4;
        while (words) {
            const uint32_t n = uint32_t(std::min<uint64_t>(words, 1u << 30));
            struct {
                uint64_t dst;
                uint32_t count, value;
            } push{at, n, value};
            bindPush(&push, sizeof push, f->slots);
            setComputePipeline(f);
            [ce dispatchThreadgroups:MTLSizeMake((n + 255) / 256, 1, 1) threadsPerThreadgroup:f->threads];
            at += uint64_t(n) * 4;
            words -= n;
        }
    }
    names.add("fill");
}

void MtlList::copyStamped(Texture* src, Arena* dst, uint64_t dstOffset, uint32_t bytesPerRow) {
    Pool pool;
    if (passOpen("copyStamped")) return;
    computeEncoder();
    ++passes;
    encodeCopy(static_cast<MtlTexture*>(src), static_cast<MtlArena*>(dst), dstOffset, bytesPerRow);
}

void MtlList::copyStamped(Arena* src, uint64_t srcOffset, Arena* dst, uint64_t dstOffset, uint64_t size) {
    Pool pool;
    if (passOpen("copyStamped") || !size) return;
    computeEncoder();
    ++passes;
    encodeCopy(static_cast<MtlArena*>(src), srcOffset, static_cast<MtlArena*>(dst), dstOffset, size);
}

// ---------------------------------------------------------------------------------------------------------------------
// Render passes: an encoder each; vertices are pulled through pointers in the pushed block
// ---------------------------------------------------------------------------------------------------------------------

RenderPass* MtlList::beginRender(const RenderPassDesc& d) {
    Pool pool;
    if (passOpen("beginRender")) return nullptr;
    if (d.colors.size() > 8) {
        dev->errors.report("beginRender: more than 8 colour attachments");
        return nullptr;
    }
    // Attachments declare themselves: loading one reads it, and a cleared or don't-care one is overwritten whole.
    uses.clear();
    for (const ColorAttachment& c : d.colors) {
        if (!c.texture) {
            dev->errors.report("beginRender: a colour attachment without a texture");
            return nullptr;
        }
        uses.push_back({nullptr, c.texture, c.load == LoadOp::Load ? Access::ReadWrite : Access::Overwrite,
                        kStageColorTarget});
        if (c.resolve) uses.push_back({nullptr, c.resolve, Access::Overwrite, kStageColorTarget});
    }
    if (d.depth.texture)
        uses.push_back({nullptr, d.depth.texture,
                        d.depth.readOnly                ? Access::Read
                        : d.depth.load == LoadOp::Load ? Access::ReadWrite
                                                        : Access::Overwrite,
                        kStageDepthTarget});
    uses.insert(uses.end(), d.pass.uses.begin(), d.pass.uses.end());
    const Dep dep = derive(uses);
    closeEncoder();
    MTL4RenderPassDescriptor* pd = [MTL4RenderPassDescriptor new];
    auto loadAction = [](LoadOp l) {
        return l == LoadOp::Clear ? MTLLoadActionClear : l == LoadOp::Load ? MTLLoadActionLoad : MTLLoadActionDontCare;
    };
    for (size_t i = 0; i < d.colors.size(); ++i) {
        const ColorAttachment& c = d.colors[i];
        MTLRenderPassColorAttachmentDescriptor* a = pd.colorAttachments[i];
        a.texture = static_cast<MtlTexture*>(c.texture)->tex;
        a.loadAction = loadAction(c.load);
        a.clearColor = MTLClearColorMake(c.clear[0], c.clear[1], c.clear[2], c.clear[3]);
        if (c.resolve) {
            a.resolveTexture = static_cast<MtlTexture*>(c.resolve)->tex;
            a.storeAction =
                c.store == StoreOp::Store ? MTLStoreActionStoreAndMultisampleResolve : MTLStoreActionMultisampleResolve;
        } else {
            a.storeAction = c.store == StoreOp::Store ? MTLStoreActionStore : MTLStoreActionDontCare;
        }
    }
    if (d.depth.texture) {
        MTLRenderPassDepthAttachmentDescriptor* a = pd.depthAttachment;
        a.texture = static_cast<MtlTexture*>(d.depth.texture)->tex;
        a.loadAction = d.depth.readOnly ? MTLLoadActionLoad : loadAction(d.depth.load);
        a.storeAction = d.depth.readOnly || d.depth.store == StoreOp::Store ? MTLStoreActionStore : MTLStoreActionDontCare;
        a.clearDepth = d.depth.clear;
    }
    re = [cmd renderCommandEncoderWithDescriptor:pd];
    if (!re) {
        dev->errors.report("beginRender '%s': Metal refused the render pass", d.pass.label);
        return nullptr;
    }
    if (dev->debugLayer && d.pass.label && *d.pass.label) re.label = str(d.pass.label);
    applyPendingQueue(re, kRenderEncoderStages);
    barrier(re, dep, kRenderEncoderStages);
    [re setArgumentTable:rec->table atStages:MTLRenderStageVertex | MTLRenderStageFragment];
    encStages = kRenderEncoderStages;
    fillAddresses(d.pass, rp.addresses);
    rp.pipe = nullptr;
    names.add(d.pass.label);
    open = Open::Render;
    return &rp;
}

bool MtlRenderPass::setPipeline(RenderPipeline* p) {
    if (list->open != MtlList::Open::Render || !p) {
        list->dev->errors.report("draw outside a render pass, or without a pipeline");
        return false;
    }
    auto* x = static_cast<MtlRenderPipeline*>(p);
    if (x != pipe) {
        id<MTL4RenderCommandEncoder> re = list->re;
        [re setRenderPipelineState:x->state];
        [re setDepthStencilState:x->depth];
        [re setCullMode:x->cull];
        [re setFrontFacingWinding:MTLWindingCounterClockwise];
        pipe = x;
    }
    return true;
}

void MtlRenderPass::draw(RenderPipeline* p, const void* push, uint32_t pushBytes, uint32_t vertexCount,
                         uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) {
    Pool pool;
    if (!setPipeline(p) || !vertexCount || !instanceCount) return;
    list->bindPush(push, pushBytes, pipe->slots);
    [list->re drawPrimitives:MTLPrimitiveTypeTriangle
                 vertexStart:firstVertex
                 vertexCount:vertexCount
               instanceCount:instanceCount
                baseInstance:firstInstance];
}

void MtlRenderPass::drawIndexed(RenderPipeline* p, const void* push, uint32_t pushBytes, Arena* index, uint64_t offset,
                                uint32_t indexCount, uint32_t instanceCount, int32_t baseVertex,
                                uint32_t firstInstance) {
    Pool pool;
    if (!setPipeline(p) || !indexCount || !instanceCount) return;
    if (!index || offset % 4 || !inside(offset, uint64_t(indexCount) * 4, index->desc.size)) {
        list->dev->errors.report("drawIndexed: indices outside their arena, or not 4-byte aligned");
        return;
    }
    list->bindPush(push, pushBytes, pipe->slots);
    [list->re drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                         indexCount:indexCount
                          indexType:MTLIndexTypeUInt32
                        indexBuffer:index->gpu + offset
                  indexBufferLength:index->desc.size - offset
                      instanceCount:instanceCount
                         baseVertex:baseVertex
                       baseInstance:firstInstance];
}

void MtlRenderPass::drawIndirect(RenderPipeline* p, const void* push, uint32_t pushBytes, Region* args,
                                 uint64_t offset) {
    Pool pool;
    if (!setPipeline(p)) return;
    if (!args || offset % 4 || !inside(offset, 16, args->size)) {
        list->dev->errors.report("drawIndirect: arguments not four aligned words inside their region");
        return;
    }
    list->bindPush(push, pushBytes, pipe->slots);
    [list->re drawPrimitives:MTLPrimitiveTypeTriangle indirectBuffer:args->arena->gpu + args->offset + offset];
}

void MtlRenderPass::end() {
    Pool pool;
    if (list->open != MtlList::Open::Render) {
        list->dev->errors.report("RenderPass::end without an open render pass");
        return;
    }
    list->closeEncoder();
    list->open = MtlList::Open::None;
}

// ---------------------------------------------------------------------------------------------------------------------
// Native passes: the command buffer, behind a producer barrier for the pass's declared dependency
// ---------------------------------------------------------------------------------------------------------------------

NativePass* MtlList::beginNative(const PassDesc& d) {
    Pool pool;
    if (passOpen("beginNative")) return nullptr;
    Dep dep = derive(d.uses);
    closeEncoder();
    dep.merge(pendingQueue);
    pendingQueue = {};
    if (dep.any()) {
        // The pass makes its own encoders, so the barrier goes ahead of them: an encoder holding only a producer
        // barrier, after the dependency's sources in everything before it, before every stage of later encoders.
        id<MTL4ComputeCommandEncoder> enc = [cmd computeCommandEncoder];
        MTLStages after = mtlStages(dep.srcStages);
        [enc barrierAfterStages:after ? after : kEveryStage beforeQueueStages:kEveryStage visibilityOptions:visibilityOf(dep)];
        [enc endEncoding];
        ++passBarriers;
    }
    names.add(d.label);
    open = Open::Native;
    return &np;
}

void* MtlNativePass::encoder() { return (__bridge void*)list->cmd; }

void MtlNativePass::end() {
    if (list->open != MtlList::Open::Native) {
        list->dev->errors.report("NativePass::end without an open native pass");
        return;
    }
    list->open = MtlList::Open::None;
    list->earlierStages |= kEveryStage;  // what the pass ran is its own: later dependencies wait on every stage
}

// ---------------------------------------------------------------------------------------------------------------------
// Hand-offs (rule 3): Metal hands off on the CPU, once the handing-off submission completed
// ---------------------------------------------------------------------------------------------------------------------

void MtlList::handOff(Texture* t) {
    if (passOpen("handOff")) return;
    auto* x = static_cast<MtlTexture*>(t);
    if (!x || x->held) {
        dev->errors.report("handOff: texture '%s' is already handed off", t ? t->desc.label : "(null)");
        return;
    }
    x->held = true;
    x->heldFrom = 0;
    handedOff.push_back(x);
}

void MtlList::takeBack(Texture* t) {
    if (passOpen("takeBack")) return;
    auto* x = static_cast<MtlTexture*>(t);
    if (!x || !x->held || !x->heldFrom || !dev->completed(x->heldFrom)) {
        dev->errors.report("takeBack: texture '%s' is not handed off by a submission that has completed",
                           t ? t->desc.label : "(null)");
        return;
    }
    x->held = false;
    x->heldFrom = 0;
}

// ---------------------------------------------------------------------------------------------------------------------
// The legacy binder (legacy.h): cpp/rhi's per-frame bind groups on the layer
// ---------------------------------------------------------------------------------------------------------------------

ComputePipeline* MtlBinder::createComputePipeline(const legacy::PipelineDesc& d) {
    MtlComputePipeline* p = dev->makeComputePipeline(d.code, d.label);
    if (!p) return nullptr;
    for (size_t g = 0; g < d.groups.size(); ++g)
        if (g >= kTableSlots || !(p->slots & (1u << g))) {
            dev->errors.report("legacy pipeline '%s': entry '%s' declares no argument buffer for group %zu at "
                               "buffer(%zu)",
                               d.label, d.code.entry, g, g);
            delete p;
            return nullptr;
        }
    p->legacy = true;
    for (const legacy::Group& g : d.groups) p->legacyGroups.push_back(uint32_t(g.bindings.size()));
    return p;
}

// What cpp/rhi does per group per frame: make the group (the object and a copy of its entries; createBindGroup), write
// its argument buffer (8 bytes per binding: a GPU address or a resource id) and bind its address at index g
// (setBindGroup); the group is freed once the list's submission completed (destroy, deferred). Then the dispatch.
void MtlBinder::dispatch(ComputePass& pass, ComputePipeline* pipe,
                         std::span<const std::span<const legacy::Entry>> groups, uint32_t x, uint32_t y, uint32_t z) {
    Pool pool;
    MtlList* l = static_cast<MtlComputePass&>(pass).list;
    auto* p = static_cast<MtlComputePipeline*>(pipe);
    if (l->open != MtlList::Open::Compute || !p || !p->legacy || groups.size() != p->legacyGroups.size()) {
        dev->errors.report("legacy dispatch: outside a compute pass, not a legacy pipeline, or %zu groups for its %zu",
                           groups.size(), p ? p->legacyGroups.size() : size_t(0));
        return;
    }
    for (size_t g = 0; g < groups.size(); ++g) {
        const std::span<const legacy::Entry> es = groups[g];
        if (es.size() != p->legacyGroups[g]) {
            dev->errors.report("legacy dispatch: group %zu has %zu bindings, its layout %u", g, es.size(),
                               p->legacyGroups[g]);
            return;
        }
        auto* group = new LegacyGroup;
        group->entries.assign(es.begin(), es.end());
        const StreamAlloc a = l->pushAlloc(8 * es.size());
        if (!a.cpu) {
            delete group;
            return;
        }
        for (size_t b = 0; b < es.size(); ++b) {
            const legacy::Entry& e = es[b];
            const uint64_t v = e.texture  ? static_cast<MtlTexture*>(e.texture)->tex.gpuResourceID._impl
                               : e.arena ? e.arena->gpu + e.offset
                                         : 0;
            std::memcpy(a.cpu + 8 * b, &v, 8);
        }
        group->address = a.gpu;
        l->groups.push_back(group);
        [l->rec->table setAddress:a.gpu atIndex:g];
    }
    if (!x || !y || !z) return;
    l->setComputePipeline(p);
    [l->ce dispatchThreadgroups:MTLSizeMake(x, y, z) threadsPerThreadgroup:p->threads];
}

}  // namespace palladion::gpu::detail::mtl
