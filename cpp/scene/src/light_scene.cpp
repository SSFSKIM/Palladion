#include "palladion/scene/light_scene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <functional>
#include <future>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <utility>

#include "palladion/eval/over.h"
#include "palladion/scene/encoder.h"
#include "palladion/scene/frame_program.h"
#include "program.h"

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

// Into how many a span is cut at most, 2 frames each: how close the figures of what turns come to what it does.
constexpr std::uint32_t kParts = 8;

}  // namespace

struct LightScenes::Impl {
  struct Lamp {
    std::uint32_t node = 0;
    bool always = false;
    std::vector<std::pair<std::int64_t, std::int64_t>> changes;  // frames, both of them
  };
  const LightOf what;
  std::shared_ptr<const OpenedScene> scene;
  eval::Shutter whole, shutter;  // the job's, and its middle
  LightKeys keys;
  std::vector<Lamp> lamps;
  /// A surface or a lamp of which anything ever changes that light's arrival goes by.
  struct Mover {
    std::uint32_t node = 0;
    bool lamp = false;
    detail::Varies::Changes any, shape;
  };
  std::vector<Mover> movers;
  eval::Over over;
  // Those of the pairs that frames being drawn read, at every level, and what lies within them.
  Kept<std::int64_t, LightScene> scenes{64};
  Kept<std::pair<std::int64_t, std::int64_t>, Strays> strays{64};
  std::mutex mutex;
  std::vector<Worker> idle;
  std::uint64_t made = 0;
  std::mutex names_mutex;
  std::map<std::int64_t, ir::Hash> key_names;
  std::map<std::pair<std::int64_t, std::int64_t>, ir::Hash> pair_names;

  Impl(std::shared_ptr<const OpenedScene> s, const eval::Shutter& of, const LightKeyRules& rules, LightOf w)
      : what(w), scene(std::move(s)), whole(of), shutter(of.at_middle()), keys(LightKeys::of_scene(*scene, rules)), over(std::shared_ptr<const ir::Container>(scene, &scene->container())) {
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
    const std::size_t lit = nodes.size();
    for (const std::uint32_t i : o.parts3.nodes)
      if (o.e->nodes[i].casts_shadows && o.e->nodes[i].domain != schema::RadiometricDomain::DisplayReferred) nodes.push_back(i);
    auto any = o.varies->changes_of(nodes), shape = o.varies->changes_of(nodes, {}, true);
    for (std::size_t k = 0; k < nodes.size(); ++k)
      if (any[k].always || !any[k].at.empty()) movers.push_back({nodes[k], k < lit, std::move(any[k]), std::move(shape[k])});
  }

  static bool within(const detail::Varies::Changes& c, std::int64_t t0, std::int64_t t1) {
    return c.always || std::ranges::any_of(c.at, [&](const auto& x) { return x.first <= t1 && t0 < x.last; });
  }

