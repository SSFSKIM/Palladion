#include "palladion/render/coverage2d/soft.h"

#if defined(__x86_64__)
#include <immintrin.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <list>
#include <stdexcept>
#include <tuple>

#include "palladion/ir/soft_reach.h"
#include "palladion/render/coverage2d/grid.h"
#include "palladion/render/coverage2d/paint_tiles.h"
#include "palladion/render/coverage2d/layer_read.h"
#include "palladion/render/coverage2d/layer_view.h"
#include "palladion/render/coverage2d/outline.h"
#include "palladion/render/tier0/fixed.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/scene/compose.h"
#include "palladion/scene/encoder.h"
#include "palladion/scene/hashes.h"
#include "palladion/render/coverage2d/maps.h"
#include "palladion/scene/rest.h"
#include "form.h"
#include "wide.h"
#include "sheet.h"
#include "path_input.h"

namespace palladion::render::coverage2d {
namespace {

using namespace maps;

thread_local std::array<double, 3> spent{};
class Spend {
 public:
  explicit Spend(size_t on) : on_(on) {}
  ~Spend() { spent[on_] += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - at_).count(); }

 private:
  size_t on_;
  std::chrono::steady_clock::time_point at_ = std::chrono::steady_clock::now();
};

constexpr double kEmptyAround = 3;  // cells of 0 around a kept picture, so that a read past its edge is one of nothing
uint32_t real(double v) { return std::bit_cast<uint32_t>(float(v)); }
double near_whole(double v) { return std::fabs(v - std::round(v)) < 1. / 512 ? std::round(v) : v; }
uint32_t whole(double v) { return uint32_t(std::floor(v * 65536 + .5)); }

// exp(-n^2 / 2 s^2), s solved for so that their variance is exactly `variance`: the centre's weight, then one side's.
std::vector<double> bell(double variance, double reach) {
  if (!(variance > 1e-9)) return {1};
  const int R = std::max(1, int(std::ceil(reach * std::sqrt(variance))));
  if (R > 4096) throw std::invalid_argument("coverage2d: a blur of zero width along one axis and of more than 1365 pixels along the other");
  const auto sums = [&](double s) {  // the weights', their variance, and how that grows with s
    double all = 1, square = 0, fourth = 0;
    const double by = 1 / (s * s);
    for (int n = 1; n <= R; ++n) {
      const double n2 = double(n) * n, w = 2 * std::exp(-.5 * n2 * by);
      all += w, square += w * n2, fourth += w * n2 * n2;
    }
    const double v = square / all;
    return std::array{all, v, (fourth / all - v * v) * by / s};
  };
  // Newton's steps, kept between two bounds.
  double low = 1e-3, high = 10 * std::sqrt(variance) + 1, s = std::max(std::sqrt(variance), .3);
  for (int k = 0; k < 80; ++k) {
    const auto [all, v, slope] = sums(s);
    (v < variance ? low : high) = s;
    const double next = s + (variance - v) / slope, to = next > low && next < high ? next : (low + high) / 2;
    if (std::fabs(to - s) <= 1e-14 * s) break;
    s = to;
  }
  const double all = sums(s)[0];
  std::vector<double> out;
  for (int n = 0; n <= R; ++n) out.push_back(std::exp(-.5 * n * n / (s * s)) / all);
  return out;
}

// A pass along a line that steps by one along one axis and by `slope` along the other, between two cells there. What is
// rounded is the sum from the middle outward, of both sides at once, so no tap is negative and they add up to one.
std::vector<Tap> pass(const std::vector<double>& side, bool down, double slope) {
  std::vector<Tap> out;
  const auto put = [&](int along, int aside, uint32_t weight) {
    if (weight) out.push_back(down ? Tap{aside, along, weight} : Tap{along, aside, weight});
  };
  const int R = int(side.size()) - 1;
  double sum = side[0];
  uint32_t half = uint32_t(std::floor(sum * 32768 + .5));  // of the sum so far, rounded
  put(0, 0, 2 * half);
  for (int n = 1; n <= R; ++n) {
    sum += 2 * side[size_t(n)];
    const uint32_t upto = n == R ? 32768 : std::clamp(uint32_t(std::floor(sum * 32768 + .5)), half, 32768u), w = upto - half;
    half = upto;
    const double at = n * slope, floor = std::floor(at);
    const uint32_t second = uint32_t(std::floor(w * (at - floor) + .5));
    const int aside = int(floor);
    put(n, aside, w - second), put(n, aside + 1, second);
    put(-n, -aside, w - second), put(-n, -aside - 1, second);
  }
  if (out.size() == 1) out.clear();
  return out;
}

// The pass of a kept picture, three cells wide less what the spline adds to it; `whole`: with that.
const std::vector<Tap>& kept_pass(bool down, bool whole) {
  constexpr std::array<uint32_t, ir::kSoftTaps + 1> side{8874, 8379, 7049, 5285, 3531, 2102, 1116, 528, 222, 83, 28, 8};
  static const auto all = [&] {
    std::array<std::vector<Tap>, 4> t;
    for (int n = -ir::kSoftTaps; n <= ir::kSoftTaps; ++n)
      t[0].push_back({n, 0, side[size_t(std::abs(n))]}), t[1].push_back({0, n, side[size_t(std::abs(n))]});
    const auto line = bell(ir::kSoftCells * ir::kSoftCells, double(ir::kSoftTaps) / ir::kSoftCells);
    t[2] = pass(line, false, 0), t[3] = pass(line, true, 0);
    return t;
  }();
  return all[size_t(down) + 2 * size_t(whole)];
}

double variance_of(std::span<const Tap> taps, bool y) {
  double sum = 0;
  for (const Tap& t : taps) sum += double(t.weight) * (y ? t.y : t.x) * (y ? t.y : t.x);
  return sum / 65536;
}
// Every third cell about a middle that lies between two, whose variance is exactly this; empty: more than CellsJob::kMostPairs.
std::vector<Tap> thirds(double variance, bool down) {
  const auto at = [](size_t n) { return 1.5 + 3 * double(n); };
  const size_t N = size_t(std::max(1., std::ceil((double(ir::kSoftTaps) / ir::kSoftCells * std::sqrt(variance) - 1.5) / 3) + 1));
  if (N > CellsJob::kMostPairs) return {};
  double low = 1e-3, high = 10 * std::sqrt(variance) + 1, s = std::sqrt(variance), all = 0;
  for (int k = 0; k < 80 && high - low > 1e-13 * high; ++k) {
    double square = 0;
    all = 0;
    for (size_t n = 0; n < N; ++n) {
      const double w = std::exp(-.5 * at(n) * at(n) / (s * s));
      all += w, square += w * at(n) * at(n);
    }
    (square / all < variance ? low : high) = s;
    s = .5 * (low + high);
  }
  std::vector<Tap> out;
  double sum = 0;
  uint32_t half = 0;
  for (size_t n = 0; n < N; ++n) {
    sum += std::exp(-.5 * at(n) * at(n) / (s * s)) / all;
    const uint32_t upto = n + 1 == N ? 32768 : std::clamp(uint32_t(std::floor(sum * 32768 + .5)), half, 32768u), w = upto - half;
    half = upto;
    for (const int i : {1 + 3 * int(n), -2 - 3 * int(n)}) out.push_back(down ? Tap{0, i, w} : Tap{i, 0, w});
  }
  return out;
}

int reach_of(std::span<const Tap> taps, bool y) {
  int r = 0;
  for (const Tap& t : taps) r = std::max(r, std::abs(y ? t.y : t.x));
  return r;
}

// One row of a pass: out[i] is the mean of from[k][i] by the weights, two by two in a word of `pairs`. Both are cells
// less 32768, so that the products are of signed sixteen bits: a pass's weights add up to one.
using RowPass = void (*)(const int16_t* const* from, const uint32_t* pairs, size_t taps, size_t n, int16_t* out);
void row_plain(const int16_t* const* from, const uint32_t* pairs, size_t taps, size_t n, int16_t* out) {
  constexpr size_t kAtOnce = 64;
  for (size_t i = 0; i < n; i += kAtOnce) {
    const size_t m = std::min(kAtOnce, n - i);
    int32_t sums[kAtOnce];
    std::fill_n(sums, kAtOnce, 32768);
    for (size_t k = 0; k < taps; ++k) {
      const int16_t w = int16_t(pairs[k / 2] >> (16 * (k & 1)));
      const int16_t* at = from[k] + i;
      for (size_t j = 0; j < m; ++j) sums[j] += int32_t(at[j]) * w;
    }
    for (size_t j = 0; j < m; ++j) out[i + j] = int16_t(sums[j] >> 16);
  }
}
#if defined(__x86_64__)
template <size_t Rows>  // sixteen values each
__attribute__((target("avx2"))) inline void columns_avx2(const int16_t* const* from, const uint32_t* pairs, size_t taps, size_t i, int16_t* out) {
  __m256i low[Rows], high[Rows];
  for (size_t r = 0; r < Rows; ++r) low[r] = high[r] = _mm256_set1_epi32(32768);
  for (size_t k = 0; k < taps; k += 2) {
    const __m256i w = _mm256_set1_epi32(int(pairs[k / 2]));
    for (size_t r = 0; r < Rows; ++r) {
      const __m256i a = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(from[k] + i + 16 * r));
      const __m256i b = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(from[k + 1] + i + 16 * r));
      low[r] = _mm256_add_epi32(low[r], _mm256_madd_epi16(_mm256_unpacklo_epi16(a, b), w));
      high[r] = _mm256_add_epi32(high[r], _mm256_madd_epi16(_mm256_unpackhi_epi16(a, b), w));
    }
  }
  for (size_t r = 0; r < Rows; ++r) {
    const __m256i mean = _mm256_packs_epi32(_mm256_srai_epi32(low[r], 16), _mm256_srai_epi32(high[r], 16));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(out + i + 16 * r), mean);
  }
}
__attribute__((target("avx2"))) void row_avx2(const int16_t* const* from, const uint32_t* pairs, size_t taps, size_t n, int16_t* out) {
  size_t i = 0;
  for (; i + 48 <= n; i += 48) columns_avx2<3>(from, pairs, taps, i, out);
  for (; i < n; i += 16) columns_avx2<1>(from, pairs, taps, i, out);
}
#endif
RowPass row_pass() {
#if defined(__x86_64__)
  static const bool avx2 = __builtin_cpu_supports("avx2");
  if (avx2) return row_avx2;
#endif
  return row_plain;
}

