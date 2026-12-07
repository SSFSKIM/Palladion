// battery.resolve's Vulkan native variant: the resolve dispatched with vkCmdDispatch through the native seam, from the
// shared module's SPIR-V and the RHI's own descriptor set.
#include "variants.h"

#include "palladion/rhi/vulkan/native.h"

namespace battery {
namespace {

class NativeComputeResolve final : public ResolveVariant {
public:
    NativeComputeResolve(Device& d, const ResolveScene& s) : dev_(d), scene_(s) {
        VkDevice vd = vulkan::device(d);
        const VkDescriptorSetLayout sets[] = {vulkan::descriptorSetLayout(s.sceneLayout),
                                              vulkan::descriptorSetLayout(s.resolveLayout)};
        VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        li.setLayoutCount = 2;
        li.pSetLayouts = sets;
        if (vkCreatePipelineLayout(vd, &li, nullptr, &layout_) != VK_SUCCESS) {
            vulkan::reportError(d, "battery.resolve native_cs: pipeline layout");
            return;
        }
        VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        ci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        ci.stage.module = vulkan::shaderModule(s.module);
        ci.stage.pName = "csResolve";
        ci.layout = layout_;
        if (vkCreateComputePipelines(vd, vulkan::pipelineCache(d), 1, &ci, nullptr, &pipeline_) != VK_SUCCESS)
            vulkan::reportError(d, "battery.resolve native_cs: compute pipeline");
    }
    ~NativeComputeResolve() override {
        vulkan::releaseLater(dev_, [vd = vulkan::device(dev_), p = pipeline_, l = layout_] {
            vkDestroyPipeline(vd, p, nullptr);
            vkDestroyPipelineLayout(vd, l, nullptr);
        });
    }
    bool ok() const { return pipeline_ != VK_NULL_HANDLE; }

    void record(CommandEncoder* enc, BindGroup* sceneGroup, Buffer*) override {
        renderSceneToSamples(enc, scene_, sceneGroup);
        // The resolve through the native seam: it reads the samples and writes the result from compute.
        const NativeUse uses[] = {{scene_.ms, nullptr, Access::Read, kNativeCompute},
                                  {scene_.out, nullptr, Access::Write, kNativeCompute}};
        NativePass* np = enc->beginNativePass({uses, "resolve native_cs"});
        if (!np) return;
        VkCommandBuffer cmd = vulkan::commandBuffer(np);
        const VkDescriptorSet set = vulkan::descriptorSet(scene_.resolveGroup);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 1, 1, &set, 0, nullptr);
        vkCmdDispatch(cmd, kResolveSize / 8, kResolveSize / 8, 1);
        np->end();
    }

private:
    Device& dev_;
    ResolveScene scene_;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
};

}  // namespace

bool nativeCopyWithin(Device& d, CommandEncoder* enc, Buffer* b, uint64_t src, uint64_t dst, uint64_t size) {
#ifdef __APPLE__
    if (d.caps().backend == Backend::Metal) return nativeCopyWithinMetal(enc, b, src, dst, size);
#endif
    if (d.caps().backend != Backend::Vulkan) return false;
    const NativeUse uses[] = {{nullptr, b, Access::Write, kNativeCopy}};
    NativePass* np = enc->beginNativePass({uses, "native copy within a buffer"});
    if (!np) return false;
    const VkBufferCopy region{src, dst, size};
    vkCmdCopyBuffer(vulkan::commandBuffer(np), vulkan::buffer(b), vulkan::buffer(b), 1, &region);
    np->end();
    return true;
}

std::unique_ptr<ResolveVariant> makeNativeComputeResolve(Device& d, const ResolveScene& s) {
    if (d.caps().backend != Backend::Vulkan) return nullptr;
    auto v = std::make_unique<NativeComputeResolve>(d, s);
    if (!v->ok()) return nullptr;
    return v;
}

}  // namespace battery
