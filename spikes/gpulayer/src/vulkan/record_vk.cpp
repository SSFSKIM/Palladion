// The Vulkan backend's recording: recorders, command lists, passes, copies, and the legacy binder (legacy.h).
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <iterator>

#include "vk.h"

namespace palladion::gpu::vk {

namespace {

void recordDep(VkCommandBuffer cb, const Dep& d) {
    VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    mb.srcStageMask = vkStages(d.srcStages);
    mb.srcAccessMask = vkAccess(d.srcAccess);
    mb.dstStageMask = vkStages(d.dstStages);
    mb.dstAccessMask = vkAccess(d.dstAccess);
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.memoryBarrierCount = 1;
    di.pMemoryBarriers = &mb;
    vkCmdPipelineBarrier2(cb, &di);
}

VArena* arenaOf(Region* r) { return static_cast<VArena*>(r->arena); }

}  // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Recorder
// ---------------------------------------------------------------------------------------------------------------------

VRecorder::~VRecorder() {
    // The pool and its buffers (and the legacy pools) go once every submission made so far completed; the lists' pins
    // go now (ListSync's destructor), as nothing of this recorder will be submitted again.
    lists.clear();
    dev.later([d = dev.dev, pool = pool, pools = descPools] {
        vkDestroyCommandPool(d, pool, nullptr);
        for (VkDescriptorPool p : pools) vkDestroyDescriptorPool(d, p, nullptr);
    });
}

CommandList* VRecorder::begin(const char* label) {
    VList* l = nullptr;
    for (auto& x : lists) {
        const uint8_t s = x->state.load();
        if (s == VList::Idle || (s == VList::Submitted && dev.completed(x->serial.load()))) {
            l = x.get();
            break;
        }
    }
    if (!l) {
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = pool;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = 1;
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        if (const VkResult r = vkAllocateCommandBuffers(dev.dev, &ai, &cmd); r != VK_SUCCESS) {
            dev.report("begin '%s': vkAllocateCommandBuffers failed (%d)", label, int(r));
            return nullptr;
        }
        lists.push_back(std::make_unique<VList>(dev, *this, cmd));
        l = lists.back().get();
    } else {
        l->recycle();
    }
    l->start(label);
    return l;
}

VkDescriptorSet VRecorder::allocate(VkDescriptorSetLayout layout, VkDescriptorPool& from) {
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &layout;
    for (auto it = descPools.rbegin(); it != descPools.rend(); ++it) {
        ai.descriptorPool = *it;
        VkDescriptorSet set = VK_NULL_HANDLE;
        const VkResult r = vkAllocateDescriptorSets(dev.dev, &ai, &set);
        if (r == VK_SUCCESS) {
            from = *it;
            return set;
        }
        if (r != VK_ERROR_OUT_OF_POOL_MEMORY && r != VK_ERROR_FRAGMENTED_POOL) {
            dev.report("legacy dispatch: vkAllocateDescriptorSets failed (%d)", int(r));
            return VK_NULL_HANDLE;
        }
    }
    // A new pool, as production grows its shared pools (each set freed on its own: FREE_DESCRIPTOR_SET).
    const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 512},
                                          {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1024},
                                          {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 256},
                                          {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 256}};
    VkDescriptorPoolCreateInfo pci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pci.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    pci.maxSets = 512;
    pci.poolSizeCount = uint32_t(std::size(sizes));
    pci.pPoolSizes = sizes;
    VkDescriptorPool p = VK_NULL_HANDLE;
    if (const VkResult r = vkCreateDescriptorPool(dev.dev, &pci, nullptr, &p); r != VK_SUCCESS) {
        dev.report("legacy dispatch: vkCreateDescriptorPool failed (%d)", int(r));
        return VK_NULL_HANDLE;
    }
    descPools.push_back(p);
    ai.descriptorPool = p;
    VkDescriptorSet set = VK_NULL_HANDLE;
    if (const VkResult r = vkAllocateDescriptorSets(dev.dev, &ai, &set); r != VK_SUCCESS) {
        dev.report("legacy dispatch: vkAllocateDescriptorSets failed in a new pool (%d)", int(r));
        return VK_NULL_HANDLE;
    }
    from = p;
    return set;
}

// ---------------------------------------------------------------------------------------------------------------------
// Command list
// ---------------------------------------------------------------------------------------------------------------------

void VList::recycle() {
    // Its submission completed (or it was never submitted): its pins and its legacy sets go.
    sync.release();
    for (auto& [pool, set] : legacySets) vkFreeDescriptorSets(dev.dev, pool, 1, &set);
    legacySets.clear();
}

