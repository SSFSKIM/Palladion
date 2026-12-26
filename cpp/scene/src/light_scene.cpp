#include "palladion/scene/light_scene.h"

#include <algorithm>
#include <array>
#include <deque>
#include <future>
#include <mutex>
#include <optional>
#include <utility>

#include "palladion/scene/frame_program.h"
#include "program.h"

namespace palladion::scene {

struct LightScenes::Impl {
  // Those of the pairs that frames being drawn read, at every level, and what lies within them.
  static constexpr std::size_t kKept = 64;
  using Made = std::shared_future<std::shared_ptr<const LightScene>>;
  struct Lamp {
    std::uint32_t node = 0;
    bool always = false;
    std::vector<std::pair<std::int64_t, std::int64_t>> changes;  // frames, both of them
  };
  std::shared_ptr<const OpenedScene> scene;
  eval::Shutter shutter;
  LightKeys keys;
  std::vector<Lamp> lamps;
  std::mutex mutex;
  std::deque<std::pair<std::int64_t, Made>> kept;  // the last asked for last
  std::vector<Worker> idle;
  std::uint64_t made = 0;

  Impl(std::shared_ptr<const OpenedScene> s, const eval::Shutter& of, const LightKeyRules& rules)
      : scene(std::move(s)), shutter(of.at_middle()), keys(LightKeys::of_scene(*scene, rules)) {
    const OpenedScene::Impl& o = scene->impl();
    const eval::FrameGrid& grid = o.evaluator->grid();
    const std::int64_t last = std::max<std::int64_t>(scene->duration(), 1) - 1;
    std::vector<std::uint32_t> nodes;
    for (const std::uint32_t i : o.lights)
      if (ir::is_lamp(o.e->nodes[i].light) && o.e->nodes[i].casts_shadows) nodes.push_back(i);
    using P = schema::PropertyId;
    constexpr std::array kStrength{P::LightColor, P::Illuminance, P::Power, P::LightDiffuse, P::LightSpecular, P::Visible};
    const auto changes = o.varies->changes_of(nodes, kStrength);
    for (std::size_t k = 0; k < nodes.size(); ++k) {
      Lamp l{nodes[k], changes[k].always, {}};
      for (const auto& [from, to] : changes[k].at) {
        if (to <= 0 || from >= grid.frame_start(last + 1)) continue;
        l.changes.emplace_back(from <= 0 ? 0 : grid.frame_at(from), std::min(grid.frame_at(to - 1), last));
      }
      if (l.always || !l.changes.empty()) lamps.push_back(std::move(l));
    }
  }

  std::vector<std::uint32_t> dark(std::int64_t frame) const {
    std::int64_t first = frame, last = frame;
    for (const LightKeys::Span& s : keys.spans())
      if (s.rests && s.first <= frame && frame <= s.last) first = s.first, last = s.last;  // which has one name for all of its frames
    first -= keys.apart(), last += keys.apart();
    std::vector<std::uint32_t> out;
    for (const Lamp& l : lamps)
      if (l.always || std::ranges::any_of(l.changes, [&](const auto& c) { return c.second >= first && c.first <= last; })) out.push_back(l.node);
    return out;
  }

  std::shared_ptr<const LightScene> describe(std::int64_t frame) {
    std::optional<Worker> by;
    {
      const std::lock_guard lock(mutex);
      ++made;
      if (!idle.empty()) by.emplace(std::move(idle.back())), idle.pop_back();
    }
    if (!by) by.emplace(scene);
    ir::Diagnostics unsaid;  // the frame that asks says it of itself
    auto out = by->describe_light(frame, shutter, dark(frame), unsaid);
    const std::lock_guard lock(mutex);
    idle.push_back(std::move(*by));
    return out ? std::make_shared<const LightScene>(std::move(*out)) : nullptr;
  }
};

LightScenes::LightScenes(std::shared_ptr<const OpenedScene> scene, const eval::Shutter& shutter, const LightKeyRules& rules)
    : i_(std::make_unique<Impl>(std::move(scene), shutter, rules)) {}
LightScenes::~LightScenes() = default;

const LightKeys& LightScenes::keys() const { return i_->keys; }
std::uint64_t LightScenes::made() const {
  const std::lock_guard lock(i_->mutex);
  return i_->made;
}

std::shared_ptr<const LightScene> LightScenes::at(std::int64_t frame) const {
  std::promise<std::shared_ptr<const LightScene>> making;
  Impl::Made made;
  std::pair<std::int64_t, Impl::Made> gone;  // let go outside the lock
  {
    const std::lock_guard lock(i_->mutex);
    auto& kept = i_->kept;
    if (const auto it = std::ranges::find(kept, frame, &std::pair<std::int64_t, Impl::Made>::first); it != kept.end()) {
      made = it->second;
      std::rotate(it, it + 1, kept.end());
    } else {
      kept.emplace_back(frame, making.get_future().share());
      if (kept.size() > Impl::kKept) gone = std::move(kept.front()), kept.pop_front();
    }
  }
  if (made.valid()) return made.get();
  try {
    auto out = i_->describe(frame);
    making.set_value(out);
    return out;
  } catch (...) {
    making.set_exception(std::current_exception());
    throw;
  }
}

}  // namespace palladion::scene
