#include "palladion/render/source/meshes.h"

#include <cstdio>
#include <stdexcept>
#include <utility>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/gpu/gpu.h"
#include "palladion/render/view3d/mesh.h"

namespace palladion::render::source {

struct PreloadedStore::Entry final : loop::ResidentEntry {
  loop::ResidentKey id;
  loop::ResidentLayout layout;
  std::shared_ptr<gpu::ResidentRange> range;
  const loop::ResidentKey& key() const override { return id; }
  std::uint64_t generation() const override { return 1; }  // never replaced
  std::span<const std::byte> metadata() const override { return layout.metadata; }
  gpu::Pin pin(const graph::RecordContext& ctx) const override { return ctx.pin(range); }
};

loop::ResidentAnswer PreloadedStore::request(const loop::ResidentRequest& r) {
  const auto key = std::tuple(r.key.content, r.key.layout, r.key.version);
  if (const auto it = entries_.find(key); it != entries_.end()) return {it->second, {}};
  const auto refuse = [&](const std::string& why) { return loop::ResidentAnswer{nullptr, r.label + ": " + why}; };
  const auto failed = [&](const std::string& why) {
    failed_ = true;
    return refuse(why);
  };
  if (sealed_) return failed("not preloaded");
  auto e = std::make_shared<Entry>();
  e->id = r.key;
  e->layout = r.measure();
  asked_ += e->layout.bytes;
  const auto no_room = [&](const std::string& why) {
    if (full_.empty()) full_ = r.label + ": " + why;
    return refuse(why);
  };
  if (!full_.empty()) return no_room("measured only");
  gpu::Budget& budget = device_.residentBudget();
  e->range = device_.allocate(budget, e->layout.bytes, r.label);
  if (e->range->state() == gpu::RangeState::Refused) {
    device_.reclaim();  // an earlier store's memory may still be on its way back
    e->range = device_.allocate(budget, e->layout.bytes, r.label);
    if (e->range->state() == gpu::RangeState::Refused) return no_room(e->range->refusal());
  }
  if (std::byte* dst = e->range->cpu()) {
    r.write({dst, e->layout.bytes});
    if (!e->range->publish()) return failed("publish failed");
  } else {
    const auto copy = device_.stage(e->range);
    if (copy->bytes().size() != e->layout.bytes) return no_room("its upload: " + copy->refusal());
    r.write(copy->bytes());
    if (!copy->commit()) return failed("commit failed");
    // Each copy settles before the next allocation, so one staging range at a time is enough.
    try {
      const auto done = device_.wait(device_.flushUploads());
      if (done.outcome != gpu::Outcome::Completed || !done.incidents.empty()) return failed("upload failed");
    } catch (const gpu::SubmissionFailed& ex) {
      return failed(ex.what());
    }
  }
  if (e->range->state() != gpu::RangeState::Published) return failed("upload not clean");
  entries_.emplace(key, e);
  return {e, {}};
}

void PreloadedStore::load(const scene::OpenedScene& scene) {
  const std::vector<ir::Hash> meshes = scene.meshes();
  const view3d::ResourceFn bytes = [&](const ir::Hash& id) {
    return scene.evaluator().resource(id).value_or(std::span<const std::uint8_t>{});
  };
  for (const ir::Hash& mesh : meshes) {
    try {
      view3d::acquire_mesh(*this, mesh, bytes);
    } catch (const std::runtime_error&) {
      if (full_.empty()) throw;  // else go on, for the size of them all
    }
  }
  if (full_.empty()) return;
  const auto mib = [](std::uint64_t n) {
    char text[32];
    std::snprintf(text, sizeof text, "%.1f MiB", double(n) / (1 << 20));
    return std::string(text);
  };
  throw std::runtime_error("the package's " + std::to_string(meshes.size()) + " meshes take " + mib(asked_) +
                           " on the device, and its budget for them is " + mib(device_.residentBudget().limit()) + " (" +
                           full_ + ")");
}

std::uint64_t PreloadedStore::seal() {
  sealed_ = true;
  const auto done = device_.wait(device_.flushUploads());
  if (done.outcome != gpu::Outcome::Completed) {
    failed_ = true;
    throw std::runtime_error("the meshes' uploads failed");
  }
  const gpu::Budget& budget = device_.residentBudget();
  if (budget.used() >= budget.limit()) throw std::runtime_error("the meshes leave nothing of the device's budget for them");
  return budget.limit() - budget.used();
}

}  // namespace palladion::render::source