void VList::start(const char* l) {
    label = l ? l : "";
    sync.reset(dev.mode);
    open = None;
    boundCompute = VK_NULL_HANDLE;
    tableCompute = tableGraphics = false;
    hostStages = hostAccess = 0;
    compute.list = render.list = native.list = this;
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (const VkResult r = vkBeginCommandBuffer(cmd, &bi); r != VK_SUCCESS) {
        dev.report("begin '%s': vkBeginCommandBuffer failed (%d)", label.c_str(), int(r));
        return;
    }
    dev.name(VK_OBJECT_TYPE_COMMAND_BUFFER, uint64_t(cmd), label.c_str());
    state.store(Recording);
}

bool VList::closed(const char* what) {
    if (state.load() != Recording) {
        dev.report("%s: list '%s' is not recording", what, label.c_str());
        return true;
    }
    if (open != None) {
        dev.report("%s: list '%s' has a pass open", what, label.c_str());
        return true;
    }
    return false;
}

void VList::barrier(const Dep& d) { recordDep(cmd, d); }

void VList::beginPass(std::span<const Use> uses, const char*) {
    detail::mergeUses(uses, recs, detail::resourceOf);
    const Dep d = sync.pass(recs);
    dev.nPasses.fetch_add(1, std::memory_order_relaxed);
    if (d.any()) {
        barrier(d);
        dev.nPassBarriers.fetch_add(1, std::memory_order_relaxed);
    }
    for (const Use& u : uses)
        if (u.region && static_cast<RegionBase*>(u.region)->readback && u.access != Access::Read) {
            hostStages |= u.stages;
            hostAccess |= detail::accessFor(u.stages, false, true);
        }
}

void VList::bindTable(VkPipelineBindPoint bp) {
    vkCmdBindDescriptorSets(cmd, bp, dev.pipeLayout, 0, 1, &dev.tableSet, 0, nullptr);
}

void VList::push(const void* data, uint32_t bytes) {
    if (!bytes) return;
    if (!data || bytes > kMaxPushBytes) {
        dev.report("list '%s': %u pushed bytes (at most %u)", label.c_str(), bytes, kMaxPushBytes);
        return;
    }
    if (bytes % 4) {
        uint8_t padded[kMaxPushBytes] = {};
        std::memcpy(padded, data, bytes);
        vkCmdPushConstants(cmd, dev.pipeLayout, VK_SHADER_STAGE_ALL, 0, (bytes + 3) & ~3u, padded);
    } else {
        vkCmdPushConstants(cmd, dev.pipeLayout, VK_SHADER_STAGE_ALL, 0, bytes, data);
    }
}

ComputePass* VList::beginCompute(const PassDesc& d) {
    if (closed("beginCompute")) return nullptr;
    beginPass(d.uses, d.label);
    detail::fillAddresses(d, compute.addresses);
    open = Compute;
    return &compute;
}

RenderPass* VList::beginRender(const RenderPassDesc&) {
    if (closed("beginRender")) return nullptr;
    dev.report("beginRender: render passes are not built in the spike's Vulkan backend yet");
    return nullptr;
}

NativePass* VList::beginNative(const PassDesc& d) {
    if (closed("beginNative")) return nullptr;
    beginPass(d.uses, d.label);
    open = Native;
    return &native;
}

void* VNativePass::encoder() { return list->cmd; }

void VNativePass::end() {
    // The pass's own commands may have bound anything: nothing bound is known any more.
    list->open = VList::None;
    list->boundCompute = VK_NULL_HANDLE;
    list->tableCompute = list->tableGraphics = false;
}

void VComputePass::dispatch(ComputePipeline* pipe, const void* push, uint32_t pushBytes, uint32_t x, uint32_t y,
                            uint32_t z) {
    if (!x || !y || !z) return;
    auto* p = static_cast<VCompute*>(pipe);
    VList& l = *list;
    if (!p || p->legacy) {
        l.dev.report("dispatch: %s", p ? "a legacy pipeline (dispatch it through legacy::binder)" : "no pipeline");
        return;
    }
    if (l.boundCompute != p->pipeline) {
        vkCmdBindPipeline(l.cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p->pipeline);
        l.boundCompute = p->pipeline;
    }
    if (!l.tableCompute) {
        l.bindTable(VK_PIPELINE_BIND_POINT_COMPUTE);
        l.tableCompute = true;
    }
    l.push(push, pushBytes);
    vkCmdDispatch(l.cmd, x, y, z);
}

