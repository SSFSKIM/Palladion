#include <algorithm>

#include "palladion/render/coverage2d/layer_view.h"
#include "palladion/scene/compose.h"

namespace palladion::render::coverage2d {

LayerStack layer_stack(const scene::OverlayStep& step, const StepLayers& layers) {
  LayerStack out;
  const auto refused = [&](const char* why) {
    out.refusal = why;
    return out;
  };
  if (layers.names.empty()) return refused("a step that reads no kept layer");
  if (std::ranges::any_of(step.groups, [](const scene::DrawGroup& g) { return g.clipped || g.isolated(); })) return refused("a step with groups");
  std::vector<Paint> paints;
  std::vector<PlacedPicture> pictures;
  SoftStore none;  // a kept layer's paint asks it nothing
  for (const scene::Draw2* d : step.draws) {
    if (!(d->color[3] * d->opacity > 0) || !scene::composed_shows(*d, step.header)) continue;
    auto view = layers.of(*d);
    if (!view) return refused("a draw that is no kept layer");
    const bool turned = view->place[LAYER_TURNED] != 0;
    const Paint p = paint_picture(*d, {}, 0, 0, {}, none, pictures, false, std::move(view));
    if (p.kind() != PAINT_LAYER) continue;  // it shows nothing in the frame
    if (p.blend() != BLEND_NORMAL) return refused("a layer that does not blend normally");
    out.turned = out.turned || turned;
    paints.push_back(p);
  }
  if (paints.empty()) return refused("a step that shows no kept layer");
  const Paints all(paints, {}, step.base ? std::optional(base_colour(*step.base)) : std::nullopt, nullptr, pictures);
  const size_t rows = paints.size() + (all.base ? 1 : 0);
  const PaintTable table = paint_table(all, rows * PAINT_WORDS);
  out.layers = uint32_t(paints.size()), out.base = all.base ? uint32_t(rows) : 0;
  out.words.reserve(rows * PAINT_WORDS + table.words.size());
  for (const Paint& p : paints) {
    const auto row = paint_row(p, all, table);
    out.words.insert(out.words.end(), row.begin(), row.end());
  }
  if (all.base) out.words.insert(out.words.end(), all.base->begin(), all.base->end()), out.words.resize(rows * PAINT_WORDS);
  out.words.insert(out.words.end(), table.words.begin(), table.words.end());
  return out;
}

}  // namespace palladion::render::coverage2d
