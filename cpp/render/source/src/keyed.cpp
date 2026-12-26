#include "keyed.h"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>
#include <utility>

#include "palladion/render/shadows/shadows.h"
#include "palladion/render/view3d/lit.h"

namespace palladion::render::source {

using graph::GraphBuilder;
using graph::NodeRef;

namespace {
kept::Seen seen_of(const LitAt& at) { return {at.description, at.size[0], at.size[1]}; }
}  // namespace

std::size_t Keyed::add(std::int64_t frame, const LitScenes& lit, std::uint32_t margin, const regions::ResourceFn& resources, const Brought& brought) {
  if (const auto it = std::ranges::find(keys_, frame, &Key::frame); it != keys_.end()) return std::size_t(it - keys_.begin());
  Key k;
  k.frame = frame;
  k.at = lit.of(scenes_->at(frame), margin, resources, brought);
  if (!k.at) throw std::runtime_error("the scene's light could not be described at frame " + std::to_string(frame));
  k.sky = k.at->sky;
  const scene::LightKeysOf from = scenes_->keys().coarser(frame);
  k.coarser = from.levels;
  if (from.levels) k.of = data_of(from, lit, margin, resources, brought);
  keys_.push_back(std::move(k));
  return keys_.size() - 1;
}

Keyed::Of Keyed::data_of(const scene::LightKeysOf& of, const LitScenes& lit, std::uint32_t margin, const regions::ResourceFn& resources, const Brought& brought) {
  Of out;
  auto data = std::make_shared<kept::FrameData>();
  const auto named = [&](std::int64_t frame) {
    const std::size_t key = add(frame, lit, margin, resources, brought);
    const auto it = std::ranges::find(out.keys, key);
    if (it != out.keys.end()) return std::uint32_t(it - out.keys.begin());
    out.keys.push_back(key);
    data->keys.push_back(seen_of(*keys_[key].at));
    return std::uint32_t(out.keys.size() - 1);
  };
  for (std::uint32_t l = 0; l < of.levels; ++l) {
    const auto& pair = of.at[l];
    const std::uint32_t before = named(pair.before), after = named(pair.after);
    data->levels.push_back({before, after, before == after ? kept::kNoMap : std::uint32_t(in_second(out.keys[before], out.keys[after])), pair.weight});
  }
  // A key none of whose lamps has anything in its way holds no share of theirs, and one of very many lamps finds them in another way.
  out.lamps = kLampsGoOn && std::ranges::all_of(out.keys, [&](std::size_t k) { return !keys_[k].at->casters.empty() && !view3d::many_lamps(*keys_[k].at->description->scene3); });
  out.round = std::ranges::all_of(out.keys, [&](std::size_t k) { return keys_[k].sky.has_value(); });
  out.data = std::move(data);
  return out;
}

std::uint64_t Keyed::bytes_of(std::uint32_t width, std::uint32_t height, std::uint32_t margin, std::uint32_t nodes) {
  return 16 * std::uint64_t(1 + kept::stride_of(nodes)) * (width + 2 * margin) * (height + 2 * margin);
}
std::uint32_t Keyed::levels_for(std::uint64_t key_bytes, std::uint64_t shared_limit) {
  constexpr std::array<std::uint64_t, scene::kLightLevels> kAtOnce{3, 5, 8};  // by the finest level read; the rest is others'
  std::uint32_t out = 0;
  while (out < kAtOnce.size() && kAtOnce[out] * key_bytes <= shared_limit / 3 * 2) ++out;
  return out;
}

std::unique_ptr<Keyed> Keyed::of(const KeySource& from, const LitScenes& lit, std::uint32_t margin, std::uint32_t levels, const regions::ResourceFn& resources, const Brought& brought) {
  if (!from.scenes) return nullptr;
  scene::LightKeysOf keys = from.scenes->keys().of(from.frame);
  keys.levels = std::min(keys.levels, levels);
  if (!keys.levels) return nullptr;
  std::unique_ptr<Keyed> out(new Keyed);
  out->scenes_ = from.scenes;
  out->of_ = out->data_of(keys, lit, margin, resources, brought);
  out->lamps = out->of_.lamps, out->round = out->of_.round;
  return out->lamps || out->round ? std::move(out) : nullptr;
}

Instants& Keyed::instants(GraphBuilder& b) {
  if (!instants_) instants_.emplace(b);
  return *instants_;
}

NodeRef Keyed::span(GraphBuilder& b, std::size_t before, std::size_t after) {
  const auto it = spans_.find({before, after});
  if (it != spans_.end()) return it->second;
  const bool second = in_second(before, after);
  const std::size_t own = second ? after : before, far = second ? before : after;
  const NodeRef others = light(b, far), light_there = light(b, own);
  const auto& at = keys_[own].at;
  kept::SpanRules rules;
  rules.reach = kept::reach_of(double(keys_[after].frame - keys_[before].frame) * scenes_->keys().sixtieths());
  Instants& in = instants(b);
  const NodeRef surfaces = in.surfaces(at);
  const auto copies = in.copies(at);
  auto data = std::make_shared<kept::FrameData>();
  data->keys = {seen_of(*keys_[far].at), seen_of(*at)};
  const NodeRef out = in.within(at, [&] { return kept::add_span(b, *at->description, surfaces, data->keys[0], others, light_there, copies, rules); });
  reads_.push_back({out, at, std::move(data)});
  spans_.emplace(std::pair{before, after}, out);
  return out;
}

Keyed::Reading Keyed::read(GraphBuilder& b, const Of& of) {
  Reading out;
  for (const std::size_t k : of.keys) out.lights.push_back(light(b, k));
  for (const auto& l : of.data->levels) out.spans.push_back(l.before == l.after ? std::nullopt : std::optional(span(b, of.keys[l.before], of.keys[l.after])));
  return out;
}

NodeRef Keyed::light(GraphBuilder& b, std::size_t key) {
  if (keys_[key].light) return *keys_[key].light;
  const auto at = keys_[key].at;
  const auto& d = *at->description;
  std::optional<Reading> coarser;
  if (const auto& of = keys_[key].of; of && (of->lamps || of->round)) coarser = read(b, *of);
  Instants& in = instants(b);
  const NodeRef surfaces = in.surfaces(at);
  const auto copies = in.copies(at);
  const auto scenes = in.scenes(at);
  auto& sky = keys_[key].sky;
  const NodeRef out = in.within(at, [&] {
    std::optional<NodeRef> lamps, round;  // what is kept of either
    if (coarser) {
      const Of& of = *keys_[key].of;
      kept::ReadRules rules;
      rules.lamps = of.lamps && !at->casters.empty() && !view3d::many_lamps(*d.scene3), rules.round = of.round && sky;
      if (rules.lamps || rules.round) {
        const NodeRef kept = kept::add_kept(b, d, surfaces, 0, *of.data, coarser->lights, coarser->spans, copies, rules);
        reads_.push_back({kept, at, of.data});
        if (rules.lamps) lamps = kept;
        if (rules.round) round = kept;
      }
    }
    std::vector<NodeRef> shares;
    if (!at->casters.empty()) shares = lamps_going_on(b, d, surfaces, scenes, 0, false, 1, lamps);
    std::optional<NodeRef> all_round;
    if (sky && round) all_round = sky->add(b, surfaces, 0, false, 1, false, nullptr, copies, sky::Lit::Goes{*round, lamps ? std::uint32_t(kept::nodes_of(*d.scene3).size()) : 0, true});
    else if (sky) all_round = sky->whole(b, surfaces);
    return kept::add_key(b, surfaces, shares, all_round);
  });
  keys_[key].light = out;
  return out;
}

NodeRef Keyed::kept(GraphBuilder& b, const scene::FrameDescription& d, NodeRef surfaces, std::uint32_t step, std::optional<NodeRef> copies) {
  if (const auto it = views_.find(surfaces.index); it != views_.end()) return it->second;
  const Reading from = read(b, of_);
  kept::ReadRules rules;
  rules.lamps = lamps, rules.round = round;
  const NodeRef out = kept::add_kept(b, d, surfaces, step, *of_.data, from.lights, from.spans, copies, rules);
  views_.emplace(surfaces.index, out);
  return out;
}

void Keyed::give(const graph::Graph& g, std::map<ir::Hash, std::shared_ptr<const regions::FrameContext>>& others,
                 std::vector<std::shared_ptr<const loop::ResidentSet>>& residents, sky::KeptViews& views) const {
  if (!instants_) return;
  // Of what stands in an instant's scope, those first whose data is more than the instant's: a hash is given once.
  for (const Reads& r : reads_) {
    regions::Producers data = r.at->context->producers;
    data.kept = r.data;
    others.emplace(g.nodes()[g.resolved(r.node)].hash,
                   std::make_shared<const regions::FrameContext>(r.at->description, r.at->context->settings, r.at->context->resources, std::move(data)));
  }
  for (const Key& k : keys_)
    if (k.sky && k.light)
      for (auto& [hash, data] : k.sky->contexts(g, k.at->context->producers.view, k.at->context->resources, k.at->formulas, k.at->context->producers.rows, k.at->samples, views)) others.emplace(hash, std::move(data));
  instants_->give(g, others, residents);
}

}  // namespace palladion::render::source