// A pass's cells less 32768, by channels, with zeros around them: `beside` channels on each side of a row, and one more
// row. Of each row, from its first channel that may not be zero to its last. Kept by its thread from picture to picture.
struct Around {
  static constexpr int64_t kOver = 16;  // how far a row's pass may read and write past its end
  int64_t beside = 0, wide = 0, rows = 0;
  std::vector<int16_t> space;
  std::vector<std::array<int64_t, 2>> filled;
  void start(int64_t width, int64_t height, int64_t reach) {
    beside = reach, wide = reach + width + std::max(reach, kOver) + kOver, rows = height;
    space.assign(size_t(wide * (height + 1)), int16_t(-32768));
    filled.assign(size_t(height), {0, 0});
  }
  int16_t* row(int64_t y) { return space.data() + (y >= 0 && y < rows ? y : rows) * wide + beside; }
};

// One pass over `from`, whose surround covers its reach, each row to the place that `to(y, first)` gives for
// its channels from `first` on, with kOver to spare; then `made(y, first, last)`.
template <class To, class Made>
void run_pass(Around& from, int64_t width, int64_t each, std::span<const Tap> taps, To&& to, Made&& made) {
  std::vector<Tap> parts;  // of weights below 2^15, an even count
  for (Tap t : taps) {
    for (; t.weight > 32767; t.weight -= 32767) parts.push_back({t.x, t.y, 32767});
    parts.push_back(t);
  }
  if (parts.size() & 1) parts.push_back({0, 0, 0});
  std::vector<uint32_t> pairs(parts.size() / 2);
  for (size_t k = 0; k < parts.size(); ++k) pairs[k / 2] |= parts[k].weight << (16 * (k & 1));
  std::vector<const int16_t*> rows(parts.size());
  const RowPass pass = row_pass();
  for (int64_t y = 0; y < from.rows; ++y) {
    int64_t first = width, last = 0;
    for (const Tap& t : taps)
      if (const int64_t v = y + t.y; v >= 0 && v < from.rows && from.filled[size_t(v)][0] < from.filled[size_t(v)][1])
        first = std::min(first, from.filled[size_t(v)][0] - t.x * each), last = std::max(last, from.filled[size_t(v)][1] - t.x * each);
    first = std::max<int64_t>(first, 0), last = std::min(last, width);
    if (first >= last) continue;
    for (size_t k = 0; k < parts.size(); ++k) rows[k] = from.row(y + parts[k].y) + parts[k].x * each + first;
    pass(rows.data(), pairs.data(), rows.size(), size_t(last - first), to(y, first));
    made(y, first, last);
  }
}

}  // namespace

std::vector<Tap> bell_pass(double variance, bool down, double slope) { return pass(bell(variance, 3), down, slope); }


void SoftTimes::reset() { spent = {}; }
std::array<double, 3> SoftTimes::read() { return spent; }

std::optional<Box> draw_box(const scene::Draw2& d, const CpuResources& resources) {
  const Affine2d m = widen(d.transform);
  if (d.geometry.kind == scene::GeometryRef::Kind::Whole) {
    if (!d.picture || !d.picture->soft) return std::nullopt;  // nothing shows an image without a shape
    const auto& soft = *d.picture->soft;
    const auto inner = content_box(*soft.content, resources);
    if (!inner) return std::nullopt;
    return mapped(after(m, d.picture->place), widened(*inner, ir::kSoftReach * soft.sigma[0], ir::kSoftReach * soft.sigma[1]));
  }
  Box b{INFINITY, INFINITY, -INFINITY, -INFINITY};
  const auto over = [&](double x, double y) {
    const double u = m[0] * x + m[2] * y + m[4], v = m[1] * x + m[3] * y + m[5];
    b = {std::min(b[0], u), std::min(b[1], v), std::max(b[2], u), std::max(b[3], v)};
  };
  double widest = 1;  // a stroke's, as a share of its width
  if (d.geometry.path) {
    for (const auto& p : d.geometry.path->points) over(p[0], p[1]);
    for (const float w : d.geometry.path->widths) widest = std::max(widest, double(w));
  } else if (const auto* data = resource_data(resources, d.geometry.hash); data && data->points()) {
    for (uint32_t k = 0; k + 1 < data->points()->size(); k += 2) over(double(data->points()->Get(k)), double(data->points()->Get(k + 1)));
    if (data->widths())
      for (const float w : *data->widths()) widest = std::max(widest, double(w));
  }
  if (!(b[0] <= b[2] && b[1] <= b[3])) return std::nullopt;
  if (d.stroke) {
    const double miter = d.stroke->join == schema::LineJoin::Miter ? std::max(1.f, d.stroke->miter_limit) : 1;
    const double out = .5 * double(d.stroke->width) * widest * std::max(miter, d.stroke->cap == schema::LineCap::Square ? 1.4142136 : 1.);
    b = widened(b, out, out);
  }
  if (d.edge) {
    double most = d.edge->places.empty() ? 1 : 0;
    for (const auto& p : d.edge->places) most = std::max(most, p.softness);
    const double out = .5 * std::max(d.edge->softness, 0.) * most * std::sqrt(std::fabs(m[0] * m[3] - m[1] * m[2]));
    b = widened(b, out, out);
  }
  return b;
}

std::optional<Box> content_box(const scene::PictureContent& content, const CpuResources& resources) {
  std::optional<Box> all;
  std::vector<float> shown(content.draws.size(), 1);
  std::vector<std::pair<double,Box>> extents;
  const auto include = [&](size_t i, Box b) {
    if (!content.direct) join(all,b);
    else extents.emplace_back(double(shown[i]) * content.draws[i].color[3] * content.draws[i].opacity,b);
  };
  for (const auto& g : content.groups) {  // neither a clip nor a mask shows anything
    if (content.direct && g.opacity != 1)
      for (size_t i=g.first; i<g.last; ++i) shown[i] *= g.opacity;
    if (g.clipped) shown[g.first] = 0;
    if (g.mask != scene::MaskKind::None) std::fill(shown.begin() + g.mask_first, shown.begin() + g.last, uint8_t(0));
  }
  for (size_t i = 0; i < content.draws.size(); ++i) {
    const auto& d = content.draws[i];
    if (!shown[i] || !(d.color[3] * d.opacity > 0)) continue;
    if (const auto b = draw_box(d, resources)) include(i, *b);
  }
  // A vanishing, distant part must not change a light's resolution or
  // contact width in the last frame of a fade. Average the bounds of
  // alpha cuts over the lowest code, relative to this picture's peak so
  // fading a whole picture scales its light without shrinking the sheet.
  if (!extents.empty()) {
    std::ranges::sort(extents, [](const auto& a,const auto& b) { return a.first>b.first; });
    std::optional<Box> support;
    Box weighted{};
    double previous=1;
    for (size_t i=0; i<extents.size(); ++i) {
      join(support,extents[i].second);
      const double a=i+1==extents.size()?0:std::min(1.,255.*extents[i+1].first/extents[0].first);
      const double next=a*a*(3-2*a);
      for (size_t j=0;j<4;++j) weighted[j]+=(*support)[j]*(previous-next);
      previous=next;
    }
    all=weighted;
  }
  if (all && !std::ranges::all_of(*all, [](double v) { return std::isfinite(v); })) throw std::invalid_argument("coverage2d: a blurred content without bounds");
  return all;
}