void VComputePass::dispatchIndirect(ComputePipeline* pipe, const void* push, uint32_t pushBytes, Region* args,
                                    uint64_t offset) {
    auto* p = static_cast<VCompute*>(pipe);
    VList& l = *list;
    if (!p || p->legacy || !args || offset % 4 || offset + 12 > args->size) {
        l.dev.report("dispatchIndirect: no pipeline (or a legacy one), or no 12 aligned bytes of arguments at %" PRIu64,
                     offset);
        return;
    }
    if (l.boundCompute != p->pipeline) {
        vkCmdBindPipeline(l.cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p->pipeline);
        l.boundCompute = p->pipeline;
    }
    if (!l.tableCompute) {
        l.bindTable(VK_PIPELINE_BIND_POINT_COMPUTE);
        l.tableCompute = true;
    }
    l.push(push, pushBytes);
    vkCmdDispatchIndirect(l.cmd, arenaOf(args)->buffer, args->offset + offset);
}

void VComputePass::end() { list->open = VList::None; }

void VRenderPass::draw(RenderPipeline*, const void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t) {}
void VRenderPass::drawIndexed(RenderPipeline*, const void*, uint32_t, Arena*, uint64_t, uint32_t, uint32_t, int32_t,
                              uint32_t) {}
void VRenderPass::drawIndirect(RenderPipeline*, const void*, uint32_t, Region*, uint64_t) {}
void VRenderPass::end() { list->open = VList::None; }
bool VRenderPass::bind(RenderPipeline*, const void*, uint32_t) { return false; }

void VList::recordCopy(VArena* src, uint64_t srcOffset, VArena* dst, uint64_t dstOffset, uint64_t size) {
    const VkBufferCopy c{srcOffset, dstOffset, size};
    vkCmdCopyBuffer(cmd, src->buffer, dst->buffer, 1, &c);
}

bool VList::recordCopy(VTexture* src, VArena* dst, uint64_t dstOffset, uint32_t bytesPerRow, uint64_t room) {
    const uint32_t bpp = bytesPerTexel(src->desc.format);
    const uint32_t w = src->desc.width, h = src->desc.height;
    if (src->desc.samples != 1 || !bpp || bytesPerRow % 256 || bytesPerRow % bpp || bytesPerRow < uint64_t(w) * bpp ||
        dstOffset % bpp || uint64_t(bytesPerRow) * (h - 1) + uint64_t(w) * bpp > room) {
        dev.report("copy texture '%s': a multisampled texture, or rows of %u bytes (a multiple of 256 holding %u texels) "
                   "that do not fit the destination",
                   src->desc.label, bytesPerRow, w);
        return false;
    }
    VkBufferImageCopy c{};
    c.bufferOffset = dstOffset;
    c.bufferRowLength = bytesPerRow / bpp;
    c.bufferImageHeight = h;
    c.imageSubresource = {src->aspect, 0, 0, 1};
    c.imageExtent = {w, h, 1};
    vkCmdCopyImageToBuffer(cmd, src->image, VK_IMAGE_LAYOUT_GENERAL, dst->buffer, 1, &c);
    return true;
}

void VList::copy(Arena* src, uint64_t srcOffset, Region* dst, uint64_t dstOffset, uint64_t size) {
    if (closed("copy")) return;
    if (!src || !dst || !size || srcOffset + size > src->desc.size || dstOffset + size > dst->size) {
        dev.report("copy: %" PRIu64 " bytes do not fit the source arena or the destination region", size);
        return;
    }
    const Use u[] = {{dst, nullptr, Access::Write, kStageCopy}};
    beginPass(u, "copy");
    recordCopy(static_cast<VArena*>(src), srcOffset, arenaOf(dst), dst->offset + dstOffset, size);
}

void VList::copy(Region* src, uint64_t srcOffset, Region* dst, uint64_t dstOffset, uint64_t size) {
    if (closed("copy")) return;
    if (!src || !dst || !size || srcOffset + size > src->size || dstOffset + size > dst->size) {
        dev.report("copy: %" PRIu64 " bytes do not fit the source or the destination region", size);
        return;
    }
    const uint64_t s0 = src->offset + srcOffset, d0 = dst->offset + dstOffset;
    if (src->arena == dst->arena && s0 < d0 + size && d0 < s0 + size) {
        dev.report("copy: the source and destination bytes overlap");
        return;
    }
    const Use u[] = {{src, nullptr, Access::Read, kStageCopy}, {dst, nullptr, Access::Write, kStageCopy}};
    beginPass(u, "copy");
    recordCopy(arenaOf(src), s0, arenaOf(dst), d0, size);
}

