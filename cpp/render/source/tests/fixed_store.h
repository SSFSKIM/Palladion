// Test only. One synchronous preflight, then an immutable map. No device
// operations except pins while the loop owns the device.
#pragma once

#include <map>
#include <stdexcept>
#include <tuple>
#include "palladion/render/loop/residency.h"
#include "palladion/render/view3d/mesh.h"
#include "palladion/scene/frame_program.h"

namespace palladion::render::source::test {

class FixedStore final : public loop::ResidentStore {
  struct Entry final : loop::ResidentEntry {
    loop::ResidentKey id;
    loop::ResidentLayout layout;
    std::shared_ptr<gpu::ResidentRange> range;
    const loop::ResidentKey& key() const override { return id; }
    std::uint64_t generation() const override { return 1; }  // never replaced
    std::span<const std::byte> metadata() const override { return layout.metadata; }
    gpu::Pin pin(const graph::RecordContext& ctx) const override { return ctx.pin(range); }
  };

 public:
  explicit FixedStore(gpu::Device& device) : device_(device) {}

  loop::ResidentAnswer request(const loop::ResidentRequest& r) override {
    const auto key = std::tuple(r.key.content, r.key.layout, r.key.version);
    if (auto it = entries_.find(key); it != entries_.end()) return {it->second, {}};
    auto refuse = [&](const std::string& why) { return loop::ResidentAnswer{nullptr, r.label + ": " + why}; };
    if (sealed_) return refuse("not preloaded");
    auto e = std::make_shared<Entry>();
    e->id = r.key;
    e->layout = r.measure();
    e->range = device_.allocate(device_.residentBudget(), e->layout.bytes, r.label);
    if (e->range->state() == gpu::RangeState::Refused) return refuse(e->range->refusal());
    if (auto* dst = e->range->cpu()) {
      r.write({dst, e->layout.bytes});
      if (!e->range->publish()) return refuse("publish failed");
    } else {
      auto copy = device_.stage(e->range);
      if (copy->bytes().size() != e->layout.bytes) return refuse("staging failed: " + copy->refusal());
      r.write(copy->bytes());
      if (!copy->commit()) return refuse("commit failed");
      // Settle this copy before the next allocation so the preflight
      // needs only one staging range, even for a discrete device.
      try {
        auto done = device_.wait(device_.flushUploads());
        if (done.outcome != gpu::Outcome::Completed || !done.incidents.empty()) return refuse("upload failed");
      } catch (const gpu::SubmissionFailed& ex) {
        return refuse(ex.what());
      }
    }
    if (e->range->state() != gpu::RangeState::Published || device_.errorCount()) return refuse("upload not clean");
    entries_.emplace(key, e);
    return {e, {}};
  }

  // Every mesh of a scene.
  void load(const scene::OpenedScene& scene) {
    for (const auto& mesh : scene.meshes())
      view3d::acquire_mesh(*this, mesh, [&](const ir::Hash& id) {
        return scene.evaluator().resource(id).value_or(std::span<const std::uint8_t>{});
      });
  }

  std::uint64_t seal() {
    sealed_ = true;
    const auto done = device_.wait(device_.flushUploads());
    if (done.outcome != gpu::Outcome::Completed || device_.errorCount())
      throw std::runtime_error("resident mesh uploads failed");
    auto& b = device_.residentBudget();
    if (b.used() >= b.limit()) throw std::runtime_error("preloaded meshes exhausted resident budget");
    return b.limit() - b.used();
  }

 private:
  gpu::Device& device_;
  bool sealed_ = false;
  std::map<std::tuple<ir::Hash, std::string, std::uint32_t>, std::shared_ptr<Entry>> entries_;
};

}  // namespace palladion::render::source::test
