#include "mutant_program.h"

#include <algorithm>
#include <map>

namespace battery::mutants {
namespace {

using palladion::rhi::vulkan::TraceEvent;

// A Vulkan stage mask in the model's bits; false when it has a bit the model has no rule for.
bool stagesOf(VkPipelineStageFlags2 v, uint32_t& out) {
    static const std::pair<VkPipelineStageFlags2, uint32_t> map[] = {
        {VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT, sc::vk::VertexInput},
        {VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT, sc::vk::VertexShader},
        {VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, sc::vk::FragmentShader},
        {VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT, sc::vk::EarlyFragmentTests},
        {VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT, sc::vk::LateFragmentTests},
        {VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, sc::vk::ColorAttachmentOutput},
        {VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, sc::vk::ComputeShader},
        {VK_PIPELINE_STAGE_2_COPY_BIT, sc::vk::Copy},
        {VK_PIPELINE_STAGE_2_CLEAR_BIT, sc::vk::Clear},
        {VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, sc::vk::AllCommands},
    };
    out = 0;
    for (auto [bit, m] : map)
        if (v & bit) out |= m, v &= ~bit;
    return v == 0;
}
bool accessOf(VkAccessFlags2 v, uint32_t& out) {
    static const std::pair<VkAccessFlags2, uint32_t> map[] = {
        {VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT, sc::vk::VertexAttributeRead},
        {VK_ACCESS_2_INDEX_READ_BIT, sc::vk::IndexRead},
        {VK_ACCESS_2_UNIFORM_READ_BIT, sc::vk::UniformRead},
        {VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, sc::vk::ShaderSampledRead},
        {VK_ACCESS_2_SHADER_STORAGE_READ_BIT, sc::vk::ShaderStorageRead},
        {VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, sc::vk::ShaderStorageWrite},
        {VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT, sc::vk::ColorAttachmentRead},
        {VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, sc::vk::ColorAttachmentWrite},
        {VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT, sc::vk::DepthStencilRead},
        {VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, sc::vk::DepthStencilWrite},
        {VK_ACCESS_2_TRANSFER_READ_BIT, sc::vk::TransferRead},
        {VK_ACCESS_2_TRANSFER_WRITE_BIT, sc::vk::TransferWrite},
        {VK_ACCESS_2_MEMORY_READ_BIT, sc::vk::MemoryRead},
        {VK_ACCESS_2_MEMORY_WRITE_BIT, sc::vk::MemoryWrite},
    };
    out = 0;
    for (auto [bit, m] : map)
        if (v & bit) out |= m, v &= ~bit;
    return v == 0;
}

}  // namespace

Built build(const std::vector<Record>& records, bool issued) {
    Built b;
    b.program.api = sc::Api::Vulkan;
    std::map<std::pair<uint64_t, uint32_t>, int> ids;
    auto id = [&](uint64_t h, uint32_t part = 0) {
        auto [it, added] = ids.emplace(std::pair{h, part}, int(b.handles.size()));
        if (added) b.handles.push_back({h, part});
        return it->second;
    };
    std::map<VkCommandBuffer, std::vector<sc::Command>> pending;  // per command buffer, until its batch is submitted
    std::map<palladion::rhi::SubmitSerial, int> eventOf;                           // a batch's serial -> its event
    std::array<palladion::rhi::SubmitSerial, 2> read{};            // the host's reads of each timeline so far
    VkCommandBuffer passCmd = VK_NULL_HANDLE;                     // the pass whose touches come next
    uint64_t lastCommand = 0;
    int passes = 0;
    auto fail = [&](const std::string& why) {
        if (b.error.empty()) b.error = why;
    };
    auto add = [&](VkCommandBuffer cmd, const std::vector<Touch>& touches) {
        const int pass = ++passes;
        for (const Touch& t : touches) {
            if (!t.ran && !issued) continue;
            sc::Command c;
            c.kind = sc::Command::Access;
            c.op = {t.resource ? id(t.resource, t.part) : -1, t.stage, t.resource ? t.access : 0u,
                    t.resource && t.write, pass};
            pending[cmd].push_back(c);
        }
    };
    for (const Record& r : records) {
        if (r.unit) {
            if (!passCmd) fail("touches with no pass begun");
            add(passCmd, r.touches);
            passCmd = VK_NULL_HANDLE;
            continue;
        }
        const TraceEvent& e = r.event;
        switch (e.kind) {
            case TraceEvent::Barrier: {
                if (e.dstStages == VK_PIPELINE_STAGE_2_HOST_BIT) break;  // towards the host: not the model's
                sc::Command c;
                c.kind = sc::Command::Sync;
                c.barrier.kind = sc::Barrier::Pipeline;
                if (!stagesOf(e.srcStages, c.barrier.srcStages) || !stagesOf(e.dstStages, c.barrier.dstStages) ||
                    !accessOf(e.srcAccess, c.barrier.srcAccess) || !accessOf(e.dstAccess, c.barrier.dstAccess))
                    fail("a barrier mask with a bit the model has no rule for");
                if (e.image) c.barrier.image = id(uint64_t(e.image)), c.barrier.discard = e.discard;
                c.barrier.sameCommand = e.command == lastCommand;
                lastCommand = e.command;
                pending[e.cmd].push_back(c);
                break;
            }
            case TraceEvent::Boundary:
                if (passCmd) fail("a pass begun with no touches for the one before it");
                lastCommand = 0;
                if (e.upload) {  // the staging copy writes its destination
                    Touch t;
                    t.resource = e.buffer ? uint64_t(e.buffer) : uint64_t(e.image);
                    t.stage = sc::vk::Copy, t.access = sc::vk::TransferWrite, t.write = true;
                    add(e.cmd, {t});
                } else {
                    passCmd = e.cmd;
                }
                break;
            case TraceEvent::Submit: {
                if (passCmd) fail("a batch submitted before its last pass's touches");
                sc::Event ev;
                ev.submission.queue = int(e.queue);
                for (VkCommandBuffer cmd : e.cmds) {
                    auto& cs = pending[cmd];
                    ev.submission.commands.insert(ev.submission.commands.end(), cs.begin(), cs.end());
                    pending.erase(cmd);
                }
                for (const TraceEvent::Wait& w : e.waits) {
                    if (!w.stages) continue;  // dropped by the mutant
                    auto it = eventOf.find(w.value);
                    if (it == eventOf.end()) {
                        fail("a wait for a batch not in the trace");
                        continue;
                    }
                    uint32_t stages = 0;
                    if (!stagesOf(w.stages, stages)) fail("a wait's stage mask with a bit the model has no rule for");
                    ev.submission.waits.push_back({it->second, stages});
                }
                eventOf[e.serial] = int(b.program.events.size());
                b.program.events.push_back(std::move(ev));
                b.serials.push_back(e.serial), b.hostRead.push_back(read);
                lastCommand = 0;
                break;
            }
            case TraceEvent::Observe: {
                auto it = eventOf.upper_bound(e.serial);
                if (it == eventOf.begin()) break;  // nothing traced has completed
                sc::Event ev;
                ev.kind = sc::Event::Observe;
                ev.observe.through = std::prev(it)->second;
                b.program.events.push_back(ev);
                b.serials.push_back(0), b.hostRead.push_back(read);
                break;
            }
            case TraceEvent::Query:
                if (e.queue < read.size()) read[e.queue] = std::max(read[e.queue], e.serial);
                break;
        }
    }
    for (auto& [cmd, cs] : pending)
        if (!cs.empty()) fail("commands recorded and never submitted");
    return b;
}

}  // namespace battery::mutants
