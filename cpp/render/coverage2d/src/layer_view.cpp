#include "palladion/render/coverage2d/layer_view.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>

#include "layer_stack.h"
#include "maps.h"
#include "palladion/render/coverage2d/transfer.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/scene/compose.h"

namespace palladion::render::coverage2d {

float layer_cells(double rest, double zoom) {
  if (!(rest > 0 && zoom > 0 && std::isfinite(rest) && std::isfinite(zoom))) throw std::invalid_argument("coverage2d: a layer without a size");
  const int step = int(std::ceil(2 * std::log2(zoom) - 1e-6));  // the slack: a zoom of a step is that step
  return float(2 * rest * std::ldexp(step & 1 ? 1.4142135623730951 : 1., step >> 1));
}

namespace {
struct Tiles {
  int64_t x0, y0, x1, y1;  // by the layer's grid
};
Tiles tiles_of(const std::array<double, 4>& box, std::array<float, 2> cells) {
  // A pixel reads the tile its middle lies in, and its half and a cell's slope reach these cells further.
  const double k = double(cells[0]) / LAYER_TILE, l = double(cells[1]) / LAYER_TILE, out = double(LAYER_BORDER) / LAYER_TILE;
  const Tiles t{int64_t(std::floor(box[0] * k - out)), int64_t(std::floor(-box[3] * l - out)), int64_t(std::ceil(box[2] * k + out)),
                int64_t(std::ceil(-box[1] * l + out))};
  if (std::max({std::abs(t.x0), std::abs(t.y0), std::abs(t.x1), std::abs(t.y1)}) > int64_t(1) << 26)
    throw std::invalid_argument("coverage2d: a layer too large for its grid");
  return t;
}
int64_t below(int64_t v, int64_t d) { return v >= 0 ? v / d : -((-v + d - 1) / d); }
}  // namespace

std::optional<LayerPlace> layer_place(const std::array<double, 4>& box, std::array<float, 2> cells, int x, int y) {
  const Tiles t = tiles_of(box, cells);
  const int64_t px = int64_t(x) * LAYER_PART, py = int64_t(y) * LAYER_PART;
  const int64_t x0 = std::max(t.x0, px), y0 = std::max(t.y0, py), x1 = std::min(t.x1, px + LAYER_PART), y1 = std::min(t.y1, py + LAYER_PART);
  if (x0 >= x1 || y0 >= y1) return std::nullopt;
  LayerPlace p;
  p.x = int32_t(x0), p.y = int32_t(y0), p.across = uint32_t(x1 - x0), p.down = uint32_t(y1 - y0);
  p.skip_x = t.x0 < x0, p.skip_y = t.y0 < y0;
  p.drawn_across = p.across + p.skip_x + (t.x1 > x1), p.drawn_down = p.down + p.skip_y + (t.y1 > y1);
  return p;
}

std::vector<std::array<int32_t, 2>> layer_parts(const std::array<double, 4>& box, std::array<float, 2> cells, const PartRange& in) {
  const Tiles t = tiles_of(box, cells);
  std::vector<std::array<int32_t, 2>> out;
  for (int64_t y = std::max(below(t.y0, LAYER_PART), in[1]); y * LAYER_PART < t.y1 && y <= in[3]; ++y)
    for (int64_t x = std::max(below(t.x0, LAYER_PART), in[0]); x * LAYER_PART < t.x1 && x <= in[2]; ++x) out.push_back({int32_t(x), int32_t(y)});
  return out;
}

CellsJob layer_job(std::shared_ptr<const scene::PictureContent> content, std::array<float, 2> cells, const LayerPlace& p) {
  return {std::move(content), {double(cells[0]), 0, 0, -double(cells[1]), -double(LAYER_TILE) * (p.x - int32_t(p.skip_x)), -double(LAYER_TILE) * (p.y - int32_t(p.skip_y))},
          LAYER_TILE * p.drawn_across, LAYER_TILE * p.drawn_down, {true, false, 0}, {}, {}};
}

namespace {
// What the values at 0, 1 and 2 count at x.
std::array<float, 3> parabola(float x) { return {(.5f * (x - 1.f)) * (x - 2.f), x * (2.f - x), (.5f * x) * (x - 1.f)}; }
}  // namespace

// As the front passes leave them, whose overlay holds halves: a cell is 65535 times a half.
Cells drawn_cells(const CellsJob& job, const CpuResources& resources, SoftStore& soft) {
  const CpuFrame frame(cells_frame(job, resources), int(job.width), int(job.height), resources, tier0::kFlattenTolerance, Keys::Skip, nullptr, nullptr, &soft);
  CpuExecutor by;
  const Overlay all = frame.sizes(0, by).finish();
  Cells out;
  out.width = job.width, out.height = job.height, out.colour = true;
  out.words.resize(size_t(out.pitch()) * out.height);
  const auto wide = [](uint32_t two, int at) { return uint32_t(std::clamp(from_half(uint16_t(two >> at)), 0.f, 1.f) * 65535.f + .5f) << at; };
  for (size_t y = 0; y < out.height; ++y)
    for (size_t x = 0; x < out.width; ++x) {
      const Y5& p = all.pixels[y * out.width + x];
      for (size_t k = 0; k < 2; ++k) out.words[y * out.pitch() + 2 * x + k] = wide(p[k], 0) | wide(p[k], 16);
    }
  return out;
}

LayerWords pack_layer(const Cells& cells, const LayerPlace& at) {
  constexpr int B = LAYER_BORDER, P = LAYER_PITCH, T = LAYER_TILE;
  if (!cells.colour || cells.width != T * at.drawn_across || cells.height != T * at.drawn_down) throw std::invalid_argument("coverage2d: another part's cells");
  LayerWords out(at.first());
  std::vector<std::array<uint16_t, 4>> own(size_t(P) * P);
  for (uint32_t t = 0; t < at.tiles(); ++t) {
    const int x0 = int(t % at.across + at.skip_x) * T - B, y0 = int(t / at.across + at.skip_y) * T - B;
    std::array<uint16_t, 4> least, most{};
    least.fill(0xffff);
    for (int y = 0; y < P; ++y)
      for (int x = 0; x < P; ++x) {
        const int u = x0 + x, v = y0 + y;
        auto& c = own[size_t(y) * P + size_t(x)] = {};
        if (u >= 0 && v >= 0 && u < int(cells.width) && v < int(cells.height)) std::memcpy(c.data(), &cells.words[size_t(v) * cells.pitch() + 2 * size_t(u)], 8);
        for (size_t i = 0; i < 4; ++i) least[i] = std::min(least[i], c[i]), most[i] = std::max(most[i], c[i]);
      }
    const auto inside = [&](int x, int y) { return own[size_t(y + B) * P + size_t(x + B)]; };
    const auto put = [&](const std::array<uint16_t, 4>& c) { out.push_back(uint32_t(c[0]) | uint32_t(c[1]) << 16), out.push_back(uint32_t(c[2]) | uint32_t(c[3]) << 16); };
    if (most == std::array<uint16_t, 4>{}) continue;
    std::array<uint16_t, 4> span;
    for (size_t i = 0; i < 4; ++i) span[i] = uint16_t(most[i] - least[i]);
    const auto smooth = [&] {
      for (int y = -B; y < T + B; ++y)
        for (int x = -B; x < T + B; ++x) {
          const auto wx = parabola(float(x) / 8.f), wy = parabola(float(y) / 8.f);
          for (size_t i = 0; i < 4; ++i) {
            float v = 0;
            for (size_t b = 0; b < 3; ++b)
              for (size_t a = 0; a < 3; ++a) v += (wx[a] * wy[b]) * float(inside(8 * int(a), 8 * int(b))[i]);
            if (std::fabs(v - float(inside(x, y)[i])) > float(LAYER_CURVE)) return false;
          }
        }
      return true;
    };
    const uint32_t kind = std::ranges::all_of(span, [](uint16_t s) { return s <= LAYER_NEAR; }) ? LAYER_ONE : smooth() ? LAYER_EIGHTH : LAYER_FULL;
    out[t] = kind | (least[3] == 0xffff ? LAYER_OPAQUE : 0) | uint32_t(out.size()) << 4;
    if (kind == LAYER_ONE) put(inside(8, 8));
    else if (kind == LAYER_EIGHTH) {
      for (int k = 0; k < 9; ++k) put(inside(8 * (k % 3), 8 * (k / 3)));
    } else {
      put(least), put(span);
      for (const auto& c : own) {
        uint32_t w = 0;
        for (size_t i = 0; i < 4; ++i) {
          const uint32_t of = std::max<uint16_t>(span[i], 1);
          w |= (uint32_t(c[i] - least[i]) * 510 + of) / (2 * of) << (8 * i);
        }
        out.push_back(w);
      }
    }
    while (out.size() % 4) out.push_back(0);
  }
  return out;
}

struct LayerCells::Impl {
  using Name = std::array<uint32_t, 12>;
  static Name of(const LayerName& n) {
    Name out;
    static_assert(sizeof n.content == 32);
    std::memcpy(out.data(), &n.content, 32);
    for (size_t i = 0; i < 2; ++i) out[8 + i] = std::bit_cast<uint32_t>(n.cells[i]);
    out[10] = uint32_t(n.x), out[11] = uint32_t(n.y);
    return out;
  }
  using Box = std::optional<std::array<double, 4>>;
  struct Made {
    std::once_flag once;
    std::shared_ptr<const LayerWords> words;
  };
  size_t limit, held = 0;
  std::mutex mutex;
  std::map<ir::Hash, Box> boxes, before;
  std::map<Name, std::shared_ptr<Made>> made;
  SoftStore soft;
};
LayerCells::LayerCells(size_t bytes) : impl_(std::make_unique<Impl>()) { impl_->limit = bytes; }
LayerCells::~LayerCells() = default;

std::optional<std::array<double, 4>> LayerCells::box(const scene::PictureContent& content, const CpuResources& resources) {
  constexpr size_t kMost = 4096;
  const auto keep = [&](Impl::Box box) {  // a copy: what it was found in may go here
    if (impl_->boxes.size() >= kMost) impl_->before = std::exchange(impl_->boxes, {});
    impl_->boxes.insert_or_assign(content.hash, box);
    return box;
  };
  {
    std::lock_guard lock(impl_->mutex);
    if (const auto it = impl_->boxes.find(content.hash); it != impl_->boxes.end()) return it->second;
    if (const auto it = impl_->before.find(content.hash); it != impl_->before.end()) return keep(it->second);
  }
  const auto made = content_box(content, resources);
  std::lock_guard lock(impl_->mutex);
  return keep(made);
}

std::shared_ptr<const LayerWords> LayerCells::words(const LayerName& name, const std::shared_ptr<const scene::PictureContent>& content, const CpuResources& resources) {
  std::shared_ptr<Impl::Made> entry;
  {
    std::lock_guard lock(impl_->mutex);
    auto& at = impl_->made[Impl::of(name)];
    if (!at) at = std::make_shared<Impl::Made>();
    entry = at;
  }
  std::call_once(entry->once, [&] {
    const auto all = box(*content, resources);
    const auto place = all ? layer_place(*all, name.cells, name.x, name.y) : std::nullopt;
    if (!place) throw std::invalid_argument("coverage2d: a part of a layer that shows nothing");
    entry->words = std::make_shared<const LayerWords>(pack_layer(drawn_cells(layer_job(content, name.cells, *place), resources, impl_->soft), *place));
    std::lock_guard lock(impl_->mutex);
    impl_->held += entry->words->size() * 4;
    if (impl_->held <= impl_->limit) return;
    impl_->made.clear(), impl_->held = 0;  // all but this one, which its askers hold
  });
  return entry->words;
}

std::shared_ptr<const LayerView> StepLayers::of(const scene::Draw2& d) const {
  for (const auto& [draw, view] : views)
    if (draw == &d) return view;
  return nullptr;
}

std::shared_ptr<const LayerView> StepLayers::lay(const std::shared_ptr<const scene::PictureContent>& content, const scene::Affine2d& m, double rest,
                                                 int width, int height, const CpuResources& resources, const std::shared_ptr<LayerCells>& cells) {
  using namespace maps;
  const auto box = cells->box(*content, resources);
  if (!box) return std::make_shared<LayerView>(size_t(0));
  const auto back = inverse(m);
  const double scale = std::hypot(m[0], m[1]), other = std::hypot(m[2], m[3]);
  constexpr double kEven = 1e-3;
  if (!back || std::fabs(m[0] * m[2] + m[1] * m[3]) > kEven * scale * other) return nullptr;
  const bool even = std::fabs(scale - other) <= kEven * scale;
  const double both = std::sqrt(scale * other);
  const std::array<double, 2> size{even ? both : scale, even ? both : other};
  const std::array<float, 2> k{layer_cells(rest, size[0] / rest), layer_cells(rest, size[1] / rest)};
  const Affine2d to_cells = after({k[0], 0, 0, -double(k[1]), 0, 0}, *back);  // a pixel's place in cells
  // Turned: more than .003 of a cell at a pixel's corner.
  const bool turned = std::min(std::fabs(m[0]), std::fabs(m[1])) > 1e-3 * scale;
  if (turned && !even) return nullptr;
  const Box seen = mapped(to_cells, {0, 0, double(width), double(height)});
  constexpr double kPart = LAYER_TILE * LAYER_PART;
  // The parts that a pixel's middle can lie in and that show anything.
  PartRange range{INT64_MAX, INT64_MAX, INT64_MIN, INT64_MIN};
  if (!std::ranges::all_of(seen, [](double v) { return std::fabs(v) < 0x1p40; })) return nullptr;
  const PartRange in{int64_t(std::floor(seen[0] / kPart)), int64_t(std::floor(seen[1] / kPart)), int64_t(std::floor(seen[2] / kPart)), int64_t(std::floor(seen[3] / kPart))};
  std::vector<std::array<int32_t, 2>> shown;
  const Box at = widened(mapped(m, *box), 2, 2);
  // Whole tiles of the frame, at whose edges nothing shows: so a tile that shows it is covered by it alone.
  const auto whole = [](double v, bool up, int size) { return kTile * int(std::clamp(up ? std::ceil(v / kTile) : std::floor(v / kTile), 0., std::ceil(double(size) / kTile))); };
  const std::array<int, 4> reach{whole(at[0], false, width), whole(at[1], false, height), whole(at[2], true, width), whole(at[3], true, height)};
  try {
    if (reach[0] < reach[2] && reach[1] < reach[3]) shown = layer_parts(*box, k, in);
  } catch (const std::invalid_argument&) {
    return nullptr;  // past its grid: only what the frame shows of it is drawn
  }
  for (const auto& p : shown)
    range = {std::min<int64_t>(range[0], p[0]), std::min<int64_t>(range[1], p[1]), std::max<int64_t>(range[2], p[0]), std::max<int64_t>(range[3], p[1])};
  const uint32_t across = shown.empty() ? 0 : uint32_t(range[2] - range[0] + 1), down = shown.empty() ? 0 : uint32_t(range[3] - range[1] + 1);
  auto view = std::make_shared<LayerView>(size_t(across) * down);
  view->cells = k;
  if (!shown.empty()) {
    view->first = {int32_t(range[0]), int32_t(range[1])};
    for (const auto& [x, y] : shown) {
      const LayerName name{content->hash, k, x, y};
      const auto at = std::ranges::find(names, name);
      LayerView::Part& part = view->parts[size_t(y - range[1]) * across + size_t(x - range[0])];
      part.product = uint32_t(at - names.begin());
      if (at == names.end()) names.push_back(name);
      part.at = *layer_place(*box, k, x, y);
      part.x = int32_t(part.at.x - range[0] * LAYER_PART), part.y = int32_t(part.at.y - range[1] * LAYER_PART);
    }
    auto& w = view->place;
    const auto put = [&](size_t at, double v) { w[at] = std::bit_cast<uint32_t>(float(std::fabs(v) < 0x1p-60 ? 0 : v)); };
    const Affine2d& t = to_cells;
    const std::array<double, 2> r{std::max(2., double(k[0]) / size[0]), std::max(2., double(k[1]) / size[1])};
    for (size_t i = 0; i < 2; ++i) {
      put(LAYER_TURN + i, t[i]), put(LAYER_TURN + 2 + i, t[i + 2]);
      put(LAYER_FROM + i, .5 * (t[i] + t[i + 2]) + t[i + 4] - double(range[i]) * kPart);
    }
    const double c = t[0] / r[0], n = t[1] / r[0], wide = (.5 * r[0] + 1.5) * (std::fabs(c) + std::fabs(n));
    put(LAYER_WIDE, r[0]), put(LAYER_PER, 1 / r[0]), put(LAYER_AXES, c), put(LAYER_AXES + 1, n);
    put(LAYER_REACH, turned ? wide : r[1]), put(LAYER_REACH + 1, turned ? wide : 1 / r[1]);
    w[LAYER_ACROSS] = across, w[LAYER_ACROSS + 1] = down, w[LAYER_TURNED] = turned;
    view->reach = reach;
    view->words = [cells, content, k, resources, across, x0 = int32_t(range[0]), y0 = int32_t(range[1])](uint32_t part) {
      return cells->words({content->hash, k, x0 + int32_t(part % across), y0 + int32_t(part / across)}, content, resources);
    };
    if (std::ranges::none_of(contents, [&](const auto& have) { return have->hash == content->hash; })) contents.push_back(content);
  }
  return view;
}

StepLayers step_layers(const scene::FrameDescription& frame, size_t step, int width, int height, const CpuResources& resources,
                       const std::shared_ptr<LayerCells>& cells) {
  using namespace maps;
  StepLayers out;
  const scene::OverlayStep& s = *frame.overlay.at(step);
  if (s.over_scene) return out;
  const float unit = float(width) / frame.view->frame_size[0];
  for (const scene::Draw2* d : s.draws) {
    if (!d->picture || !d->picture->soft || !(d->picture->kept > 0) || !(d->color[3] * d->opacity > 0) || !scene::composed_shows(*d, s.header)) continue;
    const scene::PictureUse& use = *d->picture;
    const auto& content = use.soft->content;
    const Affine2d m = after(to_pixels(*d, s.header, unit, width, height), use.place);  // the content's space, y up, to pixels
    auto view = out.lay(content, m, double(use.kept) * double(unit), width, height, resources, cells);
    if (view && !(view->parts.empty() && !cells->box(*content, resources))) out.views.push_back({d, std::move(view)});
  }
  out.stack = layer_stack(frame.overlay[step], out);
  return out;
}

std::shared_ptr<const std::vector<StepLayers>> frame_layers(const scene::FrameDescription& frame, int width, int height, const CpuResources& resources,
                                                            const std::shared_ptr<LayerCells>& cells) {
  std::vector<StepLayers> out;
  for (size_t k = 0; k < frame.overlay.size(); ++k) out.push_back(step_layers(frame, k, width, height, resources, cells));
  if (std::ranges::all_of(out, [](const auto& s) { return s.views.empty(); })) return nullptr;
  return std::make_shared<const std::vector<StepLayers>>(std::move(out));
}

std::vector<std::shared_ptr<const scene::PictureContent>> contents_of(std::span<const StepLayers> steps) {
  std::vector<std::shared_ptr<const scene::PictureContent>> out;
  for (const auto& s : steps)
    for (const auto& c : s.contents)
      if (std::ranges::none_of(out, [&](const auto& have) { return have->hash == c->hash; })) out.push_back(c);
  return out;
}

}  // namespace palladion::render::coverage2d