ir::Hash CellsJob::name() const {
  scene::Encoder e("palladion.coverage2d.cells.v2");
  e.hash(content->hash).raw(to.data(), sizeof to).u32(width).u32(height);
  e.u32(uint32_t(mean.colour) | uint32_t(mean.linear) << 1 | uint32_t(kept) << 2 | uint32_t(bool(points)) << 3).u32(mean.encoded);
  const auto add = [&](const std::vector<Tap>& taps) {
    static_assert(sizeof(Tap) == 12);
    e.u32(uint32_t(taps.size())).raw(taps.data(), taps.size() * sizeof(Tap));
  };
  add(along), add(across);
  if (points) add(points->along), add(points->across), e.u32(points->sharp);
  if (keep_linear) e.u8(1);
  if (sharper) e.hash(sharper->name()).u32(halved).u32(uint32_t(shift[0])).u32(uint32_t(shift[1]));
  return e.done();
}

Cells blurred(Cells cells, std::span<const Tap> along, std::span<const Tap> across) {
  if (along.empty()) std::swap(along, across);
  if (along.empty()) return cells;
  const Spend spend(2);
  // By halves of the words: a colour's are two pairs of channels a cell, an alpha's are cells.
  static_assert(std::endian::native == std::endian::little);
  const int64_t each = cells.colour ? 4 : 1, W = cells.width * each, H = cells.height, row = int64_t(cells.pitch()) * 2;
  auto* own = reinterpret_cast<uint16_t*>(cells.words.data());
  thread_local Around first, second;
  thread_local std::vector<int16_t> line;
  first.start(W, H, reach_of(along, false) * each);
  for (int64_t y = 0; y < H; ++y) {
    const uint16_t* at = own + y * row;
    int64_t a = 0, b = W;
    while (a < b && !at[a]) ++a;
    while (b > a && !at[b - 1]) --b;
    first.filled[size_t(y)] = {a, b};
    int16_t* copy = first.row(y);
    for (int64_t i = a; i < b; ++i) copy[i] = int16_t(at[i] ^ 0x8000);
  }
  Around* last = &first;
  if (!across.empty()) {
    second.start(W, H, reach_of(across, false) * each);
    run_pass(first, W, each, along, [&](int64_t y, int64_t a) { return second.row(y) + a; },
             [&](int64_t y, int64_t a, int64_t b) {
               second.filled[size_t(y)] = {a, b};
               std::fill_n(second.row(y) + b, Around::kOver, int16_t(-32768));
             });
    last = &second, along = across;
  }
  line.resize(size_t(W + Around::kOver));
  std::ranges::fill(cells.words, 0u);
  run_pass(*last, W, each, along, [&](int64_t, int64_t) { return line.data(); },
           [&](int64_t y, int64_t a, int64_t b) {
             for (int64_t i = a; i < b; ++i) own[y * row + i] = uint16_t(line[size_t(i - a)] ^ 0x8000);
           });
  for (Around* a : {&first, &second})
    if (a->space.capacity() > size_t(1) << 24) a->space = {};
  return cells;
}

Cells softened(const Cells& from, const CellsJob& job) {
  const Spend spend(2);
  static_assert(std::endian::native == std::endian::little);
  Cells out;
  out.width = job.width, out.height = job.height, out.colour = from.colour;
  out.words.resize(size_t(out.pitch()) * out.height);
  const int64_t each = from.colour ? 4 : 1, W = out.width, row = int64_t(from.pitch()) * 2, half = int64_t(1) << (job.halved - 1);
  const auto* cells = reinterpret_cast<const uint16_t*>(from.words.data());
  auto* to = reinterpret_cast<uint16_t*>(out.words.data());
  std::vector<uint16_t> mid(size_t(W * each) * from.height);
  std::vector<uint8_t> any(from.height);  // rows with something
  for (int64_t y = 0; y < from.height; ++y) {
    const uint16_t* at = cells + y * row;
    any[size_t(y)] = std::any_of(at, at + from.width * each, [](uint16_t v) { return v != 0; });
    if (!any[size_t(y)]) continue;
    for (int64_t x = 0; x < W; ++x) {
      const int64_t middle = (x << job.halved) + job.shift[0] + half;
      std::array<uint32_t, 4> sum{32768, 32768, 32768, 32768};
      for (const Tap& t : job.along)
        if (const int64_t i = middle + t.x; i >= 0 && i < from.width)
          for (int64_t c = 0; c < each; ++c) sum[size_t(c)] += at[i * each + c] * t.weight;
      for (int64_t c = 0; c < each; ++c) mid[size_t((y * W + x) * each + c)] = uint16_t(sum[size_t(c)] >> 16);
    }
  }
  std::vector<uint32_t> sums(size_t(W * each));
  for (int64_t y = 0; y < out.height; ++y) {
    const int64_t middle = (y << job.halved) + job.shift[1] + half;
    std::ranges::fill(sums, 32768u);
    for (const Tap& t : job.across)
      if (const int64_t j = middle + t.y; j >= 0 && j < from.height && any[size_t(j)]) {
        const uint16_t* at = mid.data() + j * W * each;
        for (size_t i = 0; i < sums.size(); ++i) sums[i] += at[i] * t.weight;
      }
    for (size_t i = 0; i < sums.size(); ++i) to[size_t(y) * out.pitch() * 2 + i] = uint16_t(sums[i] >> 16);
  }
  return out;
}

Cells encoded(Cells cells, bool kept) {
  const auto pack = [](uint32_t v) { return uint32_t((uint64_t(v) * 65535 + (1u << 23)) >> 24); };
  const auto wide = [](uint32_t v) { return uint32_t(((uint64_t(v) << 24) + 32767) / 65535); };
  const size_t W = cells.width, H = cells.height;
  for (size_t i = 0; i < 2 * W * H; i += 2) {
    uint32_t* w = &cells.words[i];
    if (!(w[0] | (w[1] & 0xffffu))) continue;
    const C4 c = to_encoded({wide(w[0] & 0xffffu), wide(w[0] >> 16), wide(w[1] & 0xffffu), wide(w[1] >> 16)});
    w[0] = pack(c[0]) | pack(c[1]) << 16, w[1] = pack(c[2]) | w[1] & 0xffff0000u;
  }
  if (!kept || W < 3 || H < 3) return cells;
  // Less an eighth of the second differences, which is what the spline adds; the outermost cells are 0.
  static_assert(std::endian::native == std::endian::little);
  const std::vector<uint32_t> before = cells.words;
  const auto* from = reinterpret_cast<const uint16_t*>(before.data());
  auto* to = reinterpret_cast<uint16_t*>(cells.words.data());
  const size_t row = 4 * W;
  for (size_t y = 1; y + 1 < H; ++y)
    for (size_t i = y * row + 4; i < (y + 1) * row - 4; ++i)
      to[i] = uint16_t(std::clamp((12 * int32_t(from[i]) - from[i - 4] - from[i + 4] - from[i - row] - from[i + row] + 4) >> 3, 0, 65535));
  return cells;
}

struct SoftStore::Impl {
  struct Entry {
    std::once_flag once;
    std::shared_ptr<const Cells> cells;
    std::list<ir::Hash>::iterator used;
    size_t bytes = 0;
  };
  size_t limit;
  mutable std::mutex mutex;
  std::unordered_map<ir::Hash, std::shared_ptr<Entry>, NameHash> entries;
  std::list<ir::Hash> order;  // the last used first
  size_t held = 0;
  std::atomic<uint64_t> made{0};
  std::vector<std::unique_ptr<CpuExecutor>> idle;
  std::shared_ptr<OutlineStore> outlines = std::make_shared<OutlineStore>();
  ImageStore images;
  NetStore nets;
  std::shared_ptr<WideCache> wide;
  std::mutex boxes_mutex;
  std::unordered_map<ir::Hash, std::optional<Box>, NameHash> boxes;
  struct Alphas {
    std::shared_ptr<const AlphaMap> of;
    std::list<ir::Hash>::iterator used;
  };
  static constexpr size_t kAlphas = size_t(64) << 20;  // bytes; a full frame's at 4K takes up to 180 KB
  std::unordered_map<ir::Hash, Alphas, NameHash> alphas;
  std::list<ir::Hash> alphas_order;  // the last used first
  size_t alphas_held = 0;
  std::shared_ptr<const AlphaMap> alphas_of(const ir::Hash& name) {
    std::lock_guard lock(boxes_mutex);
    const auto it = alphas.find(name);
    if (it == alphas.end()) return nullptr;
    alphas_order.splice(alphas_order.begin(), alphas_order, it->second.used);
    return it->second.of;
  }
  void keep(const ir::Hash& name, std::shared_ptr<const AlphaMap> of) {
    std::lock_guard lock(boxes_mutex);
    const auto [it, fresh] = alphas.try_emplace(name);
    if (!fresh) return;
    alphas_order.push_front(name), alphas_held += of->bytes(), it->second = {std::move(of), alphas_order.begin()};
    while (alphas_held > kAlphas && alphas_order.size() > 1) {
      const auto old = alphas.find(alphas_order.back());
      alphas_held -= old->second.of->bytes(), alphas.erase(old), alphas_order.pop_back();
    }
  }
};

