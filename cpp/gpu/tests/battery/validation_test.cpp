// Validation is shown to be on (the plan's M2; the positive control the zero-error rule carries), on Vulkan: with the
// in-graph dependencies dropped, a fill followed by a copy is reported; a Native pass that binds one storage buffer
// through a classic descriptor set is reported by synchronisation validation's shader-access heuristic at record time
// (the fill before it in its list) and at submit time (the fill in an earlier list). Without these the zero-error rule
// proves nothing, so the job fails when they do not report. Metal's debug layer has no hazard tracking to show (Metal
// 4 tracks none); its validation is shown by the cases its layer would stop on.
#include "battery.h"

#include "classic_spirv.h"

#include <vulkan/vulkan.h>

#include <cstdlib>

namespace palladion::gpu::battery {
namespace {

bool mutationsAllowed() {
    const char* v = std::getenv("PALLADION_GPU_MUTATIONS");
    return v && std::string(v) == "1";
}

// Errors counted on the device by running `g` (each pass recorded by `record`), whatever its outcome.
uint64_t errorsOf(Device& d, const PassGraph& g, const RecordFn& record) {
    auto f = testkit::admit(d, g);
    if (!f) return 0;
    auto r = d.record(f, g);
    Serial last = 0;
    for (uint32_t s = 0; s < g.segments.size(); ++s) {
        for (uint32_t l = g.segments[s].firstList; l < g.segments[s].firstList + g.segments[s].listCount; ++l) {
            List* list = r->list(l);
            for (uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount; ++p)
                EXPECT_TRUE(record(*list, p, *f));
            EXPECT_TRUE(list->end());
        }
        const SegmentRef ref{r, s};
        last = d.submit({&ref, 1});
    }
    if (last) {
        try {
            d.wait(last);
        } catch (const SubmissionFailed& e) {
            std::printf("[gpu-battery] %s: the control's submission %s: %s\n", testkit::executor().c_str(),
                        outcomeName(e.outcome), e.what());
        }
    }
    d.wait(d.mark());
    f->release();
    return d.errorCount();
}

TEST(Validation, AFillThenACopyWithoutTheirDependencyIsReported) {
    if (testkit::options().backend != Backend::Vulkan) GTEST_SKIP() << "Khronos validation is Vulkan's";
    if (!mutationsAllowed()) GTEST_SKIP() << "the control needs a mutated device (run_battery.sh)";
    DeviceOptions o = testkit::options();
    o.mutation = Mutation::InList;
    PLD_GPU_OPEN(d, o);
    Builder b;
    const uint32_t F = b.scratch(4096), RB = b.readback(4096);
    b.fill(F);
    b.copy(F, RB);
    const uint64_t errors = errorsOf(*d, b.build(), [](List& l, uint32_t p, Frame&) {
        return p == 0 ? l.fill(p, 0, 4096, 1) : l.copy(p, 0, 0, 4096);
    });
    EXPECT_GT(errors, 0u) << "synchronisation validation did not report a fill and a copy with no dependency between";
}

// The Native pass's own objects: a descriptor set layout of one storage buffer, its set, a pipeline from the classic
// kernel.
struct Classic {
    VkDevice dev = VK_NULL_HANDLE;
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
    VkPipeline pipe = VK_NULL_HANDLE;
    explicit Classic(VkDevice d) : dev(d) {
        VkDescriptorSetLayoutBinding bd{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo lci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        lci.bindingCount = 1;
        lci.pBindings = &bd;
        vkCreateDescriptorSetLayout(dev, &lci, nullptr, &setLayout);
        VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pli.setLayoutCount = 1;
        pli.pSetLayouts = &setLayout;
        vkCreatePipelineLayout(dev, &pli, nullptr, &layout);
        VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1};
        VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dpi.maxSets = 1;
        dpi.poolSizeCount = 1;
        dpi.pPoolSizes = &ps;
        vkCreateDescriptorPool(dev, &dpi, nullptr, &pool);
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = pool;
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = &setLayout;
        vkAllocateDescriptorSets(dev, &ai, &set);
        VkShaderModuleCreateInfo si{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        si.codeSize = sizeof kClassicSpirv;
        si.pCode = kClassicSpirv;
        VkShaderModule sm = VK_NULL_HANDLE;
        vkCreateShaderModule(dev, &si, nullptr, &sm);
        VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        ci.stage.module = sm;
        ci.stage.pName = "main";
        ci.layout = layout;
        vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &ci, nullptr, &pipe);
        vkDestroyShaderModule(dev, sm, nullptr);
    }
    ~Classic() {
        vkDestroyPipeline(dev, pipe, nullptr);
        vkDestroyDescriptorPool(dev, pool, nullptr);
        vkDestroyPipelineLayout(dev, layout, nullptr);
        vkDestroyDescriptorSetLayout(dev, setLayout, nullptr);
    }
    void record(VkCommandBuffer cb, const Location& where, uint64_t bytes) {
        VkDescriptorBufferInfo bi{reinterpret_cast<VkBuffer>(where.buffer), where.offset, bytes};
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstSet = set;
        w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        w.pBufferInfo = &bi;
        vkUpdateDescriptorSets(dev, 1, &w, 0, nullptr);
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
        vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, nullptr);
        vkCmdDispatch(cb, uint32_t(bytes / 4 / 64), 1, 1);
    }
};

// A fill, then a Native pass that reads and writes the filled slot through the classic set: in one list (Mutation
// InList: reported when the dispatch is recorded) or in a second list of the segment (EarlierList: at submit).
void classicControl(Mutation m) {
    if (testkit::options().backend != Backend::Vulkan) GTEST_SKIP() << "Khronos validation is Vulkan's";
    if (!mutationsAllowed()) GTEST_SKIP() << "the control needs a mutated device (run_battery.sh)";
    DeviceOptions o = testkit::options();
    o.mutation = m;
    PLD_GPU_OPEN(d, o);
    const testkit::VulkanObjects* vk = testkit::vulkanObjects(*d);
    ASSERT_TRUE(vk);
    Classic classic(static_cast<VkDevice>(vk->device));
    ASSERT_TRUE(classic.pipe);
    constexpr uint64_t bytes = 4096;
    Builder b;
    const uint32_t F = b.scratch(bytes);
    b.fill(F);
    b.pass(PassKind::Native, {{F, RW, kStageCompute}});
    if (m == Mutation::EarlierList) b.lists({1});
    const uint64_t before = d->errorCount();
    const uint64_t errors = errorsOf(*d, b.build(), [&](List& l, uint32_t p, Frame&) {
        if (p == 0) return l.fill(p, 0, bytes, 1);
        PassEncoder* e = l.native(p, NativeSafety::MutationSafe);  // classic.slang keeps the hang rule
        if (!e || !e->native()) return false;
        classic.record(static_cast<VkCommandBuffer>(e->native()), e->location(0), bytes);
        e->end();
        return true;
    });
    EXPECT_GT(errors - before, 0u) << "the shader-access heuristic did not report a descriptor access after a fill with no "
                                      "dependency (" << mutationName(m) << ")";
}

TEST(Validation, AClassicDescriptorAccessIsReportedAtRecord) { classicControl(Mutation::InList); }
TEST(Validation, AClassicDescriptorAccessIsReportedAtSubmit) { classicControl(Mutation::EarlierList); }

}  // namespace
}  // namespace palladion::gpu::battery
