#include "layer_stack.h"

#include <algorithm>
#include <stdexcept>

#include "palladion/render/coverage2d/transfer.h"
#include "palladion/scene/compose.h"

namespace palladion::render::coverage2d {
namespace {

constexpr bool takes_one_factor(schema::BlendMode mode) { return mode == schema::BlendMode::Normal || mode == schema::BlendMode::Plus; }

}  // namespace

void cut_step(const std::shared_ptr<const scene::OverlayStep>& step, std::vector<Seen>& seen, bool cut, FrameLayers::Step& out,
              scene::FrameDescription& drawn, std::vector<StepLayers>& read) {
  const scene::OverlayStep& s = *step;
  const size_t n = s.draws.size();
  // By draw: whether it is a layer that can be laid; one of the others; or neither, since it shows nothing.
  enum What : uint8_t { Nothing, Layer, Other };
  std::vector<What> what(n, Nothing);
  size_t bar = 0;  // up to here one of the others takes more than a factor of what lies below
  std::vector<int> set_apart(n + 1), clipped(n + 1);  // changes in how many such groups a draw is in
  uint32_t end = 0;                                   // of the group set apart that no other holds, seen last
  for (const scene::DrawGroup& g : s.groups) {
    if (g.clipped) ++clipped.at(g.first), --clipped.at(g.last);
    if (!g.isolated()) continue;
    if (g.first >= end) {
      end = g.last;
      if (!takes_one_factor(g.blend)) bar = g.last;
    }
    ++set_apart.at(g.first), --set_apart.at(g.last);
  }
  int apart = 0, clips = 0;
  for (size_t i = 0; i < n; ++i) {
    apart += set_apart[i], clips += clipped[i];
    const scene::Draw2& d = *s.draws[i];
    const bool bars = !apart && !takes_one_factor(d.blend);
    if (apart || clips) {  // whatever it shows: it may be a clip
      what[i] = Other;
    } else {
      if (!(d.color[3] * d.opacity > 0) || !scene::composed_shows(d, s.header)) continue;
      const bool layer = seen[i].view && d.blend == schema::BlendMode::Normal;
      if (layer && !seen[i].view->shows()) continue;
      what[i] = layer ? Layer : Other;
    }
    if (bars) bar = std::max(bar, i + 1);
  }
  for (const scene::DrawGroup& g : s.groups)  // a clip holds what blends and what comes after it alike
    if (g.clipped && g.first < bar) bar = std::max<size_t>(bar, g.last);
  // The runs, [first, last): of draws with none between that is laid.
  std::vector<std::pair<size_t, size_t>> runs;
  const auto find = [&] {
    runs.clear();
    bool open = false;
    if (bar) runs.push_back({0, bar}), open = true;
    for (size_t i = bar; i < n; ++i) {
      if (what[i] == Layer) open = false;
      if (what[i] != Other) continue;
      if (!open) runs.push_back({i, i}), open = true;
      runs.back().second = i + 1;
    }
  };
  find();
  if (runs.size() > kMostRuns) bar = runs[runs.size() - kMostRuns].second, find();
  if (!cut || std::find(what.begin() + std::ptrdiff_t(bar), what.end(), Layer) == what.end()) {
    drawn.overlay.push_back(step);
    StepLayers& by = read.emplace_back();
    for (size_t i = 0; i < n; ++i)
      if (seen[i].view) read_by(by, *s.draws[i], seen[i]);
    return;
  }

  auto stack = std::make_shared<LayerStack>();
  size_t next = 0;  // of the runs
  for (size_t i = 0; i < n; ++i) {
    if (next < runs.size() && runs[next].first == i) {
      stack->under.push_back(uint32_t(stack->paints.size()));
      i = runs[next++].second - 1;
    } else if (what[i] == Layer) {
      read_by(out.laid, *s.draws[i], seen[i]);
      stack->turned = stack->turned || seen[i].view->place[LAYER_TURNED] != 0;
      stack->paints.push_back(paint_layer(*s.draws[i], seen[i].view, stack->pictures));
    }
  }
  if (s.base && !bar) stack->base = base_colour(*s.base);

  std::vector<uint32_t> before(n + 1);  // of its run's draws
  for (const auto& [first, last] : runs) {
    std::vector<const scene::Draw2*> draws;
    StepLayers& by = read.emplace_back();
    bool in_view = false;
    for (size_t i = first; i < last; ++i) {
      before[i] = uint32_t(draws.size());
      if (what[i] == Nothing) continue;
      const scene::Draw2& d = *s.draws[i];
      draws.push_back(&d);
      in_view = in_view || d.place == scene::Place::InView;
      if (seen[i].view) read_by(by, d, seen[i]);
    }
    before[last] = uint32_t(draws.size());
    std::vector<scene::DrawGroup> groups;
    for (scene::DrawGroup g : s.groups) {
      if (g.first < first || g.first >= last) continue;
      // One that holds draws of another run too sets nothing apart, and would change nothing.
      if (g.last > last) continue;
      const uint32_t from = before[g.first], to = before[g.last];
      if (from == to) continue;
      g.mask_first = g.mask == scene::MaskKind::None ? 0 : before[g.mask_first], g.first = from, g.last = to;
      groups.push_back(g);
    }
    auto run = scene::make_overlay_step(std::move(draws), {step}, in_view ? s.header : std::nullopt);
    if (!groups.empty()) run = scene::with_groups(std::move(run), std::move(groups));
    if (s.base && bar && first == 0) run = scene::with_base(std::move(run), *s.base);
    drawn.overlay.push_back(std::move(run));
  }

  const Paints all(stack->paints, {}, stack->base, nullptr, stack->pictures);
  const size_t rows = all.size() + (all.base ? 1 : 0);
  const PaintTable table = paint_table(all, rows * PAINT_WORDS);
  stack->words.reserve(rows * PAINT_WORDS + table.words.size());
  for (const Paint& p : all.draws) {
    const auto row = paint_row(p, all, table);
    stack->words.insert(stack->words.end(), row.begin(), row.end());
  }
  if (all.base) stack->words.insert(stack->words.end(), all.base->begin(), all.base->end()), stack->words.resize(rows * PAINT_WORDS);
  stack->words.insert(stack->words.end(), table.words.begin(), table.words.end());
  stack->words.insert(stack->words.end(), stack->under.begin(), stack->under.end());
  out.stack = std::move(stack);
}

// As the kernel does (coverage2d_stack.slang): in binary32, up to where nothing below shows.
Overlay lay(const LayerStack& stack, std::span<const Overlay* const> runs, int width, int height) {
  if (runs.size() != stack.under.size()) throw std::invalid_argument("coverage2d: another step's runs");
  const size_t W = size_t(width);
  Overlay out;
  out.pixels.resize(W * size_t(height)), out.entity.resize(W * size_t(height));  // no one asks for the ids of a kept layer
  for (size_t y = 0; y < size_t(height); ++y)
    for (size_t x = 0; x < W; ++x) {
      std::array<float, 3> color{};
      std::array<float, 4> points{1, 1, 1, 1};  // what the runs let through there
      float left = 1, open = 1;                 // of what is below all so far; of the layers alone
      size_t run = runs.size();
      for (size_t j = stack.paints.size();; --j) {
        if (run && stack.under[run - 1] == j && open > 0) {
          const Y5& pixel = runs[--run]->pixels[y * W + x];
          const auto half = [&](size_t k) { return from_half(uint16_t(pixel[k / 2] >> (16 * (k % 2)))); };
          for (size_t k = 0; k < 3; ++k) color[k] += left * half(k);
          left *= 1.f - half(3);
          for (size_t k = 0; k < 4; ++k) points[k] *= 1.f - half(4 + k);
          if (left == 0 && points == std::array<float, 4>{}) open = 0;
        }
        if (!j || !(open > 0)) break;
        const Paint& p = stack.paints[j - 1];
        const auto v = stack.pictures[p.gradient].layer->at(int(x), int(y));
        const float alpha = v[3] * p.color[3];
        for (size_t k = 0; k < 3; ++k) color[k] += left * (v[p.what & PICTURE_COLOUR ? k : 3] * p.color[k]);
        left *= 1.f - alpha, open *= 1.f - alpha;
      }
      if (stack.base && open > 0) {
        for (size_t k = 0; k < 3; ++k) color[k] += left * (float((*stack.base)[k]) * 0x1p-24f);
        left = open = 0;
      }
      for (float& c : color) c = std::clamp(c, 0.f, 1.f);
      for (float& p : points) p *= open;
      out.pixels[y * W + x] = pack_units({color[0], color[1], color[2], 1.f - left}, points);  // a run's own where nothing else shows
    }
  return out;
}

}  // namespace palladion::render::coverage2d