SoftStore::SoftStore(size_t bytes) : impl_(std::make_shared<Impl>()) { impl_->limit = bytes; }
uint64_t SoftStore::made() const { return impl_->made; }
WideCache& SoftStore::wide() {
  std::lock_guard lock(impl_->mutex);
  if (!impl_->wide) impl_->wide = make_wide_cache();
  return *impl_->wide;
}
ImageStore& SoftStore::images() { return impl_->images; }
NetStore& SoftStore::nets() { return impl_->nets; }
size_t SoftStore::bytes() const {
  std::lock_guard lock(impl_->mutex);
  return impl_->held;
}

std::shared_ptr<const scene::FrameDescription> cells_frame(const CellsJob& job, const CpuResources& resources) {
  // The content as a step in view, whose camera is the map to cells. A stroke is a fill of its outline there, which is
  // made in the content's own space, so that the map bends it with the rest of the picture.
  const double stretch = widths(job.to[0], job.to[1], job.to[2], job.to[3])[0];
  const double W = job.width, H = job.height;
  const scene::OverlayHeader header{{job.to[0], -job.to[1], job.to[2], -job.to[3], job.to[4] - .5 * W, .5 * H - job.to[5]}, 1};
  std::vector<scene::Draw2> draws = job.content->draws;
  for (scene::Draw2& d : draws) {
    d.place = scene::Place::InView;
    d.placement = widen(d.transform);
    if (d.stroke) {
      scene::Path32 own;
      const scene::Path32* path = d.geometry.path.get();
      if (!path) own = resource_path(resources, d.geometry.hash), path = &own;
      auto outline = std::make_shared<scene::Path32>();
      if (d.stroke->width > 0 && !path->verbs.empty()) {
        scene::Draw2 alone = d;
        alone.place = scene::Place::Direct;
        const double step = camera_step(stretch);
        StrokePlan plan;
        plan_stroke(alone, std::nullopt, *path, 1, 0, 0, float(tier0::kFlattenTolerance / step), plan);
        plan.key.shape.closing = float(plan.key.shape.closing / step);
        *outline = build_outline(plan.key, *path);
      }
      // A form's strokes go as far as the draw's own space has it, which its outline then stays in.
      const auto kept = d.form && !d.form->strokes.is_zero() ? inverse(d.placement) : std::nullopt;
      if (kept) {
        const Affine2d into = after(*kept, {1, 0, 0, -1, double(d.transform[4]), double(d.transform[5])});
        for (auto& p : outline->points) p = {float(into[0] * p[0] + into[2] * p[1] + into[4]), float(into[1] * p[0] + into[3] * p[1] + into[5])};
      }
      d.geometry = {scene::GeometryRef::Kind::Generated, scene::path32_hash(outline->verbs, outline->points), outline};
      if (!kept) d.placement = {1, 0, 0, -1, double(d.transform[4]), double(d.transform[5])};
      d.fill_rule = schema::FillRule::NonZero;
      // What a paint's place goes to lies before the draw's transform.
      const auto carried = [&](const Affine2d& place) {
        if (kept) return place;
        return after({1, 0, 0, -1, 0, 0}, after({double(d.transform[0]), double(d.transform[1]), double(d.transform[2]), double(d.transform[3]), 0, 0}, place));
      };
      const auto carry = [&](scene::Draw2& of) {  // one that lies on no net
        if (of.field) {
          scene::FieldUse f = *of.field;
          f.place = carried(f.place), f.grain_place = carried(f.grain_place);
          of.field = scene::make_field(std::move(f));
        } else if (of.gradient) {
          auto g = std::make_shared<scene::Gradient>(*of.gradient);
          g->place = carried(g->place);
          if (g->grain.strength > 0) g->grain.place = carried(g->grain.place), g->grain = scene::make_grain(g->grain);
          of.gradient = std::move(g);
        } else if (of.picture) {
          auto u = std::make_shared<scene::PictureUse>(*of.picture);
          u->place = carried(u->place);
          of.picture = std::move(u);
        }
      };
      if (d.rest) d.rest = scene::make_rest(d.rest->net, d.rest->corners, carried(d.rest->place));
      if (d.form) {  // of which the net holds the pictures alone
        scene::FormUse f = *d.form;
        f.place = carried(f.place);
        if (!d.rest) f.strokes_place = carried(f.strokes_place);
        if (f.surface && !f.surface->at_rest) {
          auto s = std::make_shared<scene::FormSurface>(*f.surface);
          scene::Draw2 under = scene::surface_draw(*s, {});
          carry(under);
          s->gradient = under.gradient, s->picture = under.picture, s->field = under.field;
          f.surface = std::move(s);
        }
        d.form = scene::make_form_use(std::move(f));
      } else if (!d.rest) {
        carry(d);
      }
      d.stroke.reset();
    }
    d.transform = {};
  }
  scene::DescriptionBuilder b;
  scene::View view;
  view.frame_size = {float(job.width), float(job.height)};
  b.view(std::move(view));
  b.overlay_step(std::move(draws), header, std::nullopt, job.content->groups, job.mean.points);
  return b.finish();
}

Cells draw_cells(const CellsJob& job, const CpuResources& resources, SoftStore& inner) {
  SoftStore::Impl& s = *inner.impl_;
  std::unique_ptr<CpuExecutor> executor;
  {
    std::lock_guard lock(s.mutex);
    if (!s.idle.empty()) executor = std::move(s.idle.back()), s.idle.pop_back();
  }
  if (!executor) executor = std::make_unique<CpuExecutor>();
  const CpuFrame frame(cells_frame(job, resources), int(job.width), int(job.height), resources, tier0::kFlattenTolerance, Keys::Skip, nullptr, nullptr, &inner);
  const CpuStep& step = [&]() -> const CpuStep& {
    const Spend spend(0);
    return frame.sizes(0, *executor);
  }();
  Cells out = [&] {
    const Spend spend(1);
    return cells_of(step.view(), step.paints(), job.mean);
  }();
  std::lock_guard lock(s.mutex);
  s.idle.push_back(std::move(executor));
  return out;
}

// The alphas of a narrow picture at the four positions of 3D samples: the means over a pixel's square about each, under
// a blur less that square's own width, and of a blur narrower than the square `sharp` of what the content has there.
Cells points_of(const CellsJob& job, const CpuResources& resources, SoftStore& inner) {
  constexpr std::array<float, 4> kx POINTS_X, ky POINTS_Y;
  const CellsJob::Points& how = *job.points;
  Cells out;
  out.width = job.width, out.height = job.height, out.colour = true;
  out.words.resize(size_t(out.pitch()) * out.height);
  std::array<Cells, 5> of;  // the squares', then the points
  CellsJob one = job;
  one.points.reset();
  one.mean = {.colour = true, .points = true};
  if (how.sharp) of[4] = blurred(draw_cells(one, resources, inner), job.along, job.across);
  one.mean = {};
  if (how.sharp < 65536)
    for (size_t j = 0; j < 4; ++j) {
      one.to[4] = job.to[4] - double(kx[j]), one.to[5] = job.to[5] - double(ky[j]);
      of[j] = blurred(draw_cells(one, resources, inner), how.along, how.across);
    }
  for (uint32_t y = 0; y < out.height; ++y)
    for (uint32_t x = 0; x < out.width; ++x)
      for (uint32_t j = 0; j < 4; ++j) {
        const uint64_t square = how.sharp < 65536 ? of[j].at(x, y, 3) : 0, point = how.sharp ? of[4].at(x, y, j) : 0;
        const uint32_t v = uint32_t((square * (65536 - how.sharp) + point * how.sharp + 32768) >> 16);
        out.words[size_t(y) * out.pitch() + 2 * x + j / 2] |= v << (16 * (j & 1));
      }
  return out;
}

std::optional<Box> SoftStore::box(const scene::PictureContent& content, const CpuResources& resources) {
  Impl& s = *impl_;
  {
    std::lock_guard lock(s.boxes_mutex);
    if (const auto at = s.boxes.find(content.hash); at != s.boxes.end()) return at->second;
  }
  const auto made = content_box(content, resources);
  std::lock_guard lock(s.boxes_mutex);
  if (s.boxes.size() >= 1 << 16) s.boxes.clear();  // 6 MB
  s.boxes.try_emplace(content.hash, made);
  return made;
}

std::shared_ptr<const Later<Cells>> SoftStore::later(CellsJob job, const CpuResources& resources) {
  const ir::Hash name = job.name();
  const size_t words = size_t(job.height) * Cells::pitch(job.width, job.mean.colour || job.points);
  return std::make_shared<LaterCells>(name, words, job, resources, [store = *this, job, resources]() mutable { return store.get(job, resources); });
}

