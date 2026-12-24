// Single-client recording fixture. Real ranges and pins, loaded at the request; no loop scheduler, eviction policy or claim
// about concurrent use.
#pragma once
#include <algorithm>
#include <iterator>
#include <map>
#include <stdexcept>
#include <unordered_map>

#include "palladion/render/loop/residency.h"

namespace palladion::render::view3d {

class TestStore final : public loop::ResidentStore {
  struct Entry {
    loop::ResidentKey key;
    loop::ResidentLayout layout;
    std::shared_ptr<gpu::ResidentRange> range;
  };
  struct Set final : loop::ResidentSet {
    std::vector<std::shared_ptr<const Entry>> entries;
    std::vector<std::uint32_t> places;
    std::size_t size() const override { return entries.size(); }
    std::uint32_t place(std::size_t i) const override { return places.at(i); }
    const loop::ResidentKey& key(std::uint32_t p) const override { return entries.at(p)->key; }
    const loop::ResidentLayout& layout(std::uint32_t p) const override { return entries.at(p)->layout; }
    std::shared_ptr<gpu::ResidentGroup> group;
    std::span<const std::uint64_t> pin(const graph::RecordContext& c) const override { return group ? c.pin(group) : std::span<const std::uint64_t>{}; }
    gpu::Pin pin(const graph::RecordContext& c, std::uint32_t p) const override { return c.pin(entries.at(p)->range); }
    std::uint64_t handle(std::uint32_t p) const override { return entries.at(p)->range->handle(); }
    std::uint64_t address(std::uint32_t p) const override { return entries.at(p)->range->address(); }
  };

 public:
  explicit TestStore(gpu::Device& d) : device_(d) {}
  using loop::ResidentStore::request;
  std::shared_ptr<const loop::ResidentSet> request(std::span<const loop::ResidentRequest> all) override {
    auto set = std::make_shared<Set>();
    for (const loop::ResidentRequest& req : all)
      for (const ir::Hash& id : req.contents) {
        const auto e = entry({id, req.layout, req.version, req.usage}, *req.loader);
        const auto at = std::ranges::find(set->entries, e);
        set->places.push_back(std::uint32_t(at - set->entries.begin()));
        if (at == set->entries.end()) set->entries.push_back(e);
      }
    grouped(*set);
    return set;
  }
  std::shared_ptr<const loop::ResidentSet> join(std::span<const std::shared_ptr<const loop::ResidentSet>> parts) override {
    std::vector<std::shared_ptr<const loop::ResidentSet>> some;
    for (const auto& p : parts)
      if (p) some.push_back(p);
    if (some.size() < 2) return some.empty() ? nullptr : some[0];
    auto set = std::make_shared<Set>();
    for (const auto& p : some)
      for (const auto& e : dynamic_cast<const Set&>(*p).entries) {
        const auto at = std::ranges::find(set->entries, e);
        set->places.push_back(std::uint32_t(at - set->entries.begin()));
        if (at == set->entries.end()) set->entries.push_back(e);
      }
    grouped(*set);
    return set;
  }
  std::shared_ptr<const loop::ResidentSet> join(std::span<const std::shared_ptr<const loop::ResidentSet>> parts) override {
    std::vector<std::shared_ptr<const loop::ResidentSet>> some;
    std::ranges::copy_if(parts, std::back_inserter(some), [](const auto& p) { return p != nullptr; });
    if (some.size() < 2) return some.empty() ? nullptr : some[0];
    auto set = std::make_shared<Set>();
    for (const auto& part : some)
      for (const auto& e : dynamic_cast<const Set&>(*part).entries) {
        const auto at = std::ranges::find(set->entries, e);
        set->places.push_back(std::uint32_t(at - set->entries.begin()));
        if (at == set->entries.end()) set->entries.push_back(e);
      }
    return set;
  }
  std::uint64_t sampler(const gpu::SamplerDesc& s) const override { return device_.samplerHandle(s); }
  static const auto& range(const loop::ResidentSet& set, std::uint32_t place = 0) {
    return dynamic_cast<const Set&>(set).entries.at(place)->range;
  }

  void clear() { entries_.clear(); }  // a frame's set and a recording's pins keep theirs

 private:
  void grouped(Set& set) {
    std::vector<std::shared_ptr<gpu::ResidentRange>> ranges;
    for (const auto& e : set.entries) ranges.push_back(e->range);
    if (std::string why; !ranges.empty() && !(set.group = device_.group(ranges, &why))) throw std::runtime_error(why);
  }
  std::shared_ptr<const Entry> entry(const loop::ResidentKey& key, const loop::ResidentLoader& loader) {
    auto& e = entries_[key];
    if (e) return e;
    const std::string label = loader.name(key.content);
    const auto fail = [&](const std::string& why) { throw std::runtime_error(label + ": " + why); };
    auto made = std::make_shared<Entry>(Entry{key, loader.measure(key.content), nullptr});
    made->range = made->layout.texture.format == gpu::Format::Undefined ? device_.allocate(device_.residentBudget(), made->layout.bytes, label)
                                                                        : device_.allocateTexture(device_.residentBudget(), made->layout.texture, label);
    if (made->range->state() == gpu::RangeState::Refused) fail(made->range->refusal());
    if (auto* dst = made->range->cpu()) {
      loader.write(key.content, made->layout, {dst, made->layout.bytes});
      if (!made->range->publish()) fail("publish failed");
    } else {
      auto staging = device_.stage(made->range);
      if (staging->bytes().size() != made->layout.bytes) fail("staging failed");
      loader.write(key.content, made->layout, staging->bytes());
      if (!staging->commit()) fail("commit failed");
    }
    return e = made;
  }
  gpu::Device& device_;
  std::unordered_map<loop::ResidentKey, std::shared_ptr<const Entry>, loop::ResidentKeyHash> entries_;
};

}  // namespace palladion::render::view3d
