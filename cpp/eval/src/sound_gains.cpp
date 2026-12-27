#include "palladion/eval/sound_gains.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "palladion/eval/scene.h"
#include "scene_impl.h"

namespace palladion::eval {

std::vector<std::uint32_t> plan_sound_gains(const schema::ScenePackage& package) {
  std::vector<std::uint32_t> out;
  const auto* sounds = package.composition() ? package.composition()->sounds() : nullptr;
  for (std::uint32_t k = 0; sounds && k < sounds->size(); ++k)
    if (sounds->Get(k)->gain_of() != 0xFFFFFFFFu) out.push_back(k);
  return out;
}

std::optional<std::vector<SoundGainBaked>> bake_sound_gains(const ir::Container& package, const std::vector<std::uint32_t>& sounds,
                                                            ir::Diagnostics& diagnostics) {
  const auto evaluator = SceneEvaluator::create(package, diagnostics);
  if (!evaluator) return std::nullopt;
  const SceneEvaluator::Impl& e = impl_of(*evaluator);
  const auto* clips = package.package()->composition()->sounds();
  const auto* solved = package.package()->baked()->solved();
  const FrameGrid& grid = evaluator->grid();
  constexpr auto value = schema::PropertyId::Value;
  std::vector<SoundGainBaked> out;
  for (const std::uint32_t k : sounds) {
    const schema::SoundClip& c = *clips->Get(k);
    const auto instant = [&](std::uint32_t interval, bool at_end, std::int64_t offset) {
      const auto* at = solved->Get(interval);
      return grid.frame_start(at_end ? at->end() : at->start()) + offset;
    };
    const std::int64_t begins = instant(c.interval(), c.at_end(), c.offset()) + c.delay();
    std::int64_t first = std::clamp<std::int64_t>(grid.frame_at(begins), 0, evaluator->duration()), last = evaluator->duration();
    if (const auto* u = c.until()) last = std::clamp(grid.frame_at(instant(u->interval(), u->at_end(), u->offset())) + 1, first, last);

    std::vector<std::uint32_t> steps;
    if (e.clip_graph) {
      steps = e.steps_of({e.clip_graph->steps().position[step_index(c.gain_of(), EvalStep::Kind::Property, value)]});
    } else {  // nothing in the package waits for anything
      for (std::uint32_t s = 0; s < e.order.size(); ++s)
        if (e.order[s].node == c.gain_of() && e.order[s].kind == EvalStep::Kind::Property && e.order[s].property == value) steps.push_back(s);
    }
    SoundGainBaked& made = out.emplace_back(SoundGainBaked{k, first, {}});
    for (std::int64_t f = first; f <= last; ++f) {
      const double db = e.run_at(grid.frame_start(f), {}, steps)->nodes[c.gain_of()][value][0];
      if (!(db <= kMostGainDb)) {
        char said[96];
        std::snprintf(said, sizeof said, "%g at %.6g s", db, FrameGrid::seconds(grid.frame_start(f)));
        diagnostics.add(ir::code("SOUND_INVALID"), "sound " + std::to_string(k) + (c.name() ? " \"" + c.name()->str() + "\"" : "") +
                                                       ": its gain is " + said + ", and a gain is a number of decibels up to 40");
        return std::nullopt;
      }
      made.factors.push_back(db > kSilenceDb ? float(std::pow(10, db / 20)) : 0.f);
    }
    while (made.factors.size() > 1 && made.factors.back() == made.factors[made.factors.size() - 2]) made.factors.pop_back();
  }
  return out;
}

}  // namespace palladion::eval