  std::shared_ptr<const Strays> stray(std::int64_t from, std::int64_t to) {
    constexpr double kFar = std::numeric_limits<double>::infinity();
    const OpenedScene::Impl& o = scene->impl();
    const std::int64_t t0 = o.evaluator->step_times(from, shutter).front(), t1 = o.evaluator->step_times(to, shutter).front();
    // The scene at three instants of the span, for the box of what has another shape at another time.
    std::array<std::optional<eval::EvaluatedScene>, 3> then;
    const auto box_at = [&](std::uint32_t node, std::size_t k) {
      if (!then[k]) then[k] = o.e->evaluate(t0 + (t1 - t0) / 2 * std::int64_t(k));
      return then[k]->nodes[node].local_bounds;
    };
    auto out = std::make_shared<Strays>();
    for (const Mover& m : movers) {
      if (!within(m.any, t0, t1)) continue;
      const eval::NodePrep& p = o.e->nodes[m.node];
      eval::Seen seen{m.node};
      Strays::One one{m.node, p.entity, m.lamp, kFar, {}, {}};
      eval::Bounds box;
      bool bends = false;
      if (m.lamp) {
        // Its corners and what lies one length before it, since a turn moves its light too. Of one far away its direction alone.
        seen.turned_alone = p.light == schema::LightKind::Directional;
        const double w = seen.turned_alone ? 0 : p.width / 2, h = seen.turned_alone ? 0 : p.height / 2;
        box = p.light == schema::LightKind::Ball ? eval::Bounds{{0, 0, 0}, {0, 0, 0}} : eval::Bounds{{-w, -h, -1}, {w, h, seen.turned_alone ? -1. : 0.}};
      } else if (p.copied >= 0) {
        one.why = "how far its copies go is not known";
      } else if (within(m.shape, t0, t1)) {
        // Seen at three instants alone, which is a figure and no proof: what changes its shape faster than that and back is small beside it.
        bends = true;
        for (std::size_t k = 0; k < then.size(); ++k)
          if (const eval::Bounds b = box_at(m.node, k); !b.empty())
            for (std::size_t j = 0; j < 3; ++j) box.min[j] = std::min(box.min[j], b.min[j]), box.max[j] = std::max(box.max[j], b.max[j]);
        if (box.empty()) one.why = "its shape changes";
      } else if (!m.shape.always && m.shape.at.empty()) {
        box = o.resident.nodes[m.node].local_bounds;
      } else {
        box = box_at(m.node, 0);
      }
      if (one.why.empty()) {
        const eval::Goes g = over.goes(seen, box, t0, t1, std::uint32_t(std::clamp<std::int64_t>((to - from) / 2, kParts / 2, kParts)));
        if (!g.present || (!bends && g.does == eval::Does::Rests && g.always)) continue;
        one.why = g.why;
        if (g.does != eval::Does::Unknown) {
          one.box = seen.turned_alone ? eval::Bounds{} : g.box;
          one.astray = g.astray;
          if (bends) {
            // A point of it may be anywhere that it reaches: as far from another as its box is long.
            const auto at = over.places(seen, t0, t0);
            const eval::Bounds whole = at ? eval::held(*at, box) : g.box;
            double square = 0;
            for (std::size_t j = 0; j < 3; ++j) square += (whole.max[j] - whole.min[j]) * (whole.max[j] - whole.min[j]);
            one.astray += std::sqrt(square), one.why = "its shape changes";
          }
          if (!g.always) {
            // All that it reached lies as near as it ever goes to a place where one end shows it, if one alone does. If both do, it was gone
            // in between, and if none does, it was there.
            const bool first = over.goes(seen, box, t0, t0).always, last = over.goes(seen, box, t1, t1).always;
            one.astray = first != last ? g.apart : kFar;
            if (first == last) one.why = first ? "it may be gone in between" : "it may be there in between alone";
          }
        }
      }
      if (one.astray > 0) out->all.push_back(std::move(one));
    }
    std::ranges::stable_sort(out->all, std::greater{}, &Strays::One::astray);
    return out;
  }

  std::shared_ptr<const LightScene> at(std::int64_t frame) {
    return scenes.get(frame, [&] { return describe(frame); });
  }
  std::shared_ptr<const Strays> between(std::int64_t from, std::int64_t to) {
    return strays.get({from, to}, [&] { return stray(from, to); });
  }