// Where the cells of a kept picture may hold anything: about every draw of its content, as far as the passes reach.
static AlphaMap about(const LaterCells& picture) {
  std::vector<Box> boxes;
  scene::PictureContent one;
  for (const scene::Draw2& d : picture.job.content->draws) {  // what clips or masks adds nothing that isn't there
    one.draws = {d};
    one.draws[0].edge.reset();
    double out = ir::kSoftTaps + 1;
    if (d.edge) {  // as wide every way in cells (paint_edge), whatever a cell is
      double most = d.edge->places.empty() ? 1 : 0;
      for (const auto& p : d.edge->places) most = std::max(most, p.softness);
      const Affine2d m = after(picture.job.to, widen(d.transform));
      out += .5 * std::max(d.edge->softness, 0.) * most * std::sqrt(std::fabs(m[0] * m[3] - m[1] * m[2]));
    }
    if (const auto b = content_box(one, picture.resources)) boxes.push_back(widened(mapped(picture.job.to, *b), out, out));
  }
  return AlphaMap(picture.width, picture.height, boxes);
}

void SoftStore::look(const Paint& paint, std::vector<PlacedPicture>& pictures) {
  if (paint.kind() != PAINT_PICTURE || paint.edge || paint.net || paint.what & (PICTURE_POINTS | PICTURE_INVERSE)) return;
  PlacedPicture& at = pictures[paint.gradient];
  const auto of = [&](const std::shared_ptr<const Later<Cells>>& picture) -> std::shared_ptr<const AlphaMap> {
    if (!picture) return nullptr;
    auto known = impl_->alphas_of(picture->name);
    if (known) return known;
    if (const auto* kept = dynamic_cast<const LaterCells*>(picture.get()); kept && kept->job.kept) {
      known = std::make_shared<const AlphaMap>(about(*kept));
      impl_->keep(picture->name, known);
      return known;
    }
    const Cells& c = **picture;  // which keeps it too, unless it was made for another before
    known = impl_->alphas_of(picture->name);
    if (known) return known;
    const auto any = [&](uint32_t x, uint32_t y) { return c.colour ? c.at(x, y, 0) | c.at(x, y, 1) | c.at(x, y, 2) | c.at(x, y, 3) : c.at(x, y, 3); };
    known = std::make_shared<const AlphaMap>(c.width, c.height, any, 65535);
    impl_->keep(picture->name, known);
    return known;
  };
  at.alphas = of(at.kept), at.own_alphas = of(at.narrow);
}

std::shared_ptr<const Cells> SoftStore::get(const CellsJob& job, const CpuResources& resources) {
  Impl& s = *impl_;
  const ir::Hash name = job.name();
  const auto make = [&]() -> Cells {
    if (job.points) return points_of(job, resources, *this);
    if (job.sharper) return softened(*get(*job.sharper, resources), job);
    Cells made = blurred(draw_cells(job, resources, *this), job.along, job.across);
    return job.mean.linear && !job.keep_linear ? encoded(std::move(made), job.kept) : std::move(made);
  };
  std::shared_ptr<Impl::Entry> entry;
  {
    std::lock_guard lock(s.mutex);
    auto [it, fresh] = s.entries.try_emplace(name);
    if (fresh) it->second = std::make_shared<Impl::Entry>(), s.order.push_front(name), it->second->used = s.order.begin();
    else s.order.splice(s.order.begin(), s.order, it->second->used);
    entry = it->second;
  }
  std::call_once(entry->once, [&] {
    auto cells = std::make_shared<Cells>(make());
    cells->name = name;
    if (!job.points && !job.kept) {
      const Cells& c = *cells;
      const auto any = [&](uint32_t x, uint32_t y) { return c.colour ? c.at(x, y, 0) | c.at(x, y, 1) | c.at(x, y, 2) | c.at(x, y, 3) : c.at(x, y, 3); };
      s.keep(name, std::make_shared<const AlphaMap>(c.width, c.height, any, 65535));
    }
    entry->cells = std::move(cells);
    ++s.made;
    std::vector<std::shared_ptr<Impl::Entry>> gone;  // freed outside the lock
    std::lock_guard lock(s.mutex);
    const auto it = s.entries.find(name);
    if (it == s.entries.end() || it->second != entry) return;
    s.held += entry->bytes = entry->cells->words.size() * 4;
    while (s.held > s.limit && s.order.back() != name) {
      const auto old = s.entries.find(s.order.back());
      s.held -= old->second->bytes;  // none yet: still being made, by who holds it
      gone.push_back(std::move(old->second));
      s.entries.erase(old), s.order.pop_back();
    }
  });
  return entry->cells;
}

std::optional<Box> picture_box(const scene::Draw2& d, const Affine2d& px, const CpuResources& resources) {
  const scene::SoftPicture& soft = *d.picture->soft;
  const auto box = content_box(*soft.content, resources);
  if (!box) return std::nullopt;
  // The kept picture's taps, the cell its window is rounded out by and the spline's reach are kSoftReach together; a
  // narrow one's taps reach three widths, rounded up, and its slanted line a pixel more.
  static_assert(ir::kSoftTaps + 1 + 1.5 <= ir::kSoftReach * ir::kSoftCells);
  return widened(mapped(after(px, d.picture->place), widened(*box, ir::kSoftReach * soft.sigma[0], ir::kSoftReach * soft.sigma[1])), 4, 4);
}

namespace {
void in_range(const scene::Draw2& d) {
  for (const float v : {d.color[0], d.color[1], d.color[2], d.color[3], d.opacity})
    if (!(v >= 0 && v <= 1)) throw std::invalid_argument("coverage2d: color or opacity outside [0, 1]");
}
}  // namespace

Paint paint_layer(const scene::Draw2& d, std::shared_ptr<const LayerView> layer, std::vector<PlacedPicture>& pictures) {
  in_range(d);
  const scene::PictureUse& use = *d.picture;
  const float a = d.color[3] * d.opacity;
  Paint p{{0, 0, 0, a}, d.entity, PAINT_BLENDS(uint32_t(d.blend)) | PAINT_LAYER | PAINT_RARE | (use.soft->alpha ? 0 : PICTURE_COLOUR)};
  for (size_t k = 0; k < 3; ++k) p.color[k] = use.tinted ? d.color[k] * a : a;
  p.gradient = uint32_t(pictures.size());
  PlacedPicture& at = pictures.emplace_back();
  at.reach = layer->reach, at.layer = std::move(layer);
  return p;
}

