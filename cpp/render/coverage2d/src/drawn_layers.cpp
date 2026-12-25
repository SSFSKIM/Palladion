#include "palladion/render/coverage2d/drawn_layers.h"

#include <algorithm>
#include <stdexcept>

#include "palladion/render/coverage2d/image.h"
#include "palladion/render/coverage2d/maps.h"
#include "palladion/scene/encoder.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/pictures.h"

namespace palladion::render::coverage2d {
namespace {
// More than its passes' rule (bin::Upload::folds) would be no harm, and less a refusal.
bool step_folds(const scene::OverlayStep& s) {
  return s.base || std::ranges::any_of(s.groups, [](const scene::DrawGroup& g) { return g.clipped || g.isolated(); }) ||
         std::ranges::any_of(s.draws, [](const scene::Draw2* d) { return d->paint != scene::PaintKind::Solid || d->edge || d->blend != schema::BlendMode::Normal; });
}
}  // namespace

LayerPicture layer_picture(const scene::OverlayStep& content, const scene::OverlayHeader& to_cells, uint32_t width, uint32_t height, float unit) {
  auto draws = std::make_shared<std::vector<scene::Draw2>>();
  draws->reserve(content.draws.size());
  std::vector<const scene::Draw2*> order;
  for (const scene::Draw2* d : content.draws) {
    if (d->place != scene::Place::Direct) throw std::invalid_argument("coverage2d: a layer's draw that is not in the layer's own space");
    scene::Draw2& own = draws->emplace_back(*d);
    own.placement = maps::widen(d->transform), own.transform = {}, own.place = scene::Place::InView;
    if (own.stroke) own.width_in_view = double(own.stroke->width), own.stroke->width = 0;
    order.push_back(&own);
  }
  const scene::Affine2d& m = to_cells.transform;
  const double k = 1 / double(unit);
  const scene::OverlayHeader header{{k * m[0], -k * m[1], k * m[2], -k * m[3], k * (m[4] - .5 * width), k * (.5 * height - m[5])}, k * to_cells.stroke_scale};
  auto step = scene::make_overlay_step(std::move(order), {draws}, header);
  if (!content.groups.empty()) step = scene::with_groups(std::move(step), content.groups);
  return {std::move(step), width, height, unit};
}

std::shared_ptr<const DrawnLayers> DrawnLayers::make(const std::vector<LayerPicture>& pictures, const CpuResources& resources,
                                                     const std::shared_ptr<LayerCells>& cells, std::span<const ir::Hash> anew) {
  auto out = std::make_shared<DrawnLayers>();
  scene::Encoder e("palladion.coverage2d.drawn-layers.v1");
  e.count(pictures);
  for (const LayerPicture& p : pictures) {
    if (!(p.unit > 0) || !p.step || !p.width || !p.height || p.width > 1u << 16 || p.height > 1u << 16) throw std::invalid_argument("coverage2d: a layer's picture of no size, or too large");
    auto view = std::make_shared<scene::View>();
    view->frame_size = {float(p.width) / p.unit, float(p.height) / p.unit};
    view->hash = scene::view_hash(*view);
    auto frame = std::make_shared<scene::FrameDescription>();
    frame->view = std::move(view), frame->overlay = {p.step};
    Picture& own = out->pictures_.emplace_back();
    own.width = p.width, own.height = p.height, own.tile = out->tiles_;
    if (cells) own.layers = frame_layers(*frame, int(p.width), int(p.height), resources, cells, false, anew, false, p.unit);
    own.frame = own.layers ? own.layers->drawn : std::move(frame);
    if (const StepLayers* read = own.read()) {
      for (const LayerName& n : read->names) {
        const auto at = std::ranges::find(out->names_, n);
        own.reads.push_back(uint32_t(at - out->names_.begin()));
        if (at == out->names_.end()) out->names_.push_back(n);
      }
      for (const auto& c : own.layers->contents)
        if (std::ranges::none_of(out->contents_, [&](const auto& have) { return have->hash == c->hash; })) out->contents_.push_back(c);
    }
    for (ShaderPicture& s : shader_pictures(*p.step, float(p.width) / own.frame->view->frame_size[0], int(p.width), int(p.height), resources))
      if (std::ranges::none_of(out->shaders_, [&](const ShaderPicture& o) { return o.same(s); })) out->shaders_.push_back(std::move(s));
    out->tiles_ += uint64_t((p.width + uint32_t(kTile) - 1) / uint32_t(kTile)) * ((p.height + uint32_t(kTile) - 1) / uint32_t(kTile));
    out->above_ = out->above_ || scene::may_pass_white(*p.step);
    out->folds_ = out->folds_ || out->above_ || step_folds(*p.step);
    e.hash(p.step->hash).u32(p.width).u32(p.height).f32(p.unit);
  }
  if (!anew.empty()) {
    e.count(anew);
    for (const ir::Hash& h : anew) e.hash(h);
  }
  out->hash_ = e.done();
  return out;
}

}  // namespace palladion::render::coverage2d
