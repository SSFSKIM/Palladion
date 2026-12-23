#include "layer_stack.h"

#include <algorithm>
#include <bit>

#include "palladion/render/coverage2d/transfer.h"
#include "palladion/scene/compose.h"

namespace palladion::render::coverage2d {
namespace {

constexpr bool takes_one_factor(schema::BlendMode mode) { return mode == schema::BlendMode::Normal || mode == schema::BlendMode::Plus; }

uint32_t fixed(float v) { return (std::bit_cast<uint32_t>(v + 1.f) - 0x3f800000u) << 1; }  // [0, 1] to 2^-24

}  // namespace

std::shared_ptr<const LayerStack> layer_stack(const std::shared_ptr<const scene::OverlayStep>& step, const StepLayers& layers) {
  if (layers.names.empty()) return nullptr;
  const scene::OverlayStep& s = *step;
  auto out = std::make_shared<LayerStack>();
  // By draw: whether it is a layer that can lie so; one of the others; or neither, since it shows nothing.
  enum What : uint8_t { Nothing, Layer, Other };
  std::vector<What> what(s.draws.size(), Nothing);
  std::vector<Paint> paints(s.draws.size());
  bool below = false;  // one of the others takes more than a factor of what lies below
  std::vector<int> set_apart(s.draws.size() + 1), clipped(s.draws.size() + 1);  // changes in how many such groups a draw is in
  std::vector<uint32_t> open;                                                    // where the ones around end that are isolated
  for (const scene::DrawGroup& g : s.groups) {
    while (!open.empty() && open.back() <= g.first) open.pop_back();
    if (g.clipped) ++clipped.at(g.first), --clipped.at(g.last);
    if (!g.isolated()) continue;
    below = below || (open.empty() && !takes_one_factor(g.blend));
    ++set_apart.at(g.first), --set_apart.at(g.last);
    open.push_back(g.last);
  }
  SoftStore none;  // a kept layer's paint asks it nothing
  int apart = 0, clips = 0;
  for (size_t i = 0; i < s.draws.size(); ++i) {
    const scene::Draw2& d = *s.draws[i];
    apart += set_apart[i], clips += clipped[i];
    if (apart || clips) {  // whatever it shows: it may be a clip
      what[i] = Other;
      below = below || (!apart && !takes_one_factor(d.blend));
      continue;
    }
    if (!(d.color[3] * d.opacity > 0) || !scene::composed_shows(d, s.header)) continue;
    if (auto view = layers.of(d); view && d.blend == schema::BlendMode::Normal) {
      const bool turned = view->place[LAYER_TURNED] != 0;
      paints[i] = paint_picture(d, {}, 0, 0, {}, none, out->pictures, false, std::move(view));
      if (paints[i].kind() == PAINT_LAYER) what[i] = Layer, out->turned = out->turned || turned;
      continue;
    }
    what[i] = Other;
    below = below || !takes_one_factor(d.blend);
  }
  size_t from = 0, to = s.draws.size();
  if (std::ranges::count(what, Other)) {
    while (what[from] != Other) ++from;
    while (what[to - 1] != Other) --to;
    if (below) from = 0;
    out->drawn = true;
  } else {
    from = to;
  }
  std::vector<uint32_t> before(s.draws.size() + 1);  // of the draws, those that stay
  auto rest = std::make_shared<std::vector<const scene::Draw2*>>();
  for (size_t i = 0; i < s.draws.size(); ++i) {
    before[i] = uint32_t(rest->size());
    if (from <= i && i < to) rest->push_back(s.draws[i]);
    else if (what[i] == Layer) out->paints.push_back(paints[i]), out->under += i < from;
  }
  before.back() = uint32_t(rest->size());
  if (out->paints.empty()) return nullptr;
  auto others = std::make_shared<scene::OverlayStep>(s);
  if (out->under) {
    if (s.base) out->base = base_colour(*s.base);
    others->base.reset();
  }
  others->groups.clear();
  if (out->drawn)
    for (scene::DrawGroup g : s.groups) {
      const uint32_t first = before.at(g.first), last = before.at(g.last);
      if (first == last) continue;  // of layers and what shows nothing
      g.mask_first = before.at(std::min<size_t>(g.mask_first, s.draws.size())), g.first = first, g.last = last;
      others->groups.push_back(g);
    }
  others->draws = *rest;
  others->blocks = {rest, step};
  out->rest = std::move(others);

  const Paints all(out->paints, {}, out->base, nullptr, out->pictures);
  const size_t rows = all.size() + (all.base ? 1 : 0);
  const PaintTable table = paint_table(all, rows * PAINT_WORDS);
  out->words.reserve(rows * PAINT_WORDS + table.words.size());
  for (const Paint& p : all.draws) {
    const auto row = paint_row(p, all, table);
    out->words.insert(out->words.end(), row.begin(), row.end());
  }
  if (all.base) out->words.insert(out->words.end(), all.base->begin(), all.base->end()), out->words.resize(rows * PAINT_WORDS);
  out->words.insert(out->words.end(), table.words.begin(), table.words.end());
  return out;
}

// As the kernel does (coverage2d_stack.slang): in binary32, up to where nothing below shows.
void lay(const LayerStack& stack, int width, int height, Overlay& out) {
  constexpr uint32_t kNobody = UINT32_MAX;
  const size_t W = size_t(width);
  for (size_t y = 0; y < size_t(height); ++y)
    for (size_t x = 0; x < W; ++x) {
      Y5& pixel = out.pixels[y * W + x];
      std::array<float, 3> color{};
      std::array<float, 4> points{1, 1, 1, 1};  // what the drawn ones let through there
      float left = 1, open = 1;                 // of what is below all so far; of the layers alone
      uint32_t entity = kNobody;
      const auto over = [&](size_t from, size_t to) {
        for (size_t j = from; j-- > to && open > 0;) {
          const Paint& p = stack.paints[j];
          const auto v = stack.pictures[p.gradient].layer->at(int(x), int(y));
          const float alpha = v[3] * p.color[3];
          if (alpha == 0) continue;
          if (entity == kNobody) entity = p.entity;
          for (size_t k = 0; k < 3; ++k) color[k] += left * (v[p.what & PICTURE_COLOUR ? k : 3] * p.color[k]);
          left *= 1.f - alpha, open *= 1.f - alpha;
        }
      };
      over(stack.paints.size(), stack.under);
      if (stack.drawn && open > 0) {
        const auto half = [&](size_t k) { return from_half(uint16_t(pixel[k / 2] >> (16 * (k % 2)))); };
        for (size_t k = 0; k < 3; ++k) color[k] += left * half(k);
        left *= 1.f - half(3);
        for (size_t k = 0; k < 4; ++k) points[k] = 1.f - half(4 + k);
        if (entity == kNobody && out.entity[y * W + x]) entity = out.entity[y * W + x];
        if (left == 0 && points == std::array<float, 4>{}) open = 0;
      }
      over(stack.under, 0);
      if (stack.base && open > 0) {
        for (size_t k = 0; k < 3; ++k) color[k] += left * (float((*stack.base)[k]) * 0x1p-24f);
        left = open = 0;
      }
      C4 c;
      for (size_t k = 0; k < 3; ++k) c[k] = fixed(std::clamp(color[k], 0.f, 1.f));
      c[3] = fixed(1.f - left);
      for (float& p : points) p *= open;
      pixel = pack(c, points);
      out.entity[y * W + x] = entity == kNobody ? 0 : entity;
    }
}

}  // namespace palladion::render::coverage2d
