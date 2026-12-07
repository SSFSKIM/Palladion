// Palladion S3 spike — derived barriers for the Vulkan backend (rhi-caps workstream, DeviceOptions::sync = Derived).
//
// Every texture and buffer carries a State: the stages and accesses of its last write, the stages that read it
// since, the (stage, access) pairs that write has already been made visible to, and (textures) its layout.
// A pass declares what it touches (attachments, the bind groups it will set, the operands of a copy); the encoder
// turns those Uses into one vkCmdPipelineBarrier2 before the pass, with
//   * an image barrier per layout transition (old layout UNDEFINED when the pass discards the contents),
//   * one VkMemoryBarrier2 per distinct (source stages, destination stages) pair for the remaining hazards:
//     read-after-write (unless already visible to that stage and access), write-after-write, write-after-read
//     (an execution dependency), and nothing at all when the pass depends on nothing pending.
// The first round's alternative, a full memory barrier at every pass boundary plus rest-layout round trips, stays
// the default (DeviceOptions::sync = Full).
#pragma once
#include <vulkan/vulkan.h>

#include <cstdio>
#include <vector>

namespace rhi::vksync {

constexpr VkAccessFlags2 kWriteAccess = VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT |
                                        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_HOST_WRITE_BIT |
                                        VK_ACCESS_2_MEMORY_WRITE_BIT;

struct State {
    VkPipelineStageFlags2 writeStages = 0;   // stages of the last write (or of the barrier that did the last layout transition)
    VkAccessFlags2 writeAccess = 0;          // write accesses of the last write
    VkPipelineStageFlags2 readStages = 0;    // stages that read since the last write
    struct Vis { VkPipelineStageFlags2 stages; VkAccessFlags2 access; };
    Vis visible[6];                          // where the last write is already visible
    uint32_t nVisible = 0;
    bool covers(VkPipelineStageFlags2 s, VkAccessFlags2 a) const {
        for (uint32_t i = 0; i < nVisible; ++i)
            if ((visible[i].stages & s) == s && (visible[i].access & a) == a) return true;
        return false;
    }
    void addVisible(VkPipelineStageFlags2 s, VkAccessFlags2 a) {
        if (nVisible < 6) visible[nVisible++] = {s, a};
        else visible[5] = {s, a};
    }
};

struct Use {
    State* st = nullptr;
    VkImage image = VK_NULL_HANDLE;          // textures
    VkImageAspectFlags aspect = 0;
    VkImageLayout* layout = nullptr;         // the texture's current layout (updated)
    VkImageLayout want = VK_IMAGE_LAYOUT_UNDEFINED;
    VkPipelineStageFlags2 stages = 0;
    VkAccessFlags2 access = 0;               // every access of the use, reads and writes
    bool write = false;
    bool discard = false;                    // previous contents not needed (only meaningful with a layout transition)
};

struct Counters { uint64_t calls = 0, memoryBarriers = 0, imageBarriers = 0, passes = 0, passesWithoutBarrier = 0; };

class Batch {
public:
    void add(const Use& u) {
        for (Use& x : uses_) {
            if (x.st != u.st) continue;
            if (x.layout && x.want != u.want) fprintf(stderr, "[vulkan][sync] one texture used in two layouts in one pass\n");
            x.stages |= u.stages;
            x.access |= u.access;
            x.write |= u.write;
            x.discard &= u.discard;
            return;
        }
        uses_.push_back(u);
    }

