#include "palladion/render/coverage2d/layer_view.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <numbers>
#include <stdexcept>

#include "layer_stack.h"
#include "layer_words.h"
#include "palladion/render/coverage2d/maps.h"
#include "palladion/render/coverage2d/transfer.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/scene/compose.h"
#include "palladion/scene/pictures.h"

namespace palladion::render::coverage2d {

float layer_cells(double rest, double zoom, bool fine) {
  if (!(rest > 0 && zoom > 0 && std::isfinite(rest) && std::isfinite(zoom))) throw std::invalid_argument("coverage2d: a layer without a size");
  const int step = int(std::ceil(2 * std::log2(zoom) - 1e-6)) + (fine ? 2 : 1);  // the slack: a zoom of a step is that step
  return float(rest * std::ldexp(step & 1 ? 1.4142135623730951 : 1., step >> 1));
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

LayerPlace layer_window(const LayerPlace& p, const TileRange& in) {
  const int64_t x0 = std::max<int64_t>(p.x, in[0]), y0 = std::max<int64_t>(p.y, in[1]), x1 = std::min(int64_t(p.x) + p.across, in[2]), y1 = std::min(int64_t(p.y) + p.down, in[3]);
  LayerPlace out = p;
  if (x0 >= x1 || y0 >= y1) return out.across = out.down = 0, out;
  out.x = int32_t(x0), out.y = int32_t(y0), out.across = uint32_t(x1 - x0), out.down = uint32_t(y1 - y0);
  out.skip_x += uint32_t(x0 - p.x), out.skip_y += uint32_t(y0 - p.y);
  return out;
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
constexpr int32_t kFit[3][LAYER_PITCH] = {{LAYER_FIT_0}, {LAYER_FIT_8}, {LAYER_FIT_16}};
// What the values at 0, 8 and 16 count at cell x, of 128.
constexpr std::array<int32_t, 3> parabola(int32_t x) { return {(x - 8) * (x - 16), 2 * x * (16 - x), x * (x - 8)}; }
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

namespace {
using Bytes = std::array<int32_t, 4>;
Bytes unpacked(uint32_t c) { return {int32_t(c & 255), int32_t(c >> 8 & 255), int32_t(c >> 16 & 255), int32_t(c >> 24)}; }
uint32_t block_cell(uint32_t block, uint32_t k) {  // of its sixteen, its place in the tile
  return std::min<uint32_t>(4 * (block / LAYER_BLOCKS) + k / 4, LAYER_PITCH - 1) * LAYER_PITCH + std::min<uint32_t>(4 * (block % LAYER_BLOCKS) + k % 4, LAYER_PITCH - 1);
}
// A block's cells by two of them, and how far they lie off, as coverage2d_pack.slang's `paired`, in its operations and their order.
int32_t paired(uint32_t block, std::span<const uint32_t> all, const std::array<uint16_t, 4>& span, std::array<uint32_t, 4>& words) {
  using Four = std::array<float, 4>;
  constexpr float kDown = 1.f / 16777216.f;
  const auto along = [](const Four& a, const Four& b) { return ((a[0] * b[0] + a[1] * b[1]) + a[2] * b[2]) + a[3] * b[3]; };
  std::array<uint32_t, 16> cells;
  std::array<Four, 16> d;
  Bytes mean{};
  for (uint32_t k = 0; k < 16; ++k) {
    cells[k] = all[block_cell(block, k)];
    for (size_t c = 0; c < 4; ++c) mean[c] += unpacked(cells[k])[c] * span[c];
  }
  std::array<Four, 4> m{};
  for (size_t k = 0; k < 16; ++k) {
    for (size_t c = 0; c < 4; ++c) d[k][c] = float(unpacked(cells[k])[c] * span[c] - (mean[c] >> 4)) * kDown;
    for (size_t c = 0; c < 4; ++c) for (size_t e = 0; e < 4; ++e) m[c][e] += d[k][c] * d[k][e];
  }
  size_t of = 0;
  for (size_t c = 1; c < 4; ++c) if (m[c][c] > m[of][of]) of = c;
  const Four axis{along(m[0], m[of]), along(m[1], m[of]), along(m[2], m[of]), along(m[3], m[of])};
  size_t lo = 0, hi = 0;
  float low = along(d[0], axis), high = low;
  for (size_t k = 1; k < 16; ++k) {
    const float p = along(d[k], axis);
    if (p < low) low = p, lo = k;
    if (p > high) high = p, hi = k;
  }
  const uint32_t first = std::max(cells[lo], cells[hi]), last = std::min(cells[lo], cells[hi]);
  const auto off = [&](uint32_t c) {
    Four out;
    for (size_t i = 0; i < 4; ++i) out[i] = float((unpacked(c)[i] - unpacked(first)[i]) * span[i]) * kDown;
    return out;
  };
  const Four way = off(last);
  const float per = first == last ? 0.f : over(along(way, way));
  words = {first, last, 0, 0};
  int32_t far = 0;
  for (uint32_t k = 0; k < 16; ++k) {
    const auto at = uint32_t(std::clamp(along(off(cells[k]), way) * per, 0.f, 1.f) * 15.f + .5f);
    words[2 + k / 8] |= at << (4 * (k % 8));
    const Bytes got = unpacked(layer_between(first, last, at)), its = unpacked(cells[k]);
    for (size_t i = 0; i < 4; ++i) far = std::max(far, std::abs(got[i] - its[i]) * span[i]);
  }
  return far;
}
}  // namespace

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
    // In whole numbers, as the pack pass: from the least, a row's three, then the nine; and back, to an eighth, then all.
    std::array<std::array<int32_t, 4>, 9> nine;
    const auto smooth = [&] {
      constexpr int32_t kHalf = 1 << (LAYER_FIT_BITS - 1);
      for (size_t i = 0; i < 4; ++i) {
        int32_t rows[P][3], of[3][3];
        for (int y = 0; y < P; ++y)
          for (int a = 0; a < 3; ++a) {
            int32_t sum = 0;
            for (int x = 0; x < P; ++x) sum += kFit[a][x] * int32_t(own[size_t(y) * P + size_t(x)][i] - least[i]);
            rows[y][a] = (sum + kHalf) >> LAYER_FIT_BITS;
          }
        for (int b = 0; b < 3; ++b)
          for (int a = 0; a < 3; ++a) {
            int32_t sum = 0;
            for (int y = 0; y < P; ++y) sum += kFit[b][y] * rows[y][a];
            nine[size_t(3 * b + a)][i] = std::clamp((sum + kHalf) >> LAYER_FIT_BITS, -int32_t(least[i]), 0xffff - int32_t(least[i]));
            of[b][a] = nine[size_t(3 * b + a)][i];
          }
        for (int x = -B; x < T + B; ++x) {
          const auto wx = parabola(x);
          int32_t at_x[3];
          for (int b = 0; b < 3; ++b) at_x[b] = (wx[0] * of[b][0] + wx[1] * of[b][1] + wx[2] * of[b][2] + 4) >> 3;
          for (int y = -B; y < T + B; ++y) {
            const auto wy = parabola(y);
            const int32_t v = wy[0] * at_x[0] + wy[1] * at_x[1] + wy[2] * at_x[2] - (int32_t(inside(x, y)[i] - least[i]) << 11);
            if (std::abs(v) > LAYER_CURVE << 11) return false;
          }
        }
      }
      return true;
    };
    const uint32_t kind = std::ranges::all_of(span, [](uint16_t s) { return s <= LAYER_NEAR; }) ? LAYER_ONE : smooth() ? LAYER_EIGHTH : LAYER_PAIRS;
    out[t] = kind | (least[3] == 0xffff ? LAYER_OPAQUE : 0) | uint32_t(out.size()) << 4;
    if (kind == LAYER_ONE) put(inside(8, 8));
    else if (kind == LAYER_EIGHTH) {
      for (const auto& n : nine) {
        std::array<uint16_t, 4> c;
        for (size_t i = 0; i < 4; ++i) c[i] = uint16_t(n[i] + least[i]);
        put(c);
      }
    } else {
      for (size_t i = 0; i < 4; ++i) {  // from a whole 255th on, and a whole number of steps to each, so that 8-bit colours stay themselves
        least[i] = uint16_t(least[i] - least[i] % 257u);
        const uint32_t steps = 65535u / std::max(uint32_t(most[i]) - least[i], 1u);
        span[i] = uint16_t((65535u + steps / 2) / steps);
      }
      put(least), put(span);
      std::vector<uint32_t> steps;
      for (const auto& c : own) {
        uint32_t w = 0;
        for (size_t i = 0; i < 4; ++i) w |= (uint32_t(c[i] - least[i]) * 510 + span[i]) / (2u * span[i]) << (8 * i);
        steps.push_back(w);
      }
      std::array<std::array<uint32_t, 4>, LAYER_BLOCKS * LAYER_BLOCKS> blocks;
      std::vector<std::array<int32_t, 2>> off;  // the blocks that keep their cells: those that are off most
      for (int32_t b = 0; b < int32_t(blocks.size()); ++b)
        if (const int32_t far = paired(uint32_t(b), steps, span, blocks[size_t(b)]); far > LAYER_PAIR_OFF * 255) off.push_back({-far, b});
      std::ranges::sort(off);
      off.resize(std::min<size_t>(off.size(), LAYER_MOST_CELLS));
      std::ranges::sort(off, {}, [](const auto& o) { return o[1]; });
      for (size_t i = 0; i < off.size(); ++i) blocks[size_t(off[i][1])] = {0, LAYER_PAIRS_WORDS - 4 + LAYER_CELLS_WORDS * uint32_t(i), 0, 0};
      for (const auto& b : blocks) out.insert(out.end(), b.begin(), b.end());
      for (const auto& [far, b] : off) for (uint32_t k = 0; k < LAYER_CELLS_WORDS; ++k) out.push_back(steps[block_cell(uint32_t(b), k)]);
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

  Box box(const ir::Hash& name, const auto& make) {
    constexpr size_t kMost = 4096;
    const auto keep = [&](Box box) {  // a copy: what it was found in may go here
      if (boxes.size() >= kMost) before = std::exchange(boxes, {});
      boxes.insert_or_assign(name, box);
      return box;
    };
    {
      std::lock_guard lock(mutex);
      if (const auto it = boxes.find(name); it != boxes.end()) return it->second;
      if (const auto it = before.find(name); it != before.end()) return keep(it->second);
    }
    const Box made = make();
    std::lock_guard lock(mutex);
    return keep(made);
  }
};
LayerCells::LayerCells(size_t bytes) : impl_(std::make_unique<Impl>()) { impl_->limit = bytes; }
LayerCells::~LayerCells() = default;

std::optional<std::array<double, 4>> LayerCells::box(const scene::PictureContent& content, const CpuResources& resources) {
  return impl_->box(content.hash, [&] { return content_box(content, resources); });
}

std::optional<std::array<double, 4>> LayerCells::box(const scene::OverlayStep& content, const CpuResources& resources) {
  return impl_->box(content.hash, [&] {
    scene::PictureContent own;
    own.draws.reserve(content.draws.size()), own.groups = content.groups;
    for (const scene::Draw2* d : content.draws) {
      if (d->place != scene::Place::Direct) throw std::invalid_argument("coverage2d: a layer's draw that is not in the layer's own space");
      own.draws.push_back(*d);
    }
    return content_box(own, resources);
  });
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

namespace {
// What the frame shows of a content that `m` takes to pixels. No view: `m` is none that a layer is read through. Which part
// of a node's layers each part is (Part::product) is not set. `fine`: layer_cells.
Seen seen_content(const std::shared_ptr<const scene::PictureContent>& content, const std::array<double, 6>& m, double rest, bool fine, int width, int height,
                  const CpuResources& resources, const std::shared_ptr<LayerCells>& cells) {
  using namespace maps;
  const auto box = cells->box(*content, resources);
  if (!box) return {std::make_shared<LayerView>(size_t(0)), {}};
  const auto back = inverse(m);
  const double scale = std::hypot(m[0], m[1]), other = std::hypot(m[2], m[3]);
  if (!back || !scene::reads_kept(m)) return {};
  const bool even = std::fabs(scale - other) <= 1e-3 * scale;
  const double both = std::sqrt(scale * other);
  const std::array<double, 2> size{even ? both : scale, even ? both : other};
  // Turned: more than .003 of a cell at a pixel's corner.
  const bool turned = std::min(std::fabs(m[0]), std::fabs(m[1])) > 1e-3 * scale;
  const std::array<float, 2> k{layer_cells(rest, size[0] / rest, fine), layer_cells(rest, size[1] / rest, fine)};
  const Affine2d to_cells = after({k[0], 0, 0, -double(k[1]), 0, 0}, *back);  // a pixel's place in cells
  const Box seen = mapped(to_cells, {0, 0, double(width), double(height)});
  constexpr double kPart = LAYER_TILE * LAYER_PART;
  // The parts that a pixel's middle can lie in and that show anything.
  PartRange range{INT64_MAX, INT64_MAX, INT64_MIN, INT64_MIN};
  if (!std::ranges::all_of(seen, [](double v) { return std::fabs(v) < 0x1p40; })) return {};
  const PartRange in{int64_t(std::floor(seen[0] / kPart)), int64_t(std::floor(seen[1] / kPart)), int64_t(std::floor(seen[2] / kPart)), int64_t(std::floor(seen[3] / kPart))};
  std::vector<std::array<int32_t, 2>> shown;
  const Box at = widened(mapped(m, *box), 2, 2);
  // Whole tiles of the frame, at whose edges nothing shows: so a tile that shows it is covered by it alone.
  const auto whole = [](double v, bool up, int size) { return kTile * int(std::clamp(up ? std::ceil(v / kTile) : std::floor(v / kTile), 0., std::ceil(double(size) / kTile))); };
  const std::array<int, 4> reach{whole(at[0], false, width), whole(at[1], false, height), whole(at[2], true, width), whole(at[3], true, height)};
  try {
    if (reach[0] < reach[2] && reach[1] < reach[3]) shown = layer_parts(*box, k, in);
  } catch (const std::invalid_argument&) {
    return {};  // past its grid: only what the frame shows of it is drawn
  }
  for (const auto& p : shown)
    range = {std::min<int64_t>(range[0], p[0]), std::min<int64_t>(range[1], p[1]), std::max<int64_t>(range[2], p[0]), std::max<int64_t>(range[3], p[1])};
  const uint32_t across = shown.empty() ? 0 : uint32_t(range[2] - range[0] + 1), down = shown.empty() ? 0 : uint32_t(range[3] - range[1] + 1);
  Seen out;
  auto view = std::make_shared<LayerView>(size_t(across) * down);
  view->cells = k;
  if (!shown.empty()) {
    view->first = {int32_t(range[0]), int32_t(range[1])};
    for (const auto& [x, y] : shown) {
      const size_t which = size_t(y - range[1]) * across + size_t(x - range[0]);
      out.names.push_back({uint32_t(which), {content->hash, k, x, y}});
      LayerView::Part& part = view->parts[which];
      part.at = *layer_place(*box, k, x, y);
      part.x = int32_t(part.at.x - range[0] * LAYER_PART), part.y = int32_t(part.at.y - range[1] * LAYER_PART);
    }
    auto& w = view->place;
    const auto put = [&](size_t at, double v) { w[at] = std::bit_cast<uint32_t>(float(std::fabs(v) < 0x1p-60 ? 0 : v)); };
    const Affine2d& t = to_cells;
    const double least = fine ? 2 : std::numbers::sqrt2;  // the ladder's slack is less
    const std::array<double, 2> across_{double(k[0]) / size[0], double(k[1]) / size[1]};
    const std::array<double, 2> r{std::max(least, across_[0]), std::max(least, across_[1])};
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
  }
  // A cell more on each side than the pixels' middles, which the reader finds in binary32.
  out.need = {int64_t(std::floor((seen[0] - 1) / LAYER_TILE)), int64_t(std::floor((seen[1] - 1) / LAYER_TILE)),
              int64_t(std::floor((seen[2] + 1) / LAYER_TILE)) + 1, int64_t(std::floor((seen[3] + 1) / LAYER_TILE)) + 1};
  out.view = std::move(view);
  return out;
}

// The words of a window of a part, from the part's.
std::shared_ptr<const LayerWords> window_words(const LayerWords& all, const LayerPlace& part, const LayerPlace& window) {
  auto out = std::make_shared<LayerWords>(window.first());
  const uint32_t dx = uint32_t(window.x - part.x), dy = uint32_t(window.y - part.y);
  for (uint32_t y = 0; y < window.down; ++y)
    for (uint32_t x = 0; x < window.across; ++x) {
      const uint32_t word = all[(y + dy) * part.across + x + dx], kind = word & 7;
      if (kind == LAYER_EMPTY) continue;
      (*out)[y * window.across + x] = (word & 15) | uint32_t(out->size()) << 4;
      const auto from = all.begin() + (word >> 4);
      out->insert(out->end(), from, from + layer_tile_words(word, &*from));
    }
  return out;
}
// The views read windows of their parts: of each what any draw of the frame reads.
void open_windows(std::vector<std::vector<Seen>>& all, std::vector<std::pair<LayerName, LayerPlace>>& windows) {
  std::vector<std::pair<LayerPlace, TileRange>> need;  // by window: the part and the tiles
  std::map<std::tuple<ir::Hash, std::array<float, 2>, int32_t, int32_t>, size_t> known;
  std::vector<size_t> window;  // of each name, in the order of the walk
  for (auto& step : all)
    for (Seen& s : step)
      for (const auto& [part, name] : s.names) {
        const auto [it, fresh] = known.try_emplace({name.content, name.cells, name.x, name.y}, windows.size());
        window.push_back(it->second);
        if (fresh) windows.push_back({name, {}}), need.push_back({s.view->parts[part].at, s.need});
        TileRange& r = need[it->second].second;
        r = {std::min(r[0], s.need[0]), std::min(r[1], s.need[1]), std::max(r[2], s.need[2]), std::max(r[3], s.need[3])};
      }
  for (size_t i = 0; i < windows.size(); ++i) windows[i].second = layer_window(need[i].first, need[i].second);
  auto next = window.begin();
  for (auto& step : all)
    for (Seen& s : step) {
      if (s.names.empty()) continue;
      std::vector<std::array<LayerPlace, 2>> of(s.view->parts.size());  // the part and its window
      for (size_t i = 0; i < of.size(); ++i) of[i][0] = s.view->parts[i].at;
      for (const auto& [part, name] : s.names) {
        const size_t at = *next++;
        LayerView::Part& p = s.view->parts[part];
        p.x += windows[at].second.x - p.at.x, p.y += windows[at].second.y - p.at.y;
        p.at = of[part][1] = windows[at].second;
      }
      s.view->words = [whole = std::move(s.view->words), of = std::move(of)](uint32_t part) { return window_words(*whole(part), of[part][0], of[part][1]); };
    }
}

// Of a step's draws those that are read, by draw; nothing at all for a step that shows no kept picture.
std::vector<Seen> seen_layers(const scene::FrameDescription& frame, size_t step, int width, int height, const CpuResources& resources,
                              const std::shared_ptr<LayerCells>& cells, std::span<const ir::Hash> drawn, float unit) {
  const bool fine = unit > 0 || fine_frame(width, height);  // a layer's own picture may be of any size, in any frame
  using namespace maps;
  std::vector<Seen> out;
  const scene::OverlayStep& s = *frame.overlay.at(step);
  if (s.over_scene) return out;
  if (!(unit > 0)) unit = float(width) / frame.view->frame_size[0];
  for (size_t i = 0; i < s.draws.size(); ++i) {
    const scene::Draw2* d = s.draws[i];
    if (!d->picture || d->rest || !d->picture->soft || !(d->picture->kept > 0) || !(d->color[3] * d->opacity > 0) || !scene::composed_shows(*d, s.header)) continue;
    const scene::PictureUse& use = *d->picture;
    const auto& content = use.soft->content;
    if (std::ranges::find(drawn, content->hash) != drawn.end()) continue;
    const Affine2d m = after(to_pixels(*d, s.header, unit, width, height, aside_of(*frame.view, unit)), use.place);  // the content's space, y up, to pixels
    if (out.empty()) out.resize(s.draws.size());
    if (cells->box(*content, resources)) out[i] = seen_content(content, m, double(use.kept) * double(unit), fine, width, height, resources, cells);
  }
  return out;
}
}  // namespace

static void number_parts(std::vector<LayerName>& names, Seen& seen) {
  for (const auto& [part, name] : seen.names) {
    const auto at = std::ranges::find(names, name);
    seen.view->parts[part].product = uint32_t(at - names.begin());
    if (at == names.end()) names.push_back(name);
  }
}
void read_by(StepLayers& node, const scene::Draw2& d, Seen& seen) {
  number_parts(node.names, seen);
  node.views.push_back({&d, seen.view});
}
std::shared_ptr<const LayerView> StepLayers::lay(const std::shared_ptr<const scene::PictureContent>& content, const std::array<double, 6>& m, double rest, bool fine,
                                                 int width, int height, const CpuResources& resources, const std::shared_ptr<LayerCells>& cells) {
  Seen seen = seen_content(content, m, rest, fine, width, height, resources, cells);
  if (seen.view) number_parts(names, seen);
  return seen.view;
}

std::shared_ptr<const FrameLayers> frame_layers(const scene::FrameDescription& frame, int width, int height, const CpuResources& resources,
                                                const std::shared_ptr<LayerCells>& cells, bool cut, std::span<const ir::Hash> anew, bool windows, float unit) {
  if (frame.keeps_none) return nullptr;
  std::vector<std::vector<Seen>> all;
  for (size_t k = 0; k < frame.overlay.size(); ++k)
    all.push_back(frame.overlay[k] ? seen_layers(frame, k, width, height, resources, cells, anew, unit) : std::vector<Seen>{});
  if (std::ranges::none_of(all, [](const auto& step) { return std::ranges::any_of(step, [](const Seen& s) { return s.view != nullptr; }); })) return nullptr;
  auto out = std::make_shared<FrameLayers>();
  auto drawn = std::make_shared<scene::FrameDescription>(frame);
  drawn->overlay.clear();
  if (windows) open_windows(all, out->windows);
  for (size_t k = 0; k < frame.overlay.size(); ++k) {
    const auto& step = frame.overlay[k];
    FrameLayers::Step& of = out->steps.emplace_back();
    of.first = uint32_t(drawn->overlay.size());
    auto& seen = all[k];
    if (std::ranges::any_of(seen, [](const Seen& s) { return s.view != nullptr; })) {
      for (size_t i = 0; i < seen.size(); ++i)
        if (const scene::Draw2& d = *step->draws[i]; !seen[i].names.empty())
          if (std::ranges::none_of(out->contents, [&](const auto& have) { return have->hash == d.picture->soft->content->hash; })) out->contents.push_back(d.picture->soft->content);
      cut_step(step, seen, cut && !step->above, of, *drawn, out->read);
    } else {
      drawn->overlay.push_back(step), out->read.emplace_back();
    }
    of.runs = uint32_t(drawn->overlay.size()) - of.first;
  }
  out->drawn = std::move(drawn);
  return out;
}

size_t FrameLayers::parts() const {
  size_t n = 0;
  for (const StepLayers& s : read) n += s.names.size();
  for (const Step& s : steps) n += s.laid.names.size();
  return n;
}

}  // namespace palladion::render::coverage2d
