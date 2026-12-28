#include "palladion/eval/stand_ins.h"

#include <algorithm>
#include <cmath>

namespace palladion::eval {
namespace S = schema;

StandLook StandIn::at(const FrameGrid& grid, std::int64_t time) const {
  const auto next = std::ranges::upper_bound(frames, time, {}, [&](std::int64_t f) { return grid.frame_start(f); });
  if (next == frames.begin()) return looks.front();
  if (next == frames.end()) return looks.back();
  const std::size_t b = std::size_t(next - frames.begin()), a = b - 1;
  const std::int64_t from = grid.frame_start(frames[a]), to = grid.frame_start(frames[b]);
  const double share = double(time - from) / double(to - from);
  const auto between = [&](double x, double y) { return x + (y - x) * share; };
  StandLook out;
  for (std::size_t k = 0; k < 3; ++k) out.color[k] = between(looks[a].color[k], looks[b].color[k]), out.light[k] = between(looks[a].light[k], looks[b].light[k]);
  out.metalness = float(between(double(looks[a].metalness), double(looks[b].metalness)));
  out.roughness = float(between(double(looks[a].roughness), double(looks[b].roughness)));
  return out;
}

std::optional<KeptStandIns::Said> KeptStandIns::find(const ir::Hash& of) const {
  const std::lock_guard lock(mutex_);
  const auto at = said_.find(of);
  return at == said_.end() ? std::nullopt : std::optional(at->second);
}
void KeptStandIns::keep(const ir::Hash& of, const Said& said) {
  const std::lock_guard lock(mutex_);
  if (said_.size() >= kMost) said_.clear();  // what is still asked for comes again
  said_[of] = said;
}

std::vector<std::uint32_t> wants_stand_ins(const S::ScenePackage& package) {
  std::vector<std::uint32_t> out;
  const auto* nodes = package.composition() ? package.composition()->nodes() : nullptr;
  bool camera = false;
  const auto* had = package.baked() ? package.baked()->stand_ins() : nullptr;
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) {
    const S::Node& n = *nodes->Get(i);
    camera = camera || n.kind_type() == S::NodeKind::Camera;
    const S::Surface* f = n.kind_as_Surface();
    if (!f || f->shader() >= nodes->size() || n.domain() == S::RadiometricDomain::DisplayReferred) continue;
    if (!had || std::ranges::none_of(*had, [&](const S::StandIn* s) { return s->surface() == i; })) out.push_back(i);
  }
  if (!camera) out.clear();
  return out;
}

std::vector<StandIn> held_stand_ins(const S::ScenePackage& package, std::string& error) {
  std::vector<StandIn> out;
  const auto* baked = package.baked() ? package.baked()->stand_ins() : nullptr;
  const auto wrong = [&](const char* what) { return error = std::string("what stands for a surface that wears a shader ") + what, std::vector<StandIn>{}; };
  for (std::uint32_t k = 0; baked && k < baked->size(); ++k) {
    const S::StandIn& s = *baked->Get(k);
    const auto& nodes = *package.composition()->nodes();
    if (s.surface() >= nodes.size() || !nodes.Get(s.surface())->kind_as_Surface() || (!out.empty() && s.surface() <= out.back().surface)) return wrong("is of no surface, or of one twice");
    if (!s.frames() || !s.looks() || !s.frames()->size() || s.frames()->size() != s.looks()->size()) return wrong("has not a look for each of its moments");
    StandIn& to = out.emplace_back();
    to.surface = s.surface(), to.told = s.told(), to.frames.assign(s.frames()->begin(), s.frames()->end());
    if (std::ranges::adjacent_find(to.frames, std::ranges::greater_equal{}) != to.frames.end()) return wrong("has moments that are not ascending");
    for (const S::StandLook* l : *s.looks()) {
      const StandLook& look = to.looks.emplace_back(StandLook{{l->color().x(), l->color().y(), l->color().z()}, {l->light().x(), l->light().y(), l->light().z()}, l->metalness(), l->roughness()});
      const auto good = [](double v, double most) { return v >= 0 && v <= most; };
      if (!std::ranges::all_of(look.color, [&](double v) { return good(v, 1); }) || !std::ranges::all_of(look.light, [&](double v) { return good(v, 1e30); }) || !good(double(look.metalness), 1) || !good(double(look.roughness), 1))
        return wrong("has a number that is none, or outside its bounds");
    }
  }
  return out;
}

}  // namespace palladion::eval