    // Advances the states without recording anything (negative control).
    void emitDry(Counters& c) { emitImpl(VK_NULL_HANDLE, c); }
    // Records the pass's barriers into cmd and advances every State past this pass. Returns false if none were needed.
    // srcStages/srcAccess: what the recording queue supports (all by default); see VkEncoderImpl::emitBatch.
    bool emit(VkCommandBuffer cmd, Counters& c, VkPipelineStageFlags2 srcStages = ~VkPipelineStageFlags2(0), VkAccessFlags2 srcAccess = ~VkAccessFlags2(0)) {
        srcStages_ = srcStages;
        srcAccess_ = srcAccess;
        return emitImpl(cmd, c);
    }

private:
    bool emitImpl(VkCommandBuffer cmd, Counters& c) {
        std::vector<VkImageMemoryBarrier2> images;
        std::vector<VkMemoryBarrier2> memory;
        auto filter = [&](VkPipelineStageFlags2& s, VkAccessFlags2& sa) {
            if (s & ~srcStages_) s = (s & srcStages_) | VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            sa &= srcAccess_;
        };
        auto dep = [&](VkPipelineStageFlags2 s, VkAccessFlags2 sa, VkPipelineStageFlags2 d, VkAccessFlags2 da) {
            filter(s, sa);
            for (auto& m : memory)
                if (m.srcStageMask == s && m.dstStageMask == d) { m.srcAccessMask |= sa; m.dstAccessMask |= da; return; }
            VkMemoryBarrier2 m{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            m.srcStageMask = s; m.srcAccessMask = sa; m.dstStageMask = d; m.dstAccessMask = da;
            memory.push_back(m);
        };
        for (Use& u : uses_) {
            State& st = *u.st;
            if (u.layout && *u.layout != u.want) {
                VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
                b.srcStageMask = (st.writeStages | st.readStages) ? (st.writeStages | st.readStages) : VK_PIPELINE_STAGE_2_NONE;
                b.srcAccessMask = st.writeAccess;
                if (b.srcStageMask != VK_PIPELINE_STAGE_2_NONE) filter(b.srcStageMask, b.srcAccessMask);
                b.dstStageMask = u.stages;
                b.dstAccessMask = u.access;
                b.oldLayout = u.discard ? VK_IMAGE_LAYOUT_UNDEFINED : *u.layout;
                b.newLayout = u.want;
                b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                b.image = u.image;
                b.subresourceRange = {u.aspect, 0, 1, 0, 1};
                images.push_back(b);
                *u.layout = u.want;
                st.writeStages = u.stages;
                st.nVisible = 0;
                if (u.write) {
                    st.writeAccess = u.access & kWriteAccess;
                    st.readStages = 0;
                } else {   // later users chain on this barrier's destination stages; the transition is visible here
                    st.writeAccess = 0;
                    st.readStages = u.stages;
                    st.addVisible(u.stages, u.access);
                }
            } else if (u.write) {
                VkPipelineStageFlags2 src = st.writeStages | st.readStages;
                if (src) dep(src, st.writeAccess, u.stages, u.access);
                st.writeStages = u.stages;
                st.writeAccess = u.access & kWriteAccess;
                st.readStages = 0;
                st.nVisible = 0;
            } else {
                if (st.writeStages && !st.covers(u.stages, u.access)) {
                    dep(st.writeStages, st.writeAccess, u.stages, u.access);
                    st.addVisible(u.stages, u.access);
                }
                st.readStages |= u.stages;
            }
        }
        uses_.clear();
        c.passes++;
        if (images.empty() && memory.empty()) { c.passesWithoutBarrier++; return false; }
        if (!cmd) return true;
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.memoryBarrierCount = uint32_t(memory.size());
        di.pMemoryBarriers = memory.data();
        di.imageMemoryBarrierCount = uint32_t(images.size());
        di.pImageMemoryBarriers = images.data();
        vkCmdPipelineBarrier2(cmd, &di);
        c.calls++;
        c.memoryBarriers += memory.size();
        c.imageBarriers += images.size();
        return true;
    }

    std::vector<Use> uses_;
    VkPipelineStageFlags2 srcStages_ = ~VkPipelineStageFlags2(0);
    VkAccessFlags2 srcAccess_ = ~VkAccessFlags2(0);
};

inline void memoryBarrier(VkCommandBuffer cmd, VkPipelineStageFlags2 s, VkAccessFlags2 sa, VkPipelineStageFlags2 d, VkAccessFlags2 da) {
    VkMemoryBarrier2 m{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    m.srcStageMask = s; m.srcAccessMask = sa; m.dstStageMask = d; m.dstAccessMask = da;
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.memoryBarrierCount = 1;
    di.pMemoryBarriers = &m;
    vkCmdPipelineBarrier2(cmd, &di);
}

} // namespace rhi::vksync
