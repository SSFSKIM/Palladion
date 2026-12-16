#include <gtest/gtest.h>
#include "history_run.h"

namespace palladion::render::view3d::history {

// Trace supplies only the input handles and the two reports. The native
// control supplies real completed composite textures and checks every pixel.
TEST(PackedHistory, RejectedBatchIsUnreadableAndRetryGivesOneImmutableProduct) {
  using enum gpu::Access;
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    auto trace = gpu::trace::TraceDevice::create(cls);
    auto& d = trace->device();
    std::vector<Product> pictures;
    for (U i = 0; i < frames; ++i) {
      const gpu::TextureDesc desc{gpu::Format::RGBA32Float, width, height, 1, 1, 1,
                                  gpu::kTexSampled | gpu::kTexCopyDst};
      auto p = d.product(d.derivedBudget(), {{gpu::SlotKind::Texture, 0, desc, "linear"}}, "input");
      gpu::PassGraph g;
      constexpr U bytes = width * height * 16;
      g.slots = {{.memory = gpu::Memory::Stream, .key = 1, .bytes = bytes, .texture = {}},
                 {.own = gpu::Ownership::SharedDerived, .kind = gpu::SlotKind::Texture, .produced = true, .texture = desc}};
      g.passes = {{gpu::PassKind::Copy, 0, 2}};
      g.uses = {{0, Read, gpu::kStageCopy}, {1, Write, gpu::kStageCopy}};
      g.lists = {{0, 1}};
      g.segments = {{0, 1}};
      gpu::Bindings bindings;
      bindings.slots.resize(2);
      bindings.slots[1].product = p;
      auto a = d.admit(d.frameBudget(), d.need(g));
      ASSERT_TRUE(a.frame);
      auto src = a.frame->stream(1, bytes);
      ASSERT_GE(src.size(), bytes);
      std::memset(src.data(), 0, bytes);
      auto rec = d.record(a.frame, g, bindings);
      ASSERT_TRUE(rec->list(0)) << rec->refusal();
      ASSERT_TRUE(rec->list(0)->copy(0, 0, 0, bytes, 0, width * 16)) << rec->refusal();
      ASSERT_TRUE(rec->list(0)->end());
      gpu::SegmentRef ref{rec, 0};
      auto serial = d.submit({&ref, 1});
      ASSERT_NE(serial, 0u) << rec->refusal();
      trace->completeAll();
      ASSERT_EQ(d.wait(serial).outcome, gpu::Outcome::Completed);
      a.frame->release();
      ASSERT_EQ(p->state(), gpu::ProductState::Complete);
      pictures.push_back(std::move(p));
    }
    Product failed, saved;
    ASSERT_NO_FATAL_FAILURE(encode(d, trace.get(), pictures, 16, failed));
    ASSERT_EQ(failed->state(), gpu::ProductState::Failed);
    ASSERT_NO_FATAL_FAILURE(encode(d, trace.get(), pictures, budget, saved));
    ASSERT_EQ(saved->state(), gpu::ProductState::Complete);
    std::vector<std::weak_ptr<gpu::Product>> inputs(pictures.begin(), pictures.end());
    pictures.clear();
    for (auto& p : inputs) ASSERT_TRUE(p.expired());
    ASSERT_NO_FATAL_FAILURE(decode(d, trace.get(), saved, {}));
    ASSERT_EQ(d.errorCount(), 0u);
    ASSERT_EQ(trace->lifetimeViolations(), 0u);
  }
}

}  // namespace palladion::render::view3d::history
