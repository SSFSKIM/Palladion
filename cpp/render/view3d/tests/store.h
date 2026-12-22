// Single-client recording fixture. Real ranges and pins; no loop scheduler,
// cross-job publication, eviction policy or claim about concurrent use.
#pragma once
#include <map>
#include <tuple>
#include "palladion/render/loop/residency.h"

namespace palladion::render::view3d {

class TestStore final : public loop::ResidentStore {
  struct Entry final : loop::ResidentEntry {
    loop::ResidentKey id;
    std::uint64_t serial;
    loop::ResidentLayout layout;
    std::shared_ptr<gpu::ResidentRange> range;
    const loop::ResidentKey& key() const override { return id; }
    std::uint64_t generation() const override { return serial; }
    std::span<const std::byte> metadata() const override { return layout.metadata; }
    gpu::Pin pin(const graph::RecordContext& c) const override { return c.pin(range); }
  };

 public:
  explicit TestStore(gpu::Device& d) : device_(d) {}
  loop::ResidentAnswer request(const loop::ResidentRequest& req) override {
    const auto key = std::tuple(req.key.content, req.key.layout, req.key.version);
    if (auto it = entries_.find(key); it != entries_.end()) return {it->second, {}};
    auto e = std::make_shared<Entry>();
    e->id = req.key;
    e->serial = ++generation_;
    e->layout = req.measure();
    e->range = device_.allocate(device_.residentBudget(), e->layout.bytes, req.label, {}, gpu::ResidentUsage::Index);
    if (e->range->state() == gpu::RangeState::Refused) return {{}, req.label + ": " + e->range->refusal()};
    if (auto* dst = e->range->cpu()) {
      req.write({dst, e->layout.bytes});
      if (!e->range->publish()) return {{}, req.label + ": publish failed"};
    } else {
      auto staging = device_.stage(e->range);
      if (staging->bytes().size() != e->layout.bytes) return {{}, req.label + ": staging failed"};
      req.write(staging->bytes());
      if (!staging->commit()) return {{}, req.label + ": commit failed"};
    }
    entries_.emplace(key, e);
    return {e, {}};
  }
  static const auto& range(const loop::ResidentEntry& entry) { return dynamic_cast<const Entry&>(entry).range; }
  void clear() { entries_.clear(); }
  void trim_unused() { std::erase_if(entries_, [](const auto& p) { return p.second.use_count() == 1; }); }

 private:
  gpu::Device& device_;
  std::uint64_t generation_ = 0;
  std::map<std::tuple<ir::Hash, std::string, std::uint32_t>, std::shared_ptr<Entry>> entries_;
};

}  // namespace palladion::render::view3d
