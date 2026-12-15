// The identity harness's oracle side (D13a): today's path, on cpp/rhi, on the same physical device as the node.
// to_snapshot(d) -> overlay_lists -> StripBuilder at today's width -> GpuResolve, its Y5 for every step and its entity
// buffer for step 0 read back. Only the harness links this (and so cpp/rhi).
#pragma once
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "palladion/render/overlay2d/adapter.h"
#include "palladion/render/tier0/gpu_resolve.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/thread_pool.h"
#include "palladion/rhi/rhi.h"
#include "palladion/scene/bridge.h"

namespace palladion::render::overlay2d::test {

/// A frame's overlay as both sides are compared: `steps` logical steps of width x height 16-byte records (four words
/// a pixel), and the opening step's ids. An absent element (the new side) and an empty overlay (today's: no buffers)
/// are zero records, and a side with one step is broadcast.
struct Planes {
  std::uint32_t steps = 0, width = 0, height = 0;
  std::vector<std::uint32_t> y5;   // steps * width * height * 4
  std::vector<std::uint32_t> ids;  // width * height
};

class Oracle {
 public:
  /// The cpp/rhi device of `executor` ("metal", "kosmickrisp", "vulkan", "lavapipe"), validated when `validation`; null
  /// with `why`.
  static std::unique_ptr<Oracle> open(const std::string& executor, bool validation, std::string& why) {
    rhi::DeviceOptions o;
    o.validation = validation;
    o.onError = [](const char* m) { std::fprintf(stderr, "oracle backend error: %s\n", m); };
    if (executor == "lavapipe") o.adapter = "llvmpipe";
    const rhi::Backend b = executor == "metal" ? rhi::Backend::Metal : rhi::Backend::Vulkan;
    auto dev = rhi::createDevice(b, o);
    if (!dev) {
      why = std::string("no cpp/rhi ") + rhi::backendName(b) + " device";
      return nullptr;
    }
    auto out = std::unique_ptr<Oracle>(new Oracle);
    out->dev_ = std::move(dev);
    out->resolve_ = std::make_unique<tier0::GpuResolve>(*out->dev_);
    return out;
  }
  std::uint32_t errors() const { return dev_->errorCount(); }
  /// The cpp/rhi device, for a caller that renders today's whole frame on it (FrameRenderer, the frame-level harness).
  rhi::Device& device() { return *dev_; }

  Planes run(const scene::FrameDescription& d, std::uint32_t steps, std::uint32_t width, std::uint32_t height,
             const Resources& resources, tier0::Mode mode) {
    Planes p;
    p.steps = steps;
    p.width = width;
    p.height = height;
    const std::uint64_t plane = std::uint64_t(width) * height;
    p.y5.assign(plane * 4 * steps, 0);
    p.ids.assign(plane, 0);
    if (d.overlay.empty()) return p;
    const std::vector<std::uint8_t> bytes = scene::to_snapshot(d);
    const auto& snap = *flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data());
    tier0::OverlayLists lists;
    tier0::overlay_lists(snap, int(width), int(height),
                         [&](const schema::Hash256& h) -> std::span<const std::uint8_t> {
                           ir::Hash k;
                           std::memcpy(k.bytes.data(), h.bytes()->data(), 32);
                           return resources(k);
                         },
                         tier0::kFlattenTolerance, lists);
    std::vector<tier0::StripBuffer> strips(lists.steps.size());
    std::vector<const tier0::StripBuffer*> ptrs;
    tier0::Config cfg;
    cfg.mode = mode;
    for (std::size_t k = 0; k < strips.size(); ++k) {
      builder_.build(lists.steps[k], cfg, strips[k]);
      ptrs.push_back(&strips[k]);
    }
    rhi::CommandEncoder* enc = dev_->beginCommands();
    const tier0::GpuOutput out = resolve_->record(*enc, 0, ptrs, true);
    if (out.steps == 0) {
      dev_->wait(dev_->submit(enc));
      return p;  // no step draws: zero records and zero ids
    }
    const std::uint64_t ob = std::uint64_t(out.steps) * plane * 16, eb = plane * 4;
    rhi::Buffer* ro = dev_->createBuffer({ob, rhi::kBufReadback | rhi::kBufCopyDst, "oracle.overlay"});
    rhi::Buffer* re = dev_->createBuffer({eb, rhi::kBufReadback | rhi::kBufCopyDst, "oracle.entity"});
    enc->copyBufferToBuffer(out.overlay, 0, ro, 0, ob);
    enc->copyBufferToBuffer(out.entity, 0, re, 0, eb);
    dev_->wait(dev_->submit(enc));
    const auto* y5 = static_cast<const std::uint32_t*>(dev_->mapRead(ro));
    for (std::uint32_t k = 0; k < steps; ++k)
      std::memcpy(p.y5.data() + plane * 4 * k, y5 + plane * 4 * (out.steps == 1 ? 0 : k), plane * 16);
    std::memcpy(p.ids.data(), dev_->mapRead(re), eb);
    dev_->destroy(ro);
    dev_->destroy(re);
    return p;
  }

 private:
  Oracle() : pool_(4), builder_(pool_) {}
  std::unique_ptr<rhi::Device> dev_;
  std::unique_ptr<tier0::GpuResolve> resolve_;
  tier0::ThreadPool pool_;
  tier0::StripBuilder builder_;
};

}  // namespace palladion::render::overlay2d::test