  // Two threads that want a name at once both make it: what it is made of is made once.
  template <class Names, class Make>
  ir::Hash named(Names& names, const typename Names::key_type& of, Make&& make) {
    {
      const std::lock_guard lock(names_mutex);
      if (const auto it = names.find(of); it != names.end()) return it->second;
    }
    const ir::Hash out = make();
    const std::lock_guard lock(names_mutex);
    names.emplace(of, out);
    return out;
  }
  static void put(Encoder& to, const LightScene* s) {
    to.present(s != nullptr);
    if (s) to.hash(sections_digest(*s->seen)).raw(s->origin.data(), sizeof s->origin);
  }
  ir::Hash name(const LightKeysOf& of) {
    Encoder to("palladion.scene.light-keys.v2");
    to.u8(std::uint8_t(what)).u32(of.levels);
    for (std::uint32_t l = 0; l < of.levels; ++l) to.hash(name(of.at[l])).f32(of.at[l].weight);
    return to.done();
  }
  ir::Hash key_name(std::int64_t frame) {
    return named(key_names, frame, [&] {
      Encoder to("palladion.scene.light-key.v1");
      put(to, at(frame).get());
      return to.hash(name(keys.coarser(frame))).done();
    });
  }
  ir::Hash name(const LightKeysOf::Pair& pair) {
    if (pair.before == pair.after) return key_name(pair.before);
    return named(pair_names, std::pair{pair.before, pair.after}, [&] {
      Encoder to("palladion.scene.light-span.v1");
      to.hash(key_name(pair.before)).hash(key_name(pair.after)).u64(std::uint64_t(pair.after - keys.begins(pair.before, pair.after)));
      if (what == LightOf::Arriving) return to.done();
      // Whoever draws looks at the instants between where something goes far enough: by how far each goes, and where.
      const auto goes = between(pair.before, pair.after);
      to.count(goes->all);
      for (const Strays::One& one : goes->all)
        to.u32(one.entity).u8(one.lamp).raw(&one.astray, sizeof one.astray).raw(one.box.min.data(), sizeof one.box.min).raw(one.box.max.data(), sizeof one.box.max);
      if (!goes->all.empty())
        for (const std::int64_t f : keys.within(pair.before, pair.after)) put(to, at(f).get());
      return to.done();
    });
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
    auto out = by->describe_light(frame, shutter, what, what == LightOf::Shares ? dark(frame) : std::vector<std::uint32_t>{}, unsaid);
    const std::lock_guard lock(mutex);
    idle.push_back(std::move(*by));
    return out ? std::make_shared<const LightScene>(std::move(*out)) : nullptr;
  }
};

LightScenes::LightScenes(std::shared_ptr<const OpenedScene> scene, const eval::Shutter& shutter, const LightKeyRules& rules, LightOf what)
    : i_(std::make_unique<Impl>(std::move(scene), shutter, rules, what)) {}
LightScenes::~LightScenes() = default;
LightOf LightScenes::what() const { return i_->what; }

const LightKeys& LightScenes::keys() const { return i_->keys; }
std::uint64_t LightScenes::made() const {
  const std::lock_guard lock(i_->mutex);
  return i_->made;
}

std::shared_ptr<const LightScene> LightScenes::at(std::int64_t frame) const {
  return i_->at(frame);
}
std::int64_t LightScenes::asked(std::int64_t frame) const {
  // A long rest has one key, which any of its frames finds: a shorter one is looked back over.
  const auto alike = i_->scene->runs(std::max<std::int64_t>(0, frame - 16), frame + 1, i_->whole);
  return alike.empty() ? frame : alike.back().first;
}
ir::Hash LightScenes::name(std::int64_t frame) const { return i_->name(i_->keys.of(asked(frame))); }

std::shared_ptr<const LightScenes> LightScenes::of(const std::shared_ptr<const OpenedScene>& scene, const eval::Shutter& shutter, LightOf what) {
  struct Held {
    std::weak_ptr<const OpenedScene> scene;
    eval::Shutter shutter;
    LightOf what;
    std::weak_ptr<const LightScenes> lights;
  };
  static std::mutex mutex;
  static std::vector<Held> all;
  const std::lock_guard lock(mutex);
  std::erase_if(all, [](const Held& h) { return h.lights.expired(); });
  for (const Held& h : all)
    if (h.shutter == shutter && h.what == what && !h.scene.owner_before(scene) && !scene.owner_before(h.scene))
      if (auto out = h.lights.lock()) return out;
  auto out = std::make_shared<const LightScenes>(scene, shutter, LightKeyRules{}, what);
  all.push_back({scene, shutter, what, out});
  return out;
}
std::shared_ptr<const Strays> LightScenes::between(std::int64_t from, std::int64_t to) const {
  if (to < from) std::swap(from, to);
  return i_->between(from, to);
}

}  // namespace palladion::scene