void VList::copy(Texture* src, Region* dst, uint64_t dstOffset, uint32_t bytesPerRow) {
    if (closed("copy")) return;
    if (!src || !dst || dstOffset > dst->size) {
        dev.report("copy: no texture or destination");
        return;
    }
    const Use u[] = {{nullptr, src, Access::Read, kStageCopy}, {dst, nullptr, Access::Write, kStageCopy}};
    beginPass(u, "copy texture");
    recordCopy(static_cast<VTexture*>(src), arenaOf(dst), dst->offset + dstOffset, bytesPerRow, dst->size - dstOffset);
}

void VList::fill(Region* r, uint64_t offset, uint64_t size, uint32_t value) {
    if (closed("fill")) return;
    if (!r || !size || offset % 4 || size % 4 || offset + size > r->size) {
        dev.report("fill: %" PRIu64 " bytes at %" PRIu64 " are not whole aligned words inside the region", size, offset);
        return;
    }
    const Use u[] = {{r, nullptr, Access::Write, kStageCopy}};
    beginPass(u, "fill");
    vkCmdFillBuffer(cmd, arenaOf(r)->buffer, r->offset + offset, size, value);
}

void VList::handOff(Texture* t) {
    dev.report("handOff '%s': the hand-off to an encoder is not built in the spike's Vulkan backend",
               t ? t->desc.label : "(null)");
}

void VList::takeBack(Texture* t) {
    dev.report("takeBack '%s': the hand-off to an encoder is not built in the spike's Vulkan backend",
               t ? t->desc.label : "(null)");
}

void VList::end() {
    if (state.load() != Recording) {
        dev.report("end: list '%s' is not recording", label.c_str());
        return;
    }
    if (open != None) dev.report("end: list '%s' has a pass open", label.c_str());
    // GPU writes the host reads (a Readback region) are made visible to it: submission completion makes them
    // available only.
    if (hostStages) {
        barrier({hostStages, hostAccess, detail::kUseHost, detail::kAccHostRead});
        dev.nHostBarriers.fetch_add(1, std::memory_order_relaxed);
    }
    if (const VkResult r = vkEndCommandBuffer(cmd); r != VK_SUCCESS) {
        dev.report("end: vkEndCommandBuffer of '%s' failed (%d)", label.c_str(), int(r));
        return;
    }
    state.store(Ended);
}

// ---------------------------------------------------------------------------------------------------------------------
// The legacy binder (legacy.h): production's bind groups, paid per dispatch
// ---------------------------------------------------------------------------------------------------------------------

namespace {
VkDescriptorType typeOf(legacy::Kind k) {
    switch (k) {
        case legacy::Kind::Uniform: return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        case legacy::Kind::StorageRead:
        case legacy::Kind::StorageWrite: return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        case legacy::Kind::StorageTexture: return VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        case legacy::Kind::SampledTexture: return VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    }
    return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
}
}  // namespace

ComputePipeline* Dev::createComputePipeline(const legacy::PipelineDesc& d) {
    auto* p = new VCompute;
    p->legacy = true;
    p->label = d.label;
    bool ok = true;
    for (const legacy::Group& g : d.groups) {
        std::vector<VkDescriptorSetLayoutBinding> b(g.bindings.size());
        for (uint32_t i = 0; i < b.size(); ++i) {
            b[i].binding = i;
            b[i].descriptorType = typeOf(g.bindings[i]);
            b[i].descriptorCount = 1;
            b[i].stageFlags = VK_SHADER_STAGE_ALL;
        }
        VkDescriptorSetLayoutCreateInfo lci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        lci.bindingCount = uint32_t(b.size());
        lci.pBindings = b.data();
        VkDescriptorSetLayout l = VK_NULL_HANDLE;
        if (vkCreateDescriptorSetLayout(dev, &lci, nullptr, &l) != VK_SUCCESS) {
            ok = false;
            break;
        }
        p->setLayouts.push_back(l);
        p->groups.emplace_back(g.bindings.begin(), g.bindings.end());
    }
    if (ok) {
        VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pli.setLayoutCount = uint32_t(p->setLayouts.size());
        pli.pSetLayouts = p->setLayouts.data();
        ok = vkCreatePipelineLayout(dev, &pli, nullptr, &p->layout) == VK_SUCCESS;
    }
    if (ok) {
        const VkShaderModule m = module(d.code.spirv, d.label);
        if (m) {
            p->pipeline = computePipeline(m, d.code.entry, p->layout, d.label);
            vkDestroyShaderModule(dev, m, nullptr);
        }
        ok = p->pipeline != VK_NULL_HANDLE;
    }
    if (!ok) {
        if (p->layout) vkDestroyPipelineLayout(dev, p->layout, nullptr);
        for (VkDescriptorSetLayout l : p->setLayouts) vkDestroyDescriptorSetLayout(dev, l, nullptr);
        delete p;
        report("legacy pipeline '%s': its layouts or pipeline could not be made", d.label);
        return nullptr;
    }
    std::lock_guard lock(liveMutex);
    computes.insert(p);
    return p;
}