Paint paint_picture(const scene::Draw2& d, const Affine2d& px, int width, int height, const CpuResources& resources,
                    SoftStore& store, std::vector<PlacedPicture>& pictures, bool points, const PlacedNet* net,
                    std::shared_ptr<const LayerView> layer) {
  in_range(d);
  if (d.blend > schema::BlendMode::MAX) throw std::invalid_argument("coverage2d: an unknown blend mode");
  if (!d.picture || d.paint != scene::PaintKind::Picture) throw std::invalid_argument("coverage2d: a picture's draw without one");
  const scene::PictureUse& use = *d.picture;
  if (use.view) {
    const scene::ViewUse& v = *use.view;
    const float a = d.color[3] * d.opacity;
    Paint p{{a, a, a, a}, d.entity, PAINT_BLENDS(uint32_t(d.blend)) | PAINT_VIEW | PAINT_RARE};
    if (net || use.tinted) throw std::invalid_argument("coverage2d: a view as paint is neither tinted nor at rest on what bends");
    const Affine2d m = after(px, use.place);  // the view's space to pixels
    const double det = m[0] * m[3] - m[1] * m[2];
    if (a == 0 || !v.width || !(std::fabs(det) > 0) || !std::isfinite(det)) {  // it stays in the records, and paints nothing
      p.color = {}, p.what = BLEND_PLUS << 4;
      return p;
    }
    // Back, in pixels of the view's picture. A place near a whole one is on it, so that a view that stands upright and still
    // is read at its own pixels.
    std::array<double, 4> turn{v.scale[0] * m[3] / det, -v.scale[1] * m[1] / det, -v.scale[0] * m[2] / det, v.scale[1] * m[0] / det};
    for (double& t : turn) t = std::fabs(t - std::round(t)) < 1e-6 ? std::round(t) : t;
    std::array<double, 2> from;  // the middle of pixel 0, to where the picture's pixels have theirs at whole numbers
    for (size_t k = 0; k < 2; ++k) from[k] = near_whole(turn[k] * (.5 - m[4]) + turn[k + 2] * (.5 - m[5]) - v.corner[k] - .5);
    if (a == 1 && p.blend() == BLEND_NORMAL) p.what |= PAINT_OPAQUE;
    std::array<uint32_t, VIEW_WORDS> w{};
    for (size_t k = 0; k < 4; ++k) w[VIEW_TURN + k] = real(turn[k]);
    for (size_t k = 0; k < 2; ++k) w[VIEW_FROM + k] = real(from[k]);
    w[VIEW_SIZE] = v.width, w[VIEW_SIZE + 1] = v.height, w[VIEW_INDEX] = v.index, w[VIEW_WRAP] = uint32_t(use.wrap_u) << 4 | uint32_t(use.wrap_v) << 6;
    w[VIEW_EXACT] = turn == std::array<double, 4>{1, 0, 0, 1} && std::floor(from[0]) == from[0] && std::floor(from[1]) == from[1];
    p.gradient = uint32_t(pictures.size());
    PlacedPicture& at = pictures.emplace_back();
    at.view = std::make_shared<const std::array<uint32_t, VIEW_WORDS>>(w), at.reach = {0, 0, width, height};
    return p;
  }
  if (!use.soft) return paint_image(d, px, width, height, resources, store.images(), pictures, net);
  const scene::SoftPicture& soft = *use.soft;
  const float a = d.color[3] * d.opacity;
  Paint p{{0, 0, 0, a}, d.entity, PAINT_BLENDS(uint32_t(d.blend)) | PAINT_PICTURE};
  const auto nothing = [&] {  // it stays in the records, and paints nothing
    p.color = {}, p.what = BLEND_PLUS << 4;
    return p;
  };
  const auto everywhere = [&] {  // the inverse of nothing
    if (!use.inverse) return nothing();
    p.color = {d.color[0] * a, d.color[1] * a, d.color[2] * a, a}, p.what = PAINT_BLENDS(uint32_t(d.blend));
    return p;
  };
  if (a == 0) return nothing();
  if (layer) {
    if (!layer->shows()) return nothing();
    return paint_layer(d, std::move(layer), pictures);
  }
  const auto box = store.box(*soft.content, resources);
  if (!box) return everywhere();
  const Affine2d m = after(px, use.place);  // the picture's space to pixels
  const auto back = inverse(m);
  if (!back) return nothing();
  if (!std::ranges::all_of(m, [](double v) { return std::isfinite(v); })) return nothing();
  if (!net) {  // seen from its edge: a line that covers less of a pixel than a code shows
    const Box all = widened(*box, soft.sigma[0] * ir::kSoftReach, soft.sigma[1] * ir::kSoftReach);
    constexpr double kThin = 0x1p-8;
    if (widths(m[0], m[1], m[2], m[3])[1] * std::hypot(all[2] - all[0], all[3] - all[1]) < kThin) return everywhere();
  }

  PlacedPicture at;
  auto& w = at.place;
  const auto [sx, sy] = soft.sigma;
  const double ax = m[0] * sx, ay = m[1] * sx, cx = m[2] * sy, cy = m[3] * sy;
  const double wide = widths(ax, ay, cx, cy)[0];
  const bool even = std::max(sx, sy) <= kUneven * std::min(sx, sy) && sx > 0 && sy > 0;
  // To 2^-20, so that no rounding of a map asks for a picture that nothing is seen of.
  const Box frame = net ? net->box : Box{0, 0, double(width), double(height)};
  // At rest there are no pixels of the output's own to draw it on. A picture that the blur's own cells don't serve is, on a net that
  // bends in the frame, a sheet, whose cells are as fine as each triangle asks (sheet.h), and on a plane that leans, bent there by a
  // net or not, one picture laid as fine as its nearest part asks, of which each pixel reads all that it spans.
  const bool leans = net && net->leans;
  // A broad blur keeps cells of its own on a net, as long as they are few: by zero they would be arbitrarily finer than a pixel.
  const auto few = [&] {
    if (!(sx > 0 && sy > 0)) return false;
    constexpr double around = 2 * (ir::kSoftTaps + kEmptyAround + 1);
    const double w = ((*box)[2] - (*box)[0]) * ir::kSoftCells / sx + around;
    const double h = ((*box)[3] - (*box)[1]) * ir::kSoftCells / sy + around;
    return w * h <= std::min(0x1p22, std::max(0x1p18, 8. * width * height)) && std::max(w, h) <= 16384;
  };
  if (net && !leans && !few()) {
    p.gradient = uint32_t(pictures.size());
    if (!sheet(soft, *net, *back, *box, width, height, store, resources, pictures)) return everywhere();
    p.what |= PICTURE_SHEET | PICTURE_KEPT | (soft.alpha ? 0 : PICTURE_COLOUR) | (use.inverse ? PICTURE_INVERSE : 0);
    for (size_t k = 0; k < 3; ++k) p.color[k] = use.tinted ? d.color[k] * a : a;
    return p;
  }
  // On a plane that leans, cells of the picture's own space, up to 1.4 of them a pixel there or twice that of hardly a blur.
  // No more of them than 2^23 for all that is seen: a floor's nearest row alone may show each as large as a pixel, so there
  // a blur whose own cells are finer than that is laid in these as well.
  const double rest = widths(m[0], m[1], m[2], m[3])[0] * (wide > 1.5 ? 1 : 2);  // cells of a pixel, to a unit
  const double finest = !leans ? 0 : [&] {
    const Box all = widened(*box, ir::kSoftReach * sx, ir::kSoftReach * sy), in = mapped(*back, frame);
    const double x = std::min(all[2], in[2]) - std::max(all[0], in[0]), y = std::min(all[3], in[3]) - std::max(all[1], in[1]);
    return std::max({1 / rest, std::sqrt(std::max(0., x) * std::max(0., y) * 0x1p-23), std::max(x, y) / 60000});
  }();
  const bool laid = leans && (!even || wide < ir::kSoftCells || std::min(sx, sy) / ir::kSoftCells < finest);  // no blur is not `even`
  const double share = net ? 1 : even ? std::round(std::clamp((wide - kKeptFrom) / (kKeptAlone - kKeptFrom), 0., 1.) * 0x1p20) * 0x1p-20 : 0;
  const bool colour = !soft.alpha, linear = colour && soft.light == schema::Interpolation::Linear;
  p.what |= (colour ? PICTURE_COLOUR : 0) | (use.inverse ? PICTURE_INVERSE : 0) | (laid ? PICTURE_SHEET : 0);
  w[PICTURE_SHARE] = real(share);
  p.what |= share < 1 ? PICTURE_OWN : 0;
  w[PICTURE_READS] = 1;
  for (size_t k = 0; k < 3; ++k) p.color[k] = use.tinted ? d.color[k] * a : a;
  Box reach{INFINITY, INFINITY, -INFINITY, -INFINITY};
  const auto shows = [&](const Box& b) { reach = {std::min(reach[0], b[0]), std::min(reach[1], b[1]), std::max(reach[2], b[2]), std::max(reach[3], b[3])}; };

  // Down the wider axis along a slanted line, and across it first, less what the line's steps between two pixels add.
  const double A = ax * ax + cx * cx, C = ay * ay + cy * cy, B = ax * ay + cx * cy;
  const auto passes = [](double A, double C, double B) {
    const bool swap = A > C;
    const double most = std::max(A, C), slope = most > 0 ? B / most : 0;
    const auto line = bell(most, 3);
    double lost = 0;
    for (int n = 1 - int(line.size()); n < int(line.size()); ++n) {
      const double x = n * slope, q = x - std::floor(x);
      lost += line[size_t(std::abs(n))] * q * (1 - q);
    }
    return std::pair{pass(bell(std::max(0., std::min(A, C) - B * slope - lost), 3), swap, 0), pass(line, !swap, slope)};
  };
  if (share > 0) {
    double u = sx / ir::kSoftCells, v = sy / ir::kSoftCells;
    if (laid) u = v = std::exp2(.5 * std::floor(2 * std::log2(finest) + (finest * rest > 1 ? 1 : 0)));  // in steps, so that a picture is made once for many frames
    // The window in cells, y down: all that the kernel reaches; of a very large picture what this frame can read.
    const double kAround = (laid ? std::ceil(3 * std::max(sx, sy) / u) + 1 : ir::kSoftTaps) + kEmptyAround;
    Box cells{std::floor((*box)[0] / u) - kAround, std::floor(-(*box)[3] / v) - kAround,
              std::ceil((*box)[2] / u) + kAround, std::ceil(-(*box)[1] / v) + kAround};
    const Affine2d down{1 / u, 0, 0, -1 / v, 0, 0}, to_cells = after(down, *back);  // a pixel's place in cells
    constexpr double kLarge = 1 << 22, kBlock = 256, kLongest = 65535;  // a side is kept in 16 bits
    if ((cells[2] - cells[0]) * (cells[3] - cells[1]) > kLarge || std::max(cells[2] - cells[0], cells[3] - cells[1]) > kLongest) {
      const double margin = kAround + 4 + std::fabs(to_cells[0]) + std::fabs(to_cells[2]) + std::fabs(to_cells[1]) + std::fabs(to_cells[3]);
      const Box seen = widened(mapped(to_cells, frame), margin, margin);
      for (size_t k = 0; k < 2; ++k) {
        cells[k] = std::max(cells[k], std::floor(seen[k] / kBlock) * kBlock);
        cells[k + 2] = std::min(cells[k + 2], std::ceil(seen[k + 2] / kBlock) * kBlock);
      }
    }
    const double W = cells[2] - cells[0], H = cells[3] - cells[1];
    if (W >= kEmptyAround && H >= kEmptyAround) {  // else all of it is empty, or not in the frame
      if (W * H > 0x1p26 || W > 65535 || H > 65535) throw std::invalid_argument("coverage2d: a blurred picture of more than 2^26 cells in view");
      const Affine2d& t = to_cells;
      const double A = t[0] * t[0] + t[2] * t[2], B = t[0] * t[1] + t[2] * t[3], C = t[1] * t[1] + t[3] * t[3];
      const double most = (A + C) / 2 + std::hypot((A - C) / 2, B), turn = .5 * std::atan2(2 * B, A - C);
      // Of a pixel longer than four cells several reads along its longer side, a read a stretch of up to four, weighed by
      // how much of the pixel lies there: both its sides seen along that line, one over the other.
      const double dx = std::cos(turn), dy = std::sin(turn), one = std::fabs(t[0] * dx + t[1] * dy), other = std::fabs(t[2] * dx + t[3] * dy);
      const double reads = net && net->leans ? 1 : std::sqrt(most) <= 4 * (1 + 1e-6) ? 1 : std::clamp(std::ceil((one + other) / 4), 2., 256.);
      const double length = one + other, lx = dx * length, ly = dy * length;
      const double half = .5 * reads, flat = reads * std::max(std::min(one, other) / length, 1e-6);
      double sum = 0, square = 0;
      for (int k = 0; k < int(reads); ++k) {
        const double at = k - .5 * (reads - 1), w = std::clamp(half - std::fabs(at), 0., flat);
        sum += w, square += w * at * at;
      }
      const double less = reads == 1 ? 0 : square / sum / (2 * reads * reads);  // half of what the reads' places vary by, in lengths
      const auto put = [&](size_t to, double v) { w[to] = real(std::fabs(v) < 0x1p-60 ? 0 : v); };
      w[PICTURE_READS] = uint32_t(reads), w[PICTURE_PER] = real(1 / sum), w[PICTURE_HALF] = real(half), w[PICTURE_FLAT] = real(flat);
      bool near = true;
      for (size_t k = 0; k < 2; ++k) {
        const double step = (k ? ly : lx) / reads, from = .5 * (t[k] + t[k + 2]) + t[k + 4] - cells[k] - .5 * (reads - 1) * step - 1;
        near = near && std::fabs(from) < 0x1p29;
        put(PICTURE_TURN + k, t[k]), put(PICTURE_TURN + 2 + k, t[k + 2]), put(PICTURE_STEP + k, step);
        put(PICTURE_FROM + k, from);
      }
      const auto part = [&](size_t k, double v) { w[PICTURE_SPREAD + k] = real(std::fabs(v) < 1e-6 ? 0 : std::clamp(v, -.7, .7)); };
      part(0, A / 24 - less * lx * lx), part(1, C / 24 - less * ly * ly), part(2, B / 12 - 2 * less * lx * ly);
      if (near) {  // else it lies far outside, or is seen so nearly from its edge that nothing of it is left
        CellsJob job{soft.content, {1 / u, 0, 0, -1 / v, -cells[0], -cells[1]}, uint32_t(W), uint32_t(H), {colour, linear, 0}, kept_pass(false, linear), kept_pass(true, linear), true};
        if (laid) {
          // The spline that reads it adds a quarter of a cell's square along each axis, where the cells are not made for it.
          const auto var = [&](double s) { return std::max(0., s * s / (u * u) - (linear ? 0 : .25)); };
          std::tie(job.along, job.across) = passes(var(sx), var(sy), 0);
          const double s = std::min(1., std::max(sx, sy) / u);
          if (linear) job.mean.encoded = 65536 - whole(s * s * (3 - 2 * s));
        }
        w[PICTURE_SIZE] = job.width | job.height << 16;
        at.kept = store.later(std::move(job), resources), p.what |= PICTURE_KEPT;
        // A pixel's reads lie within its own extent.
        shows(widened(mapped(after(m, *inverse(down)), widened(cells, 1.5 - kEmptyAround, 1.5 - kEmptyAround)), 1, 1));
      }
    }
  }
  if (share < 1) {
    auto [along, across] = passes(A, C, B);
    CellsJob job{soft.content, m, 0, 0, {colour, linear, 0}, std::move(along), std::move(across)};
    const double s = std::min(1., wide);
    if (linear) job.mean.encoded = 65536 - whole(s * s * (3 - 2 * s));
    const double rx = reach_of(job.along, false) + reach_of(job.across, false), ry = reach_of(job.along, true) + reach_of(job.across, true);
    const Box own = widened(mapped(m, *box), rx + 1, ry + 1);
    Box cells{std::floor(std::max(own[0], -rx)), std::floor(std::max(own[1], -ry)), std::ceil(std::min(own[2], width + rx)), std::ceil(std::min(own[3], height + ry))};
    if (cells[0] < cells[2] && cells[1] < cells[3]) {
      job.to[4] -= cells[0], job.to[5] -= cells[1];
      if (cells[2] - cells[0] > 65535 || cells[3] - cells[1] > 65535) throw std::invalid_argument("coverage2d: a blurred picture of more than 65535 pixels a side");
      job.width = uint32_t(cells[2] - cells[0]), job.height = uint32_t(cells[3] - cells[1]);
      w[PICTURE_EXTENT] = job.width | job.height << 16;
      at.narrow = store.later(job, resources);
      if (points) {
        constexpr double kSquare = 1. / 12;  // the variance of a pixel's square
        const double least = widths(ax, ay, cx, cy)[1], a = std::max(0., A - kSquare), c = std::max(0., C - kSquare), b = std::sqrt(a * c);
        const auto less = passes(a, c, std::clamp(B, -b, b));
        job.mean = {}, job.points = {less.first, less.second, whole(std::max(0., 1 - least * least / kSquare))};
        at.points = store.later(std::move(job), resources);
      }
      w[PICTURE_CORNER] = uint32_t(int32_t(cells[0])), w[PICTURE_CORNER + 1] = uint32_t(int32_t(cells[1]));
      shows(cells);
    }
  }
  if (!at.kept && !at.narrow) return everywhere();
  if (net) at.reach = {0, 0, width, height};
  else at.reach = {int(std::clamp(std::floor(reach[0]), 0., frame[2])), int(std::clamp(std::floor(reach[1]), 0., frame[3])),
              int(std::clamp(std::ceil(reach[2]), 0., frame[2])), int(std::clamp(std::ceil(reach[3]), 0., frame[3]))};
  if (!use.inverse && (at.reach[0] >= at.reach[2] || at.reach[1] >= at.reach[3])) return nothing();
  if (points) p.what |= PICTURE_POINTS;
  if (w[PICTURE_READS] != 1 || points) p.what |= PAINT_RARE;
  p.gradient = uint32_t(pictures.size());
  pictures.push_back(std::move(at));
  return p;
}

