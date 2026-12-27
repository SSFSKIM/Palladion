#include "arrivals.h"

#include <stdexcept>
#include <string>
#include <utility>

#include "palladion/render/traced/traced.h"

namespace palladion::render::source {

using graph::GraphBuilder;
using graph::NodeRef;

std::unique_ptr<Arrivals> Arrivals::of(const KeySource& from, const LitScenes& lit, const How& how, const regions::ResourceFn& resources, const Brought& brought) {
  if (!from.arriving) return nullptr;
  const scene::LightKeysOf keys = from.arriving->keys().of(from.frame);
  if (!keys.levels) return nullptr;
  std::unique_ptr<Arrivals> out(new Arrivals);
  out->how_ = how;
  auto data = std::make_shared<kept::FrameData>();
  const auto& pair = keys.at[0];
  for (const std::int64_t frame : {pair.before, pair.after}) {
    if (frame == pair.before && !out->keys_.empty()) break;  // the frame is at one
    auto at = lit.of(from.arriving->at(frame), how.margin, resources, brought, scene::LightOf::Arriving);
    if (!at) throw std::runtime_error("the scene's light could not be described at frame " + std::to_string(frame));
    if (!at->things) return nullptr;  // it shows no surface then
    data->keys.push_back({at->description, at->size[0], at->size[1], at->context->producers.view});
    out->keys_.push_back({std::move(at), {}});
  }
  data->levels.push_back({0, std::uint32_t(out->keys_.size() - 1), kept::kNoMap, pair.weight});
  out->data_ = std::move(data);
  return out;
}

NodeRef Arrivals::light(GraphBuilder& b, Key& key) {
  if (key.light) return *key.light;
  if (!instants_) instants_.emplace(b);
  const auto& at = key.at;
  const NodeRef surfaces = instants_->surfaces(at);
  const auto formulas = instants_->formulas(at);
  key.light = instants_->within(at, [&] {
    const NodeRef found = traced::add_arrived(b, *at->description, *at->things, {formulas.begin(), formulas.end()}, graph::Input::of(surfaces), 0, {how_.cell, how_.ways});
    return kept::add_arrived_key(b, surfaces, kept::add_arrived_joined(b, surfaces, found, how_.cell, 0), how_.cell);
  });
  return *key.light;
}

NodeRef Arrivals::kept(GraphBuilder& b, const scene::FrameDescription& d, NodeRef surfaces, std::uint32_t step, std::optional<NodeRef> copies) {
  if (const auto it = views_.find(surfaces.index); it != views_.end()) return it->second;
  std::vector<NodeRef> lights;
  for (Key& k : keys_) lights.push_back(light(b, k));
  const NodeRef out = kept::add_arrived_kept(b, d, surfaces, step, *data_, lights, copies, how_.cell);
  views_.emplace(surfaces.index, out);
  return out;
}

void Arrivals::give(const graph::Graph& g, const regions::FrameContext& own, std::map<ir::Hash, std::shared_ptr<const regions::FrameContext>>& others,
                    std::vector<std::shared_ptr<const loop::ResidentSet>>& residents) const {
  if (!instants_) return;
  regions::Producers data = own.producers;
  data.kept = data_;
  const auto reads = std::make_shared<const regions::FrameContext>(own.description, own.settings, own.resources, std::move(data));
  for (const auto& [surfaces, node] : views_) others.emplace(g.nodes()[g.resolved(node)].hash, reads);
  instants_->give(g, others, residents);
}

}  // namespace palladion::render::source