void Dev::dispatch(ComputePass& pass, ComputePipeline* pipe, std::span<const std::span<const legacy::Entry>> groups,
                   uint32_t x, uint32_t y, uint32_t z) {
    auto& cp = static_cast<VComputePass&>(pass);
    VList& l = *cp.list;
    auto* p = static_cast<VCompute*>(pipe);
    if (!p || !p->legacy || groups.size() != p->groups.size()) {
        report("legacy dispatch: not a legacy pipeline, or %zu groups where the pipeline has %zu", groups.size(),
               p ? p->groups.size() : size_t(0));
        return;
    }
    if (!x || !y || !z) return;
    const VkDeviceSize uboAlign = props.limits.minUniformBufferOffsetAlignment;
    const VkDeviceSize ssboAlign = props.limits.minStorageBufferOffsetAlignment;
    std::vector<VkDescriptorSet> sets(groups.size());
    std::vector<VkWriteDescriptorSet> writes;
    std::vector<VkDescriptorBufferInfo> buffers;
    std::vector<VkDescriptorImageInfo> images;
    size_t total = 0;
    for (const auto& g : groups) total += g.size();
    buffers.reserve(total);
    images.reserve(total);
    for (size_t g = 0; g < groups.size(); ++g) {
        if (groups[g].size() != p->groups[g].size()) {
            report("legacy dispatch: group %zu has %zu entries where the pipeline has %zu", g, groups[g].size(),
                   p->groups[g].size());
            return;
        }
        VkDescriptorPool from = VK_NULL_HANDLE;
        sets[g] = l.rec.allocate(p->setLayouts[g], from);
        if (!sets[g]) return;
        l.legacySets.emplace_back(from, sets[g]);
        for (uint32_t b = 0; b < groups[g].size(); ++b) {
            const legacy::Entry& e = groups[g][b];
            const legacy::Kind k = p->groups[g][b];
            VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w.dstSet = sets[g];
            w.dstBinding = b;
            w.descriptorCount = 1;
            w.descriptorType = typeOf(k);
            if (k == legacy::Kind::StorageTexture || k == legacy::Kind::SampledTexture) {
                if (!e.texture) {
                    report("legacy dispatch: group %zu binding %u needs a texture", g, b);
                    return;
                }
                images.push_back({VK_NULL_HANDLE, static_cast<VTexture*>(e.texture)->view, VK_IMAGE_LAYOUT_GENERAL});
                w.pImageInfo = &images.back();
            } else {
                const VkDeviceSize align = k == legacy::Kind::Uniform ? uboAlign : ssboAlign;
                if (!e.arena || e.offset % align || e.offset + e.size > e.arena->desc.size) {
                    report("legacy dispatch: group %zu binding %u needs an arena range at an offset aligned to %" PRIu64,
                           g, b, uint64_t(align));
                    return;
                }
                buffers.push_back({static_cast<VArena*>(e.arena)->buffer, e.offset, e.size ? e.size : VK_WHOLE_SIZE});
                w.pBufferInfo = &buffers.back();
            }
            writes.push_back(w);
        }
    }
    vkUpdateDescriptorSets(dev, uint32_t(writes.size()), writes.data(), 0, nullptr);
    if (l.boundCompute != p->pipeline) {
        vkCmdBindPipeline(l.cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p->pipeline);
        l.boundCompute = p->pipeline;
    }
    vkCmdBindDescriptorSets(l.cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p->layout, 0, uint32_t(sets.size()), sets.data(), 0,
                            nullptr);
    l.tableCompute = false;  // set 0 now holds the group: the table is bound again before the next dispatch
    vkCmdDispatch(l.cmd, x, y, z);
}

}  // namespace palladion::gpu::vk