std::optional<PlacedCoverage> place_coverage(const scene::PictureUse& use, const Affine2d& into, bool nothing, const CpuResources& resources, SoftStore& store, const SeenBy& seen, double coarser, std::span<const PlacedCoverage> sharper) {
  const scene::SoftPicture& soft = *use.soft;
  auto box = store.box(*soft.content, resources);
  const auto back = inverse(use.place);
  if (nothing && !(box && ((*box)[2] > (*box)[0] || (*box)[3] > (*box)[1]))) box = {{0, 0, 1, 1}};  // cells in which nothing is
  if (!box || !back) return std::nullopt;
  const Affine2d read = after(*back, into);  // to the picture's space
  const std::array<double, 2> size{(*box)[2] - (*box)[0], (*box)[3] - (*box)[1]};
  constexpr double kMost = 1024;  // cells a side: one whose own are no finer is laid in those, whoever reads it
  const double least = std::max(size[0], size[1]) / kMost;
  if (!(least > 0) || !std::isfinite(least)) return std::nullopt;
  const bool linear = !use.tinted && soft.light == schema::Interpolation::Linear;
  const std::array<double, 2> kept{ir::kSoftTaps + kEmptyAround, ir::kSoftTaps + kEmptyAround};
  std::array<double, 2> around = kept;  // what the blur can bring something to, and the empty ones beyond
  std::array<double, 2> cell, wide;  // how large one is, and how wide the blur then is
  for (size_t k = 0; k < 2; ++k) cell[k] = std::max(soft.sigma[k] / ir::kSoftCells, least), wide[k] = ir::kSoftCells * cell[k];
  CellsJob job{soft.content, {}, 0, 0, {!use.tinted, linear, 0}, kept_pass(false, linear), kept_pass(true, linear), true};
  // A sharper one has cells of its own space as large as what the frame's pixels read of it asks for: about .8 of a pixel, so that a pixel
  // reads an edge a pixel wide, and nothing narrow is lost between two. In steps of a quarter of an octave, so that one is made for
  // many frames of a camera that comes nearer; and larger ones where a frame full of them were more than `most`.
  const double most = use.tinted ? 0x1.8p23 : 0x1.8p22;
  std::optional<Seen> by;
  double u = 0, v = 0;
  Box cells;
  PlacedCoverage out;
  // What a read has of the content, in cells squared: a cell is the mean over itself, then come the passes, and the spline.
  static const double kPasses = 1. / 12 + variance_of(kept_pass(false, false), false), kSpline = 1. / 4;
  const auto from_sharper = [&] {
    around = kept;
    out.cell = {u, v}, out.spread = {kPasses, kPasses}, out.around = {ir::kSoftTaps + 1, ir::kSoftTaps + 1};
    for (const PlacedCoverage& s : sharper) {
      if (!(s.cell[0] > 0) || linear || s.job->mean != job.mean || s.job->content->hash != soft.content->hash) continue;
      const std::array<double, 2> wanted{u, v};
      const int halved = int(std::floor(std::log2(u / s.cell[0]) + .01));
      if (halved < 1 || halved > int(CellsJob::kMostHalved) || int(std::floor(std::log2(v / s.cell[1]) + .01)) != halved) continue;
      std::array<double, 2> own, spread;
      std::array<std::vector<Tap>, 2> taps;
      for (size_t k = 0; k < 2; ++k) {
        own[k] = std::ldexp(s.cell[k], halved);
        spread[k] = (kPasses + kSpline) * std::pow(wanted[k] / own[k], 2) - kSpline;
        taps[k] = thirds(std::ldexp(spread[k], 2 * halved) - s.spread[k], k == 1);
      }
      if (taps[0].empty() || taps[1].empty()) continue;
      for (size_t k = 0; k < 2; ++k) {
        out.around[k] = std::ceil(std::ldexp(s.around[k] + reach_of(taps[k], k == 1), -halved)) + 1;
        around[k] = std::max(around[k], out.around[k] + kEmptyAround);
      }
      job.sharper = s.job, job.halved = uint32_t(halved), job.along = std::move(taps[0]), job.across = std::move(taps[1]);
      u = own[0], v = own[1], out.cell = own, out.spread = spread;
      return;
    }
  };
  if (std::min(soft.sigma[0], soft.sigma[1]) / ir::kSoftCells < least && seen) by = seen(read, *box);
  for (double larger = 1;; larger *= std::exp2(.25)) {
    if (by) {
      const std::array<double, 2> shows{std::min(size[0], by->box[2] - by->box[0]), std::min(size[1], by->box[3] - by->box[1])};
      const double crowd = std::sqrt(shows[0] * shows[1] / (by->pixel[0] * by->pixel[1]) / most);
      for (size_t k = 0; k < 2; ++k) {
        const double pixel = by->pixel[k], fits = std::max({crowd * pixel, shows[k] / (.75 * kGridLimit), 0x1p-60});
        const double fine = std::max(std::exp2(.25 * std::floor(4 * std::log2(pixel) - 1)), std::exp2(.25 * std::ceil(4 * std::log2(fits))));
        cell[k] = larger * std::max(fine, soft.sigma[k] / 2);
        // A cell is the mean over itself, and the spline that reads it adds a quarter of its square.
        constexpr double kOwn = 1. / 12 + 1. / 4;
        const double s = soft.sigma[k] / cell[k];
        wide[k] = cell[k] * std::sqrt(std::max(s * s, kOwn));
        (k ? job.across : job.along) = bell_pass(std::max(0., s * s - kOwn), k);
      }
      const double s = std::min(1., std::max(soft.sigma[0] / cell[0], soft.sigma[1] / cell[1]));
      job.mean.linear = linear && s > 0, job.kept = !job.mean.linear;  // else sharpened for the spline, which an edge would ring with
      if (job.mean.linear) job.mean.encoded = 65536 - whole(s * s * (3 - 2 * s));
    }
    u = coarser * cell[0], v = coarser * cell[1];
    if (!by) from_sharper();
    cells = {std::floor((*box)[0] / u) - around[0], std::floor(-(*box)[3] / v) - around[1], std::ceil((*box)[2] / u) + around[0], std::ceil(-(*box)[1] / v) + around[1]};
    const auto many = [&] { return (cells[2] - cells[0]) * (cells[3] - cells[1]) > 4. / 3 * most || std::max(cells[2] - cells[0], cells[3] - cells[1]) > kGridLimit; };
    if (!by || !many()) break;
    // Of a very large one what this frame reads, in steps, and some more.
    constexpr double kBlock = 256;
    const Box all = cells;
    const Box& b = by->box;
    const Box in = widened({b[0] / u, -b[3] / v, b[2] / u, -b[1] / v}, around[0] + (b[2] - b[0]) / u / 32, around[1] + (b[3] - b[1]) / v / 32);
    for (size_t k = 0; k < 2; ++k) cells[k] = std::max(all[k], std::floor(in[k] / kBlock) * kBlock), cells[k + 2] = std::min(all[k + 2], std::ceil(in[k + 2] / kBlock) * kBlock);
    if (!(cells[2] - cells[0] >= kEmptyAround && cells[3] - cells[1] >= kEmptyAround)) cells = {all[0], all[1], all[0] + kEmptyAround, all[1] + kEmptyAround};  // of its empty margin
    if (!many()) break;  // else in larger ones, that it stays within what one may take
  }
  job.to = {1 / u, 0, 0, -1 / v, -cells[0], -cells[1]}, job.width = uint32_t(cells[2] - cells[0]), job.height = uint32_t(cells[3] - cells[1]);
  if (job.sharper) {  // whose own cells begin at whole numbers of its size too
    for (size_t k = 0; k < 2; ++k) job.shift[k] = int32_t(std::ldexp(cells[k], int(job.halved)) + std::round(job.sharper->to[4 + k]));
  }
  out.more = size[0] > u || size[1] > v;
  out.sigma = coarser * std::sqrt(wide[0] * wide[1] * std::fabs(use.place[0] * use.place[3] - use.place[1] * use.place[2]));
  out.picture.place[PICTURE_SIZE] = job.width | job.height << 16, out.picture.place[PICTURE_READS] = 1, out.picture.place[PICTURE_SHARE] = real(1);
  // A cell of the content, those that the passes bring it to, and what the spline reads round a place.
  const double rx = (job.sharper ? out.around[0] : reach_of(job.along, false)) + 3, ry = (job.sharper ? out.around[1] : reach_of(job.across, true)) + 3;
  out.shows = {INFINITY, INFINITY, -INFINITY, -INFINITY};
  const Box own = widened(*box, rx * u, ry * v);
  for (const double x : {own[0], own[2]})
    for (const double y : {own[1], own[3]}) {
      const double a = use.place[0] * x + use.place[2] * y + use.place[4], b = use.place[1] * x + use.place[3] * y + use.place[5];
      out.shows = {std::min(out.shows[0], a), std::min(out.shows[1], b), std::max(out.shows[2], a), std::max(out.shows[3], b)};
    }
  out.job = std::make_shared<const CellsJob>(std::move(job));
  out.to = after(after(Affine2d{1 / u, 0, 0, -1 / v, -cells[0] - 1, -cells[1] - 1}, *back), into);
  return out;
}

