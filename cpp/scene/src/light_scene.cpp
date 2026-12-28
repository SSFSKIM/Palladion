#include "palladion/scene/light_scene.h"

#include <algorithm>
#include <deque>
#include <future>
#include <map>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include "palladion/scene/encoder.h"
#include "palladion/scene/frame_program.h"

namespace palladion::scene {

namespace {

/// The last `most` of what is made by a key, each made once for all who ask for it meanwhile.
template <class Key, class T>
class Kept {
 public:
  explicit Kept(std::size_t most) : most_(most) {}
  template <class Make>
  std::shared_ptr<const T> get(const Key& key, Make&& make) {
    std::promise<std::shared_ptr<const T>> making;
    Made made;
    std::pair<Key, Made> gone;  // let go outside the lock
    {
      const std::lock_guard lock(mutex_);
      if (const auto it = std::ranges::find(kept_, key, &std::pair<Key, Made>::first); it != kept_.end()) {
        made = it->second;
        std::rotate(it, it + 1, kept_.end());
      } else {
        kept_.emplace_back(key, making.get_future().share());
        if (kept_.size() > most_) gone = std::move(kept_.front()), kept_.pop_front();
      }
    }
    if (made.valid()) return made.get();
    try {
      std::shared_ptr<const T> out = make();
      making.set_value(out);
      return out;
    } catch (...) {
      making.set_exception(std::current_exception());
      throw;
    }
  }

 private:
  using Made = std::shared_future<std::shared_ptr<const T>>;
  const std::size_t most_;
  std::mutex mutex_;
  std::deque<std::pair<Key, Made>> kept_;  // the last asked for last
};

}  // namespace

struct LightScenes::Impl {
  std::shared_ptr<const OpenedScene> scene;
  eval::Shutter whole, shutter;  // the job's, and its middle
  LightKeys keys;
  Kept<std::int64_t, LightScene> scenes{64};  // of the pairs that frames being drawn read
  std::mutex mutex;
  std::vector<Worker> idle;
  std::uint64_t made = 0;
  std::mutex names_mutex;
  std::map<std::int64_t, ir::Hash> names;

  Impl(std::shared_ptr<const OpenedScene> s, const eval::Shutter& of, const LightKeyRules& rules)
      : scene(std::move(s)), whole(of), shutter(of.at_middle()), keys(LightKeys::of_scene(*scene, rules)) {}

  std::shared_ptr<const LightScene> at(std::int64_t frame) {
    return scenes.get(frame, [&] { return describe(frame); });
  }
  // Two threads that want a name at once both make it: what it is made of is made once.
  ir::Hash key_name(std::int64_t frame) {
    {
      const std::lock_guard lock(names_mutex);
      if (const auto it = names.find(frame); it != names.end()) return it->second;
    }
    Encoder to("palladion.scene.light-key.v1");
    const auto seen = at(frame);
    to.present(seen != nullptr);
    if (seen) to.hash(sections_digest(*seen->seen)).raw(seen->origin.data(), sizeof seen->origin);
    const ir::Hash out = to.done();
    const std::lock_guard lock(names_mutex);
    names.emplace(frame, out);
    return out;
  }
  ir::Hash name(const LightKeysOf& of) {
    Encoder to("palladion.scene.light-keys.v1");
    to.present(of.levels != 0);
    if (of.levels) to.hash(key_name(of.at[0].before)).hash(key_name(of.at[0].after)).f32(of.at[0].weight);
    return to.done();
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
    auto out = by->describe_light(frame, shutter, unsaid);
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

std::shared_ptr<const LightScene> LightScenes::at(std::int64_t frame) const { return i_->at(frame); }
std::int64_t LightScenes::asked(std::int64_t frame) const {
  // A long rest has one key, which any of its frames finds: a shorter one is looked back over.
  const auto alike = i_->scene->runs(std::max<std::int64_t>(0, frame - 16), frame + 1, i_->whole);
  return alike.empty() ? frame : alike.back().first;
}
ir::Hash LightScenes::name(std::int64_t frame) const { return i_->name(i_->keys.of(asked(frame))); }

std::shared_ptr<const LightScenes> LightScenes::of(const std::shared_ptr<const OpenedScene>& scene, const eval::Shutter& shutter) {
  struct Held {
    std::weak_ptr<const OpenedScene> scene;
    eval::Shutter shutter;
    std::weak_ptr<const LightScenes> lights;
  };
  static std::mutex mutex;
  static std::vector<Held> all;
  const std::lock_guard lock(mutex);
  std::erase_if(all, [](const Held& h) { return h.lights.expired(); });
  for (const Held& h : all)
    if (h.shutter == shutter && !h.scene.owner_before(scene) && !scene.owner_before(h.scene))
      if (auto out = h.lights.lock()) return out;
  auto out = std::make_shared<const LightScenes>(scene, shutter);
  all.push_back({scene, shutter, out});
  return out;
}

}  // namespace palladion::scene
