#include "palladion/eval/followed.h"

#include <algorithm>
#include <cmath>

#include "palladion/eval/bakes.h"
#include "palladion/eval/scene.h"
#include "scene_impl.h"
#include "values_over.h"

namespace palladion::eval {

std::vector<std::uint32_t> plan_followed(const schema::ScenePackage& package, bool all) {
  std::vector<std::uint32_t> out;
  const auto* nodes = package.composition() ? package.composition()->nodes() : nullptr;
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i)
    if (const auto* f = nodes->Get(i)->kind_as_SampledField(); f && f->followed() && (all || !f->followed()->made())) out.push_back(i);
  return out;
}

std::optional<std::vector<FollowedBaked>> bake_followed(const ir::Container& package, std::span<const std::uint32_t> nodes,
                                                        bool before_layout, ir::Diagnostics& diagnostics, bool by_runs) {
  EvaluatorOptions options;
  options.defer_missing_bakes = true;
  ir::Diagnostics early;  // before the layout a scene may be no scene yet
  const auto evaluator = SceneEvaluator::create(package, before_layout ? early : diagnostics, options);
  if (!evaluator) return before_layout ? std::optional(std::vector<FollowedBaked>{}) : std::nullopt;
  const SceneEvaluator::Impl& e = impl_of(*evaluator);
  const std::int64_t end = evaluator->grid().frame_start(std::max<std::int64_t>(evaluator->duration(), 1));
  std::vector<FollowedBaked> out;
  if (by_runs && !e.clip_graph) return out;  // nothing reads anything
  const std::optional<RunReach> runs = by_runs ? std::optional<RunReach>(std::in_place, *e.pkg->composition(), e.graph, e.clip_graph->steps()) : std::nullopt;
  for (const std::uint32_t n : nodes) {
    const schema::SampledField& f = *e.pkg->composition()->nodes()->Get(n)->kind_as_SampledField();
    const std::vector<std::uint32_t> of(f.followed()->of()->begin(), f.followed()->of()->end());
    if (runs) {
      std::vector<std::uint32_t> steps;
      for (const std::uint32_t i : of) steps.push_back(e.clip_graph->steps().position[step_index(i, EvalStep::Kind::Property, schema::PropertyId::Value)]);
      if (!runs->from(steps)) continue;
    }
    const ValuesOver values(e, of);
    ir::Diagnostics later;
    if (before_layout && !values.goes_by_no_layout()) continue;
    if (!evaluator->bakes_available(of, later)) continue;
    const double step = f.axes()->Get(0)->step() * double(kFlicksPerSecond);
    std::vector<std::int64_t> times;
    for (std::int64_t k = 0; times.empty() || times.back() < end; ++k) times.push_back(std::min<std::int64_t>(std::llround(double(k) * step), end));
    const std::vector<double> all = values.at(times);
    FollowedBaked& made = out.emplace_back(FollowedBaked{.node = n, .places = std::uint32_t(times.size())});
    const std::size_t things = f.axes()->size() > 1 ? f.axes()->Get(1)->count() : 1, each = of.size() / things;
    std::size_t from = 0;
    for (const schema::Column* c : *f.columns()) {
      std::vector<float> held;
      held.reserve(things * times.size() * c->width());
      for (std::size_t j = 0; j < things; ++j)
        for (std::size_t i = 0; i < times.size(); ++i)
          for (std::size_t k = 0; k < c->width(); ++k) held.push_back(float(all[i * of.size() + j * each + from + k]));
      from += c->width();
      flatbuffers::FlatBufferBuilder fbb;
      fbb.ForceDefaults(true);
      const auto singles = fbb.CreateVector(held);
      schema::ColumnDataBuilder b(fbb);
      b.add_singles(singles);
      fbb.Finish(b.Finish());
      made.columns.emplace_back(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
    }
  }
  return out;
}

}  // namespace palladion::eval