std::vector<DrawnPicture> pictures_of(const scene::FrameDescription& frame, size_t step, int width, int height,
                                      const CpuResources& resources, SoftStore& store, const StepLayers* layers) {
  std::vector<DrawnPicture> out;
  if (!frame.view || !frame.overlay.at(step)) return out;
  const scene::OverlayStep& s = *frame.overlay[step];
  Placed one;  // its nets stay from draw to draw: all the shapes of a figure may lie on one
  size_t group = 0;
  uint32_t hidden = 0;  // draws before this one lie in a group that lets nothing through
  for (size_t at = 0; at < s.draws.size(); ++at) {
    const auto& d = s.draws[at];
    for (; group < s.groups.size() && s.groups[group].first <= at; ++group)
      if (s.groups[group].opacity == 0) hidden = std::max(hidden, s.groups[group].last);
    if (!scene::needs_pictures(*d) || at < hidden || !scene::composed_shows(*d, s.header) || (layers && layers->of(*d))) continue;
    one.edges.clear(), one.forms.clear(), one.gradients.clear(), one.pictures.clear();
    try {
      paint_draw(*d, to_pixels(*d, s.header, float(width) / frame.view->frame_size[0], width, height, aside_of(*frame.view, float(width) / frame.view->frame_size[0])), width, height, resources, store, one, s.over_scene);
    } catch (const std::exception&) {  // who draws it says why
      continue;
    }
    for (PlacedPicture& p : one.pictures) out.push_back({d->entity, std::move(p)});
  }
  return out;
}

scene::Path32 whole_path(const std::array<int, 4>& reach) {
  const auto [x0, y0, x1, y1] = std::array{float(reach[0]), float(reach[1]), float(reach[2]), float(reach[3])};
  scene::Path32 p;
  p.verbs = {uint8_t(curve::Verb::Move), uint8_t(curve::Verb::Line), uint8_t(curve::Verb::Line), uint8_t(curve::Verb::Line), uint8_t(curve::Verb::Close)};
  p.points = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
  return p;
}

}  // namespace palladion::render::coverage2d
