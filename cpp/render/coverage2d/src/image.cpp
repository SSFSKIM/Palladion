#include "palladion/render/coverage2d/image.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <list>
#include <mutex>
#include <numbers>
#include <stdexcept>
#include <unordered_map>

#include "palladion/render/coverage2d/maps.h"
#include "palladion/render/coverage2d/paint_tiles.h"
#include "palladion/render/tier0/fixed.h"
#include "palladion/scene/compose.h"
#include "palladion/scene/encoder.h"
#include "path_input.h"
#include "reads.h"

namespace palladion::render::coverage2d {
namespace {

using namespace maps;
static_assert(IMAGE_SHARP + 4 == PICTURE_WORDS);

constexpr double kLongest = 15;  // sides of a pixel's parallelogram, one to the other, before it is read blurred

// Sixteen bits a channel, premultiplied: what the next copy is made from.
struct Deep {
  uint32_t width = 0, height = 0;
  std::vector<uint16_t> values;
};

// Where the pixels from `before` before a copy to `after` past it are, along one axis: `share` 256ths of the second and
// the rest of the first. `side` is the image's in the copy's pixels, which may end inside the last.
struct Beyond {
  uint32_t first, second;
  int32_t share;
};
std::vector<Beyond> beyond(schema::Spread spread, uint32_t pixels, double side, int64_t before, int64_t after) {
  std::vector<Beyond> out;
  const auto within = [&](double i) { return uint32_t(std::clamp(i, 0., double(pixels - 1))); };
  for (int64_t i = -before; i < int64_t(pixels) + after; ++i) {
    if (spread == schema::Spread::Pad || (i >= 0 && i < int64_t(pixels))) {
      out.push_back({within(double(i)), within(double(i)), 0});
      continue;
    }
    double at = double(i) + .5;
    if (spread == schema::Spread::Repeat) at -= std::floor(at / side) * side;
    else at -= std::floor(at / (2 * side)) * 2 * side, at = std::min(at, 2 * side - at);
    const double from = std::floor(at - .5);
    out.push_back({within(from), within(from + 1), int32_t(std::lround((at - .5 - from) * 256))});
  }
  return out;
}

// Copy `k` of an image of `whole`.
template <int bits = 8>
std::shared_ptr<const ImageCopy> pack(uint32_t width, uint32_t height, const ir::Hash& name, const ImageSides& sides,
                                      std::array<uint32_t, 2> whole, size_t k, auto&& pixel) {
  auto c = std::make_shared<ImageCopy>();
  c->width = width, c->height = height, c->name = name;
  constexpr size_t per = bits / 8;
  const size_t pitch = c->pitch() * per;
  c->words.resize(pitch * (size_t(height) + IMAGE_BEFORE + IMAGE_AFTER));
  const auto mixed = [](uint32_t a, uint32_t b, int32_t share) {
    if (!share || a == b) return a;
    uint32_t out = 0;
    constexpr uint32_t mask = (1u << bits) - 1;
    for (int k = 0; k < 32; k += bits) out |= uint32_t((int32_t(a >> k & mask) * (256 - share) + int32_t(b >> k & mask) * share + 128) >> 8) << k;
    return out;
  };
  const auto edge = [](auto&& of, size_t n, auto&& each) {
    for (size_t i = 0; i < IMAGE_BEFORE; ++i) each(i, of[i]);
    for (size_t i = IMAGE_BEFORE + n; i < of.size(); ++i) each(i, of[i]);
  };
  const auto across = beyond(sides.u, width, std::ldexp(whole[0], -int(k)), IMAGE_BEFORE, IMAGE_AFTER);
  for (uint32_t y = 0; y < height; ++y) {
    uint32_t* row = c->words.data() + (size_t(y) + IMAGE_BEFORE) * pitch;
    for (uint32_t x = 0; x < width; ++x) {
      const auto v = pixel(x, y);
      row[per * (x + IMAGE_BEFORE)] = uint32_t(v);
      if constexpr (per == 2) row[per * (x + IMAGE_BEFORE) + 1] = uint32_t(v >> 32);
    }
    edge(across, width, [&](size_t i, const Beyond& b) {
      for (size_t j = 0; j < per; ++j) row[per * i + j] = mixed(row[per * (b.first + IMAGE_BEFORE) + j], row[per * (b.second + IMAGE_BEFORE) + j], b.share);
    });
  }
  edge(beyond(sides.v, height, std::ldexp(whole[1], -int(k)), IMAGE_BEFORE, IMAGE_AFTER), height, [&](size_t i, const Beyond& b) {
    const uint32_t* first = c->words.data() + (b.first + IMAGE_BEFORE) * pitch;
    const uint32_t* second = c->words.data() + (b.second + IMAGE_BEFORE) * pitch;
    for (size_t x = 0; x < pitch; ++x) c->words[i * pitch + x] = mixed(first[x], second[x], b.share);
  });
  return c;
}

Deep deepened(const uint8_t* rgba, uint32_t width, uint32_t height, bool light = false) {
  Deep d{width, height, std::vector<uint16_t>(size_t(width) * height * 4)};
  if (light) {
    static const auto linear = [] {
      std::array<uint32_t, 256> table;
      for (size_t k = 0; k < table.size(); ++k) {
        const double v = double(k) / 255;
        table[k] = uint32_t(std::lround(65535 * (v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4))));
      }
      return table;
    }();
    for (size_t i = 0; i < d.values.size(); i += 4) {
      const uint32_t a = rgba[i + 3];
      for (size_t k = 0; k < 3; ++k) d.values[i + k] = uint16_t((linear[rgba[i + k]] * a + 127) / 255);
      d.values[i + 3] = uint16_t(a * 257);
    }
    return d;
  }
  for (size_t i = 0; i < d.values.size(); i += 4) {
    const uint32_t a = rgba[i + 3];
    for (size_t k = 0; k < 3; ++k) d.values[i + k] = uint16_t((rgba[i + k] * a * 257 + 127) / 255);
    d.values[i + 3] = uint16_t(a * 257);
  }
  return d;
}

// The sum over eight neighbours, whose fourth and fifth are the pixel's own two.
[[gnu::always_inline]] inline int32_t eight(int32_t a, int32_t b, int32_t c, int32_t d, int32_t e, int32_t f, int32_t g, int32_t h) {
  return (222 * (d + e) + 58 * (c + f) - 18 * (b + g) - 6 * (a + h) + 256) >> 9;
}
// Along a row, the first of a pixel's eight being those at `wide` + 8 x.
[[gnu::always_inline]] inline void halve_along(const int32_t* __restrict wide, size_t n, int32_t* __restrict out) {
  for (size_t i = 0; i < n; i += 4)
    for (size_t c = 0; c < 4; ++c) {
      const int32_t* v = wide + 2 * i + c;
      out[i + c] = eight(v[0], v[4], v[8], v[12], v[16], v[20], v[24], v[28]);
    }
}
// Down eight rows. No colour is above its alpha.
[[gnu::always_inline]] inline void halve_down(const std::array<const int32_t*, 8>& rows, size_t n, int32_t* __restrict sums, uint16_t* __restrict out) {
  const auto [a, b, c, d, e, f, g, h] = rows;
  for (size_t x = 0; x < n; ++x) sums[x] = eight(a[x], b[x], c[x], d[x], e[x], f[x], g[x], h[x]);
  for (size_t x = 0; x < n; x += 4) {
    const int32_t top = std::clamp(sums[x + 3], 0, 65535);
    for (size_t k = 0; k < 4; ++k) out[x + k] = uint16_t(std::min(std::max(sums[x + k], 0), top));
  }
}
struct Halving {
  void (*along)(const int32_t* __restrict, size_t, int32_t* __restrict) = [](const int32_t* __restrict wide, size_t n, int32_t* __restrict out) { halve_along(wide, n, out); };
  void (*down)(const std::array<const int32_t*, 8>&, size_t, int32_t* __restrict, uint16_t* __restrict) =
      [](const std::array<const int32_t*, 8>& rows, size_t n, int32_t* __restrict sums, uint16_t* __restrict out) { halve_down(rows, n, sums, out); };
};
#if defined(__x86_64__)
__attribute__((target("avx2"))) void along_avx2(const int32_t* __restrict wide, size_t n, int32_t* __restrict out) { halve_along(wide, n, out); }
__attribute__((target("avx2"))) void down_avx2(const std::array<const int32_t*, 8>& rows, size_t n, int32_t* __restrict sums, uint16_t* __restrict out) { halve_down(rows, n, sums, out); }
const Halving& halving() {
  static const Halving how = __builtin_cpu_supports("avx2") ? Halving{along_avx2, down_avx2} : Halving{};
  return how;
}
#else
const Halving& halving() {
  static const Halving how;
  return how;
}
#endif

// The copy after copy `k`, which is `from`.
Deep halved(const Deep& from, const ImageSides& sides, std::array<uint32_t, 2> whole, size_t k) {
  const Halving& how = halving();
  const uint32_t W = (from.width + 1) / 2, H = (from.height + 1) / 2;
  Deep to{W, H, std::vector<uint16_t>(size_t(W) * H * 4)};
  const size_t n = size_t(W) * 4, own = size_t(from.width) * 4;
  std::vector<int32_t> wide((size_t(from.width) + 9) * 4), rows(n * 8), mixed(n * 8), sums(n);
  const auto across = beyond(sides.u, from.width, std::ldexp(whole[0], -int(k)), 3, 6);
  const auto down = beyond(sides.v, from.height, std::ldexp(whole[1], -int(k)), 3, 6);
  std::array<int64_t, 8> held;
  held.fill(-1);
  const auto along = [&](int64_t at) {  // row `at` of it, halved
    int32_t* out = rows.data() + size_t(at & 7) * n;
    if (std::exchange(held[size_t(at & 7)], at) == at) return out;
    const uint16_t* row = from.values.data() + size_t(at) * own;
    const auto past = [&](size_t x) {
      const auto [a, b, share] = across[x];
      for (size_t c = 0; c < 4; ++c) wide[4 * x + c] = (row[4 * a + c] * (256 - share) + row[4 * b + c] * share + 128) >> 8;
    };
    for (size_t x = 0; x < 3; ++x) past(x);
    std::copy_n(row, own, wide.data() + 12);
    for (size_t x = 3 + from.width; x < across.size(); ++x) past(x);
    how.along(wide.data(), n, out);
    return out;
  };
  for (uint32_t y = 0; y < H; ++y) {
    std::array<const int32_t*, 8> eight;
    const Beyond* const at = down.data() + 2 * size_t(y);
    uint32_t low = UINT32_MAX, high = 0;
    for (size_t i = 0; i < 8; ++i) low = std::min({low, at[i].first, at[i].second}), high = std::max({high, at[i].first, at[i].second});
    const bool near = high - low < 8;  // else one of them may take another's place among `rows`
    for (size_t i = 0; i < 8; ++i) {
      const auto [a, b, share] = at[i];
      eight[i] = along(a);
      if (!share && near) continue;
      int32_t* const mix = mixed.data() + i * n;
      std::copy_n(eight[i], n, mix), eight[i] = mix;
      if (!share) continue;
      const int32_t* second = along(b);
      for (size_t x = 0; x < n; ++x) mix[x] = (mix[x] * (256 - share) + second[x] * share + 128) >> 8;
    }
    how.down(eight, n, sums.data(), to.values.data() + size_t(y) * n);
  }
  return to;
}

// `squares`: with ImageSides.spread, the same copy of blue's square.
std::shared_ptr<const ImageCopy> pack(const Deep& d, const ImageSides& sides, std::array<uint32_t, 2> whole, size_t k, const Deep* squares = nullptr) {
  if (sides.light) return pack<16>(d.width, d.height, sides.image, sides, whole, k, [&](uint32_t x, uint32_t y) {
    const uint16_t* v = d.values.data() + (size_t(y) * d.width + x) * 4;
    return uint64_t(v[0]) | uint64_t(v[1]) << 16 | uint64_t(v[2]) << 32 | uint64_t(v[3]) << 48;
  });
  return pack(d.width, d.height, sides.image, sides, whole, k, [&](uint32_t x, uint32_t y) {
    const size_t at = (size_t(y) * d.width + x) * 4;
    const uint16_t* v = d.values.data() + at;
    const auto code = [&](size_t c) { return (uint32_t(v[c]) + 128) / 257; };
    uint32_t alpha = code(3);
    if (squares) {
      const double b = v[2] / 65535., all = squares->values[at] / 65535. - b * b;
      alpha = uint32_t(std::lround(510 * std::sqrt(std::clamp(all, 0., .25))));
    }
    return code(0) | code(1) << 8 | code(2) << 16 | alpha << 24;
  });
}

}  // namespace

std::optional<Box> shown_box(const scene::Draw2& d, const Affine2d& px, int width, int height, const CpuResources& resources, double more) {
  const Box all{0, 0, double(width - 1), double(height - 1)};
  if (d.stroke && !(more > 0)) return all;
  Box b{INFINITY, INFINITY, -INFINITY, -INFINITY};
  const auto over = [&](double x, double y) {
    const double u = px[0] * x + px[2] * y + px[4], v = px[1] * x + px[3] * y + px[5];
    b = {std::min(b[0], u), std::min(b[1], v), std::max(b[2], u), std::max(b[3], v)};
  };
  if (d.geometry.path) {
    for (const auto& p : d.geometry.path->points) over(p[0], p[1]);
  } else if (const auto* data = resource_data(resources, d.geometry.hash); data && data->points()) {
    for (uint32_t k = 0; k + 1 < data->points()->size(); k += 2) over(double(data->points()->Get(k)), double(data->points()->Get(k + 1)));
  } else return all;  // whose fault is found where it is drawn
  b = widened(b, more, more);
  if (!(b[0] < width + 1 && b[1] < height + 1 && b[2] > -1 && b[3] > -1)) return std::nullopt;
  return Box{std::clamp(b[0] - 1, 0., all[2]), std::clamp(b[1] - 1, 0., all[3]), std::clamp(b[2] + 1, 0., all[2]), std::clamp(b[3] + 1, 0., all[3])};
}

struct ImageStore::Impl {
  // What the next copy is made from: copy `level` and, with ImageSides.spread, that of its squares, in sixteen bits.
  struct Halves {
    uint32_t level = 0;
    Deep deep, squares;
    size_t bytes() const { return (deep.values.size() + squares.values.size()) * 2; }
  };
  struct Entry {
    std::mutex mutex;  // of one who makes something of it
    Extent extent{};
    std::list<ImageSides>::iterator used;
    size_t counted = 0;  // the bytes of what is known, once `known` has them; under the store's
  };
  // What is held of an image: copy `k`; all of them from `k` on, one after another; or the last halves made.
  enum class What : uint8_t { Copy, Chain, Halves };
  struct Key {
    ImageSides image;
    What what;
    uint32_t k = 0;
    bool operator==(const Key&) const = default;
  };
  struct Hashed {
    size_t operator()(const ImageSides& s) const {
      size_t v;
      std::memcpy(&v, s.image.bytes.data(), sizeof v);
      return v + size_t(s.u) + 3 * size_t(s.v) + 9 * size_t(s.spread) + 18 * size_t(s.light);
    }
    size_t operator()(const Key& k) const { return (*this)(k.image) + 36 * (size_t(k.what) + 3 * size_t(k.k)); }
  };
  struct Item {
    std::shared_ptr<const void> of;
    size_t bytes = 0;
    std::list<Key>::iterator used;
  };
  size_t limit;
  mutable std::mutex mutex;
  std::unordered_map<ImageSides, std::shared_ptr<Entry>, Hashed> entries;
  std::unordered_map<Key, Item, Hashed> items;
  std::list<ImageSides> order;  // the last used first
  std::list<Key> items_order;   // likewise
  size_t held = 0, known = 0;   // by the items; and by what the entries know of their images
  std::atomic<uint64_t> made{0};

  std::shared_ptr<Entry> find(const ImageSides& image) {
    std::lock_guard lock(mutex);
    auto [it, fresh] = entries.try_emplace(image);
    if (fresh) it->second = std::make_shared<Entry>(), order.push_front(image), it->second->used = order.begin();
    else order.splice(order.begin(), order, it->second->used);
    return it->second;
  }
  template <class T>
  std::shared_ptr<const T> held_of(const Key& key) {
    std::lock_guard lock(mutex);
    const auto it = items.find(key);
    if (it == items.end()) return nullptr;
    items_order.splice(items_order.begin(), items_order, it->second.used);
    return std::static_pointer_cast<const T>(it->second.of);
  }
  void hold(const Key& key, std::shared_ptr<const void> of, size_t bytes) {
    std::vector<std::shared_ptr<const void>> gone;  // freed outside the lock
    std::lock_guard lock(mutex);
    const auto drop = [&](auto it) {
      held -= it->second.bytes, gone.push_back(std::move(it->second.of));
      items_order.erase(it->second.used), items.erase(it);
    };
    if (const auto it = items.find(key); it != items.end()) drop(it);
    if (bytes > limit) return;
    items_order.push_front(key), held += bytes;
    items[key] = {std::move(of), bytes, items_order.begin()};
    while (held > limit) drop(items.find(items_order.back()));
  }
  // Where an image is seen and covers is asked by every frame that shows it, wherever its copies are. So it is held by itself: some
  // hundredth of the pixels, in at most a sixteenth of the limit.
  std::shared_ptr<Entry> open(const ImageSides& image, const CpuResources& resources, std::unique_lock<std::mutex>& making) {
    const auto e = find(image);
    making = std::unique_lock(e->mutex);
    if (e->extent.width) return e;
    read(*e, image.image, resources);
    const size_t bytes = e->extent.alphas ? e->extent.alphas->bytes() : 0;
    std::vector<std::shared_ptr<Entry>> gone;
    std::lock_guard lock(mutex);
    if (const auto it = entries.find(image); it == entries.end() || it->second != e) return e;
    known += e->counted = bytes;
    while (known > limit / 16 && order.back() != image) {
      const auto old = entries.find(order.back());
      known -= old->second->counted;
      gone.push_back(std::move(old->second));
      entries.erase(old), order.pop_back();
    }
    return e;
  }
  // Under the entry's lock: copy `k` in sixteen bits, from `last` where that is one before it.
  static std::shared_ptr<const Halves> halves(const Entry& e, const ImageSides& image, uint32_t k, const CpuResources& resources, std::shared_ptr<const Halves> last) {
    const std::array whole{e.extent.width, e.extent.height};
    if (last && last->level == k) return last;
    auto h = std::make_shared<Halves>();
    if (last && last->level < k) {
      h->level = last->level + 1;
      h->deep = halved(last->deep, image, whole, last->level);
      if (image.spread) h->squares = halved(last->squares, image, whole, last->level);
    } else {
      const Pixels own = pixels(image.image, resources);
      h->deep = deepened(own.data, whole[0], whole[1], image.light);
      if (image.spread) {
        h->squares = deepened(own.data, whole[0], whole[1]);
        for (size_t i = 0; i < h->squares.values.size(); i += 4) {
          const uint32_t b = h->squares.values[i + 2];
          h->squares.values[i] = uint16_t((b * b + 32767) / 65535);
        }
      }
    }
    last = nullptr;
    for (; h->level < k; ++h->level) {
      h->deep = halved(h->deep, image, whole, h->level);
      if (image.spread) h->squares = halved(h->squares, image, whole, h->level);
    }
    return h;
  }
  // Likewise the copy itself; `last` is then what it was made from.
  std::shared_ptr<const ImageCopy> make(const Entry& e, const ImageSides& image, uint32_t k, const CpuResources& resources, std::shared_ptr<const Halves>& last) {
    const std::array whole{e.extent.width, e.extent.height};
    ++made;
    if (k) {
      last = halves(e, image, k, resources, std::move(last));
      return pack(last->deep, image, whole, k, image.spread ? &last->squares : nullptr);
    }
    const Pixels own = pixels(image.image, resources);
    if (image.light) return pack(deepened(own.data, whole[0], whole[1]), image, whole, 0);  // IMAGE_CODES
    return pack(whole[0], whole[1], image.image, image, whole, 0, [p = own.data, width = size_t(whole[0]), spread = image.spread](uint32_t x, uint32_t y) {
      const uint8_t* v = p + (y * width + x) * 4;
      const uint32_t a = v[3];
      if (spread) return uint32_t(v[0]) | uint32_t(v[1]) << 8 | uint32_t(v[2]) << 16;  // one blue
      const auto of = [&](size_t c) { return (v[c] * a * 257 + 32768) >> 16; };  // v a / 255, to the nearest
      return of(0) | of(1) << 8 | of(2) << 16 | a << 24;
    });
  }
  static const schema::ImageData* data_of(const ir::Hash& image, const CpuResources& resources) {
    const auto bytes = resources ? resources(image) : std::span<const uint8_t>{};
    flatbuffers::Verifier verifier(bytes.data(), bytes.size());
    if (bytes.empty() || !verifier.VerifyBuffer<schema::ImageData>(nullptr)) throw std::invalid_argument("coverage2d: missing or invalid ImageData " + image.hex());
    const auto* data = flatbuffers::GetRoot<schema::ImageData>(bytes.data());
    const uint64_t w = data->width(), h = data->height();
    if (!w || !h || w > 65535 || h > 65535 || !data->pixels() || data->pixels()->size() != 4 * w * h)
      throw std::invalid_argument("coverage2d: an image of another size than its pixels, " + image.hex());
    return data;
  }
  // The image's own pixels, four bytes each, for as long as this is held.
  struct Pixels {
    const uint8_t* data = nullptr;
    std::shared_ptr<const std::vector<uint8_t>> made;  // of one that lies in no resource
  };
  static Pixels pixels(const ir::Hash& image, const CpuResources& resources) {
    if (!resources.made(image)) return {data_of(image, resources)->pixels()->data(), nullptr};
    auto made = resources.pixels(image);
    return {made->data(), made};
  }
  static uint32_t copies_of(uint32_t width, uint32_t height) { return 1 + uint32_t(std::bit_width(std::max(width, height) - 1)); }
  static void read(Entry& e, const ir::Hash& image, const CpuResources& resources) {  // under its lock
    if (const auto made = resources.made(image)) {
      e.extent = {made->width, made->height, copies_of(made->width, made->height), made->opaque, {}};
      if (!made->opaque) e.extent.alphas = alphas(*made, resources.pixels(image)->data());
      return;
    }
    const auto* data = data_of(image, resources);
    const uint8_t* p = data->pixels()->data();
    uint8_t all = 255;
    for (size_t i = 3; i < data->pixels()->size(); i += 4) all &= p[i];
    e.extent = {data->width(), data->height(), copies_of(data->width(), data->height()), all == 255, {}};
    if (all != 255) e.extent.alphas = alphas(e.extent, p);
  }
  static std::shared_ptr<const AlphaMap> alphas(const auto& of, const uint8_t* p) {
    return std::make_shared<const AlphaMap>(of.width, of.height, [&, width = size_t(of.width)](uint32_t x, uint32_t y) { return p[4 * (y * width + x) + 3]; }, 255);
  }
};

ImageStore::ImageStore(size_t bytes) : impl_(std::make_shared<Impl>()) { impl_->limit = bytes; }
uint64_t ImageStore::made() const { return impl_->made; }
size_t ImageStore::bytes() const {
  std::lock_guard lock(impl_->mutex);
  return impl_->held;
}

ImageStore::Extent ImageStore::extent(const ImageSides& image, const CpuResources& resources) {
  std::unique_lock<std::mutex> making;
  return impl_->open(image, resources, making)->extent;
}

std::shared_ptr<const ImageCopy> ImageStore::copy(const ImageSides& image, uint32_t k, const CpuResources& resources) {
  const Impl::Key key{image, Impl::What::Copy, k};
  if (auto there = impl_->held_of<ImageCopy>(key)) return there;
  std::unique_lock<std::mutex> making;
  const auto e = impl_->open(image, resources, making);
  if (k >= e->extent.copies) throw std::out_of_range("coverage2d: an image's copy past its last");
  if (auto there = impl_->held_of<ImageCopy>(key)) return there;  // another made it meanwhile
  const Impl::Key halves{image, Impl::What::Halves};
  auto last = impl_->held_of<Impl::Halves>(halves);
  auto made = impl_->make(*e, image, k, resources, last);
  if (last) impl_->hold(halves, last, last->bytes());  // the next one is often asked for with it
  impl_->hold(key, made, made->words.size() * 4);
  return made;
}

std::shared_ptr<const Later<ImageCopy>> ImageStore::later(const ImageSides& image, uint32_t k, const CpuResources& resources) {
  const Extent whole = extent(image, resources);
  const auto side = [&](uint32_t of) { return uint32_t((uint64_t(of) + (uint64_t(1) << k) - 1) >> k); };
  const uint32_t W = side(whole.width), H = side(whole.height);
  const ir::Hash name = scene::Encoder("palladion.coverage2d.image.v2").hash(image.image).u8(uint8_t(image.u)).u8(uint8_t(image.v) | uint8_t(image.spread) << 7 | uint8_t(image.light) << 6).u32(k).done();
  return std::make_shared<Later<ImageCopy>>(name, W, H, (image.light ? 2 : 1) * size_t(ImageCopy::pitch(W)) * (size_t(H) + IMAGE_BEFORE + IMAGE_AFTER),
                                            [store = *this, image, k, resources]() mutable { return store.copy(image, k, resources); });
}

std::shared_ptr<const Later<ImageCopy>> ImageStore::chain(const ImageSides& image, uint32_t k, const CpuResources& resources) {
  const Extent whole = extent(image, resources);
  const auto side = [](uint32_t of, uint32_t n) { return uint32_t((uint64_t(of) + (uint64_t(1) << n) - 1) >> n); };
  const auto words_of = [=](uint32_t n) { return (image.light ? 2 : 1) * size_t(ImageCopy::pitch(side(whole.width, n))) * (size_t(side(whole.height, n)) + IMAGE_BEFORE + IMAGE_AFTER); };
  size_t words = 2 * size_t(whole.copies - k);
  for (uint32_t n = k; n < whole.copies; ++n) words += words_of(n);
  const ir::Hash name = scene::Encoder("palladion.coverage2d.image-chain.v1").hash(image.image).u8(uint8_t(image.u)).u8(uint8_t(image.v) | uint8_t(image.spread) << 7 | uint8_t(image.light) << 6).u32(k).done();
  if (words > UINT32_MAX) throw std::length_error("coverage2d: too many words in an image's copies");
  return std::make_shared<Later<ImageCopy>>(name, side(whole.width, k), side(whole.height, k), words, [store = impl_, image, k, resources, words, side, words_of]() -> std::shared_ptr<const ImageCopy> {
    const Impl::Key key{image, Impl::What::Chain, k};
    if (auto there = store->held_of<ImageCopy>(key)) return there;
    std::unique_lock<std::mutex> making;
    const auto e = store->open(image, resources, making);
    if (auto there = store->held_of<ImageCopy>(key)) return there;
    auto out = std::make_shared<ImageCopy>();
    out->width = side(e->extent.width, k), out->height = side(e->extent.height, k), out->name = image.image;
    out->words.reserve(words);
    size_t at = 2 * size_t(e->extent.copies - k);
    for (uint32_t n = k; n < e->extent.copies; ++n) out->words.insert(out->words.end(), {uint32_t(at), ImageCopy::pitch(side(e->extent.width, n))}), at += words_of(n);
    std::shared_ptr<const Impl::Halves> last;
    for (uint32_t n = k; n < e->extent.copies; ++n) {
      const auto copy = store->make(*e, image, n, resources, last);
      out->words.insert(out->words.end(), copy->words.begin(), copy->words.end());
    }
    store->hold(key, out, out->words.size() * 4);
    return out;
  });
}

namespace {
// How far a draw's paint reaches past its geometry, in pixels: half a stroke's width, a soft edge.
double reach(const scene::Draw2& d, const Affine2d& px, const CpuResources& resources) {
  double more = 0;
  const auto widest = [](const Affine2d& m) { return maps::widths(m[0], m[1], m[2], m[3]); };
  if (d.stroke) {
    double part = 1;  // of its width, the widest it is anywhere
    if (d.geometry.path) {
      for (const float w : d.geometry.path->widths) part = std::max(part, double(w));
    } else if (const auto* data = resource_data(resources, d.geometry.hash); data && data->widths()) {
      for (const float w : *data->widths()) part = std::max(part, double(w));
    }
    const double miter = d.stroke->join == schema::LineJoin::Miter ? std::max(1., double(d.stroke->miter_limit)) : 1;
    const double far = std::max(miter, d.stroke->cap == schema::LineCap::Square ? std::numbers::sqrt2 : 1.);
    // The width is a length where the draw's own map takes the geometry, and `px` is that map and then one no wider than this.
    const bool in_view = d.place == scene::Place::InView;
    const double narrow = widest(in_view ? d.placement : maps::widen(d.transform))[1];
    more = .5 * double(in_view ? d.width_in_view : d.stroke->width) * part * far * (narrow > 0 ? widest(px)[0] / narrow : INFINITY) + 1;
  }
  if (const scene::EdgeUse* e = d.edge.get()) {
    double soft = 1;
    for (const scene::EdgePlace& p : e->places) soft = std::max(soft, p.softness);
    more += soft * e->softness * (std::max({.5, std::fabs(e->from), std::fabs(e->to)}) + std::fabs(double(e->grain.strength))) * widest(px)[0] + 2;
  }
  return more;
}
}  // namespace

bool ShaderPicture::same(const ShaderPicture& o) const {
  return call->hash == o.call->hash && turn == o.turn && from == o.from && box_turn == o.box_turn && width == o.width && height == o.height;
}

std::optional<ShaderPicture> shader_picture(const scene::Draw2& d, const scene::ShaderUse& use, const Affine2d& px, int width, int height, const CpuResources& resources) {
  if (!(d.color[3] * d.opacity > 0)) return std::nullopt;
  const auto shown = shown_box(d, px, width, height, resources, reach(d, px, resources));
  // Pixels to the shader's own space, and to the geometry's, where the box lies.
  const auto back = inverse(after(px, use.place)), local = inverse(px);
  if (!shown || !back || !local) return std::nullopt;
  // In eights, so that a shape that moves a little asks for no other size.
  const auto from = [](double v) { return uint32_t(v) / 8 * 8; };
  ShaderPicture s;
  s.call = use.call, s.x = from((*shown)[0]), s.y = from((*shown)[1]);
  s.width = std::min(uint32_t(width), from((*shown)[2]) + 8) - s.x, s.height = std::min(uint32_t(height), from((*shown)[3]) + 8) - s.y;
  const Affine2d &t = *back, &g = *local;
  const auto& box = use.box;
  bool fits = true;  // or the shape is almost edge-on, or far too large
  const auto real = [&](double v) {
    fits = fits && std::fabs(v) < 0x1p60;
    return float(v);
  };
  const double u = s.x + .5, v = s.y + .5;
  for (size_t k = 0; k < 2; ++k) {
    const double per = 1 / (box[k + 2] - box[k]);
    s.turn[k] = real(t[k]), s.turn[k + 2] = real(t[k + 2]), s.from[k] = real(t[k] * u + t[k + 2] * v + t[k + 4]);
    s.box_turn[k] = real(g[k] * per), s.box_turn[k + 2] = real(g[k + 2] * per), s.from[k + 2] = real((g[k] * u + g[k + 2] * v + g[k + 4] - box[k]) * per);
  }
  if (!fits) return std::nullopt;
  return s;
}

std::vector<ShaderPicture> shader_pictures(const scene::OverlayStep& step, float unit, int width, int height, const CpuResources& resources,
                                           const std::array<double, 2>& aside) {
  std::vector<ShaderPicture> out;
  for (const scene::Draw2* d : step.draws) {
    const scene::ShaderUse* use = scene::shader_of(*d);
    if (!use || !scene::composed_shows(*d, step.header)) continue;
    auto s = shader_picture(*d, *use, to_pixels(*d, step.header, unit, width, height, aside), width, height, resources);
    if (s && std::ranges::none_of(out, [&](const ShaderPicture& o) { return o.same(*s); })) out.push_back(std::move(*s));
  }
  return out;
}

Paint paint_shader(const scene::Draw2& d, const scene::ShaderUse& use, const Affine2d& px, int width, int height, const CpuResources& resources, std::vector<PlacedPicture>& pictures) {
  if (d.blend > schema::BlendMode::MAX || !(d.color[3] >= 0 && d.color[3] <= 1 && d.opacity >= 0 && d.opacity <= 1))
    throw std::invalid_argument("coverage2d: color or opacity outside [0, 1], or an unknown blend mode");
  const float a = d.color[3] * d.opacity;
  auto shader = shader_picture(d, use, px, width, height, resources);
  if (!shader) return {{}, d.entity, BLEND_PLUS << 4};  // it stays in the records, and paints nothing
  Paint p{{a, a, a, a}, d.entity, PAINT_BLENDS(uint32_t(d.blend)) | PAINT_SHADER | PAINT_RARE};
  p.gradient = uint32_t(pictures.size());
  PlacedPicture& at = pictures.emplace_back();
  at.place[SHADED_CORNER] = shader->x | shader->y << 16, at.place[SHADED_SIZE] = shader->width | shader->height << 16;
  at.reach = {int(shader->x), int(shader->y), int(shader->x + shader->width), int(shader->y + shader->height)};
  at.shader = std::move(shader);
  return p;
}

namespace {
bool by_rows(const auto& w) {  // IMAGE_ROWS
  const uint32_t flags = w[IMAGE_FLAGS];
  if (w[IMAGE_TURN + 1] || w[IMAGE_TURN + 2] || w[IMAGE_READS] != 1 || w[IMAGE_SHARE]) return false;
  const auto apart = [&](size_t i, uint32_t wrap) {
    const int64_t by = std::abs(int64_t(int32_t(w[IMAGE_TURN + 3 * i]))), end = int64_t(uint64_t(w[IMAGE_END + 2 * i + 1]) << 32 | w[IMAGE_END + 2 * i]);
    return by <= int64_t(1) << IMAGE_BITS(flags) && (!wrap || 16 * by <= end);
  };
  return apart(0, IMAGE_WRAP_U(flags)) && apart(1, IMAGE_WRAP_V(flags));
}
}  // namespace

Paint paint_image(const scene::Draw2& d, const Affine2d& px, int width, int height, const CpuResources& resources,
                  ImageStore& store, std::vector<PlacedPicture>& pictures, const PlacedNet* net) {
  const scene::PictureUse& use = *d.picture;
  const float a = d.color[3] * d.opacity;
  Paint p{{0, 0, 0, a}, d.entity, PAINT_BLENDS(uint32_t(d.blend)) | PAINT_IMAGE};
  const auto nothing = [&] {  // it stays in the records, and paints nothing
    p.color = {}, p.what = BLEND_PLUS << 4;
    return p;
  };
  if (a == 0 || (!net && !shown_box(d, px, width, height, resources))) return nothing();
  const Affine2d to_px = after(px, use.place);
  if (!inverse(to_px)) return nothing();
  const ImageSides image{use.image, use.wrap_u, use.wrap_v, false, net && net->leans && !use.tinted};
  const bool opaque = store.extent(image, resources).opaque;
  if (use.tinted && opaque) {
    if (use.inverse) return nothing();
    p.color = {d.color[0] * a, d.color[1] * a, d.color[2] * a, a}, p.what = PAINT_BLENDS(uint32_t(d.blend));
    return p;
  }

  PlacedPicture at = *place_image(image, use.pixelated, to_px, resources, store, net && net->leans, net && net->within);
  at.place[IMAGE_FLAGS] |= (use.tinted ? IMAGE_TINTED : 0) | (use.inverse ? IMAGE_INVERSE : 0);
  for (size_t i = 0; i < 4; ++i) p.color[i] = use.tinted && i < 3 ? d.color[i] * a : a;
  at.reach = {0, 0, width, height};
  if (opaque && a == 1 && p.blend() == BLEND_NORMAL) p.what |= PAINT_OPAQUE;
  p.what |= PAINT_RARE | (!net && by_rows(at.place) ? IMAGE_ROWS : 0);
  p.gradient = uint32_t(pictures.size());
  pictures.push_back(std::move(at));
  return p;
}

std::optional<PlacedPicture> place_image(const ImageSides& image, bool pixelated, const Affine2d& to_px, const CpuResources& resources, ImageStore& store, bool leans, bool bent) {
  const auto back = inverse(to_px);  // pixels to the image's space
  if (!back) return std::nullopt;
  const auto [W, H, copies, opaque, alphas] = store.extent(image, resources);
  PlacedPicture at;
  at.alphas = alphas;
  auto& w = at.place;
  const auto real = [](double v) { return std::bit_cast<uint32_t>(float(v)); };
  const auto fine = [](double v) { return std::round(v * 0x1p20) * 0x1p-20; };  // a map's rounding asks for no copy and no read
  const Affine2d& t = *back;
  // The pixel's parallelogram as an ellipse: its longer side, `most`, and its shorter.
  const double A = t[0] * t[0] + t[2] * t[2], B = t[0] * t[1] + t[2] * t[3], C = t[1] * t[1] + t[3] * t[3];
  const double most = std::sqrt((A + C) / 2 + std::hypot((A - C) / 2, B)), turn = .5 * std::atan2(2 * B, A - C);
  // A copy with two pixels to the output's, for its spread: a cubic B-spline over them is as wide as the output's pixel is.
  const double two = image.spread ? 2 : 1;
  const double least = std::fabs(t[0] * t[3] - t[1] * t[2]) / most, side = std::max({1., least / two, most / kLongest / two});
  // A bent net's mean stretch says nothing about the finest triangle that the pixel may meet.
  const uint32_t k = leans && bent ? 0 : std::min(copies - 1, uint32_t(std::ilogb(side)));
  const double unit = std::ldexp(1, -int(k)), own = side * unit;  // of copy k
  const double share = k + 1 < copies ? fine((own * own - 1) / 3) : 0;
  const double long_ = std::max(1., fine(most / (two * side))), beside = std::ceil((long_ - 1) / 2), reads = 2 * beside + 1;
  // A pixel's extent is below 2^(30 - bits) of the copy's. One of more than 2^14 is of a copy of one pixel.
  // The coarsest copy of a chain has as many bits more as there are copies before it, and no more than a word.
  const int bits = std::min(std::clamp(30 - std::max(0, std::ilogb(most * unit) + 1), 16, 30), leans ? int(33 - (copies - k)) : 30);
  const auto put = [&](size_t to, double v) { w[to] = uint32_t(int32_t(std::llround(std::clamp(std::ldexp(v * unit, bits), -0x1p31, 0x1p31 - 1)))); };
  const auto put64 = [&](size_t to, double v) {  // past 2^29 all is the image's edge
    const auto of = uint64_t(std::llround(std::ldexp(std::clamp(v * unit, -0x1p29, 0x1p29), bits)));
    w[to] = uint32_t(of), w[to + 1] = uint32_t(of >> 32);
  };
  w[IMAGE_FLAGS] = (pixelated ? IMAGE_SQUARE : 0) | (opaque ? IMAGE_OPAQUE : 0) | uint32_t(image.u) << 4 | uint32_t(image.v) << 6 | uint32_t(bits) << 8;
  w[IMAGE_READS] = uint32_t(reads), w[IMAGE_SHARE] = real(share), w[IMAGE_PER] = real(1 / long_);
  w[IMAGE_LAST] = real((long_ + 1) / 2 - beside);
  for (size_t i = 0; i < 2; ++i) {
    const double step = (i ? std::sin(turn) : std::cos(turn)) * two * side, end = i ? H : W;
    const schema::Spread wrap = i ? image.v : image.u;
    // Where it repeats, a gain counts as the nearest that comes to the same place, so a frame spans few of them. Not of one
    // on a plane, which is asked at parts of a pixel.
    const double again = wrap == schema::Spread::Pad ? 0 : wrap == schema::Spread::Repeat ? end : 2 * end;
    const auto near = [&](double v) { return again != 0 ? std::remainder(v, again) : v; };
    put(IMAGE_TURN + i, leans ? t[i] : near(t[i])), put(IMAGE_TURN + 2 + i, leans ? t[i + 2] : near(t[i + 2])), put(IMAGE_STEP + i, reads > 1 ? near(step) : 0);
    put64(IMAGE_FROM + 2 * i, near(.5 * (t[i] + t[i + 2]) + t[i + 4] - (leans ? 0 : beside * step)));
    put64(IMAGE_END + 2 * i, end);
    const double across = (std::fabs(t[i]) + std::fabs(t[i + 2])) * unit;
    w[IMAGE_SHARP + i] = real(std::max(1., 1 / across)), w[IMAGE_SHARP + 2 + i] = real(std::max(1., 2 / across));
  }
  if (leans) {
    for (size_t i = 0; i < 4; ++i) w[IMAGE_GAIN + i] = real(t[i] * unit);
    w[IMAGE_COPIES] = copies - k, w[IMAGE_GRAIN] = real(2 * std::sqrt(std::fabs(to_px[0] * to_px[3] - to_px[1] * to_px[2])));
    w[IMAGE_READS] = 1;
    if (image.light) w[IMAGE_FLAGS] |= IMAGE_LIGHT | (k ? 0u : IMAGE_CODES);
    at.copies[0] = store.chain(image, k, resources);
    return at;
  }
  at.copies[0] = store.later(image, k, resources);
  if (share > 0) at.copies[1] = store.later(image, k + 1, resources);
  w[IMAGE_PITCH] = ImageCopy::pitch(at.copies[0]->width), w[IMAGE_COARSER] = share > 0 ? ImageCopy::pitch(at.copies[1]->width) : 0;
  return at;
}

// ------------------------------------------------------------------ a pixel: coverage2d_image.slang has the same operations, in the same order
namespace {
using F4 = std::array<float, 4>;

enum class Weigh { Cubic, Square, Spread };  // a B-spline's, all above 0, for image_spread
F4 weights(float t, Weigh how, float sharp) {
  if (how == Weigh::Spread) {
    const float e = 1.f - t, tt = t * t, ee = e * e;
    return {(ee * e) * 0x1.555556p-3f, (.5f * t - 1.f) * tt + 0x1.555556p-1f, (.5f * e - 1.f) * ee + 0x1.555556p-1f, (tt * t) * 0x1.555556p-3f};
  }
  if (how == Weigh::Square) {
    const float to = std::clamp((t - .5f) * sharp + .5f, 0.f, 1.f);
    return {0, 1.f - to, to, 0};
  }
  return {((-.5f * t + 1.f) * t - .5f) * t, ((1.5f * t - 2.5f) * t) * t + 1.f, ((-1.5f * t + 2.f) * t + .5f) * t, ((.5f * t - .5f) * t) * t};
}

// `at` brought into the image, which is `side` long and repeats or, by `wrap`, is mirrored past it.
int64_t wrapped(int64_t at, int64_t side, uint32_t wrap) {
  if (wrap == 0) return at;
  const int64_t again = wrap == IMAGE_REFLECT ? 2 * side : side;
  at -= int64_t(std::floor(float(at) / float(again))) * again;  // off by one at most, however it is rounded
  if (at < 0) at += again;
  else if (at >= again) at -= again;
  return at > side ? again - at : at;
}

using Seen = std::array<float, 5>;  // with Weigh::Spread the fourth is four times blue's square, and the fifth those of red and green
enum class Holds { Numbers, Light, Codes };  // with IMAGE_LIGHT, and of the copy that is in codes
float lit(float v, float alpha) { return alpha > 0.f ? reads::light_of(std::clamp(v * reads::inverse(alpha), 0.f, 1.f)) * alpha : 0.f; }
Seen read(const uint32_t* copy, size_t pitch, int64_t u, int64_t v, uint32_t bits, int64_t far_u, int64_t far_v, Weigh how, float sharp_u, float sharp_v, Holds holds = Holds::Numbers) {
  const int64_t half = int64_t(1) << (bits - 1);
  const int64_t x = std::clamp(u, -half, far_u + half) - half, y = std::clamp(v, -half, far_v + half) - half;
  const auto part = [&](int64_t at) { return std::bit_cast<float>(uint32_t(at) << (32 - bits) >> 9 | 0x3f800000u) - 1.f; };
  const F4 p = weights(part(x), how, sharp_u), q = weights(part(y), how, sharp_v);
  const int i = int(x >> bits) - 1, j = int(y >> bits) - 1;
  Seen out{};
  for (int m = 0; m < 4; ++m)
    for (size_t k = 0; k < (how == Weigh::Spread ? 5u : 4u); ++k) {
      const auto at = [&](int n) {
        const size_t word = size_t(j + m + IMAGE_BEFORE) * pitch + size_t(i + n + IMAGE_BEFORE);
        if (holds != Holds::Numbers) {
          const auto part = [&](size_t of) { return float(copy[2 * word + of / 2] >> (16 * (of % 2)) & 65535u); };
          return holds == Holds::Codes && how == Weigh::Square && k < 3 ? lit(part(k), part(3)) : part(k);  // its pixels' sides are the output's to mix
        }
        const uint32_t v = copy[word];
        if (how != Weigh::Spread || k < 3) return float(v >> (8 * k) & 255u);
        const uint32_t r = v & 255u, g = v >> 8 & 255u, b = v >> 16 & 255u, apart = v >> 24;
        return k == 3 ? float(4u * (b * b) + apart * apart) : float(r * r + g * g);
      };
      const float along = ((p[0] * at(0) + p[1] * at(1)) + p[2] * at(2)) + p[3] * at(3);
      out[k] = m ? out[k] + q[size_t(m)] * along : q[0] * along;
    }
  if (holds == Holds::Codes && how != Weigh::Square)
    for (size_t k = 0; k < 3; ++k) out[k] = lit(out[k], out[3]);
  return out;
}

// What the reads' sum, of 255ths, is as a colour.
constexpr float kCode = 1.f / 255, kAlpha = kCode * (1 + 0x1p-20f);  // so that alphas of one, weighed, are one
C4 shown(Seen sum, uint32_t flags, const F4& tint) {
  for (size_t i = 0; i < 4; ++i) sum[i] = sum[i] * (i == 3 ? kAlpha : kCode);
  const float alpha = flags & IMAGE_OPAQUE ? 1.f : std::clamp(sum[3], 0.f, 1.f);
  C4 out;
  for (size_t i = 0; i < 4; ++i) {
    const float c = flags & IMAGE_TINTED ? (flags & IMAGE_INVERSE ? 1.f - alpha : alpha) : i == 3 ? alpha : std::clamp(sum[i], 0.f, alpha);
    out[i] = reads::fixed(c * tint[i]);
  }
  return out;
}

// One on a plane, where the pixel spans what `turn` gains it at rest: which of its copies the pixel reads, and how.
struct Lean {
  std::array<float, 2> sharp;
  uint32_t level;
  float share, side, long_;  // `side`: the step from one read to the next, in the image's pixels of the first copy
  reads::Ellipse e;
};
Lean lean_of(const PlacedPicture& p, const RestPlace& at, Weigh how) {
  const auto& w = p.place;
  const auto real = [&](size_t k) { return std::bit_cast<float>(w[k]); };
  const F4 m = reads::through(at.turn, {real(IMAGE_GAIN), real(IMAGE_GAIN + 1), real(IMAGE_GAIN + 2), real(IMAGE_GAIN + 3)});
  Lean l;
  l.e = reads::ellipse_of(m);
  // For its spread, a copy with two pixels to the output's, as place_image has it.
  const float two = how == Weigh::Spread ? 2.f : 1.f, per = how == Weigh::Spread ? .5f : 1.f;
  const float side = std::max(std::max(1.f, l.e.least * per), (l.e.most * IMAGE_LONGEST) * per);
  l.level = std::min((std::bit_cast<uint32_t>(side) >> 23) - 127, w[IMAGE_COPIES] - 1);
  const float unit = std::bit_cast<float>((127 - l.level) << 23), own = side * unit;  // of that copy
  l.share = l.level + 1 < w[IMAGE_COPIES] ? std::min((own * own - 1.f) * (1.f / 3), 1.f) : 0.f;
  l.side = two * side, l.long_ = std::max(1.f, l.e.most * reads::inverse(l.side));
  const float across = (std::fabs(m[0]) + std::fabs(m[2])) * unit, down = (std::fabs(m[1]) + std::fabs(m[3])) * unit;
  l.sharp = {reads::inverse(across + 0x1p-20f), reads::inverse(down + 0x1p-20f)};  // clamped at each copy
  return l;
}
// The pixel's middle in the image.
std::array<int64_t, 2> middle_of(const PlacedPicture& p, float px, float py) {
  const auto& w = p.place;
  const auto wide = [&](size_t at) { return int64_t(uint64_t(w[at + 1]) << 32 | w[at]); };
  const auto gain = [&](size_t at, int64_t by) { return int64_t(int32_t(w[at])) * by; };
  const int64_t x = int64_t(std::floor(px * 256.f + .5f)), y = int64_t(std::floor(py * 256.f + .5f));  // in 256ths
  return {((gain(IMAGE_TURN, x) + gain(IMAGE_TURN + 2, y)) >> 8) + wide(IMAGE_FROM), ((gain(IMAGE_TURN + 1, x) + gain(IMAGE_TURN + 3, y)) >> 8) + wide(IMAGE_FROM + 2)};
}

// What the pixel sees of one on a plane, in 65535ths for colour and 255ths for numbers.
Seen lean(const PlacedPicture& p, const RestPlace& at, Weigh how) {
  const auto& w = p.place;
  const auto wide = [&](size_t k) { return int64_t(uint64_t(w[k + 1]) << 32 | w[k]); };
  const uint32_t flags = w[IMAGE_FLAGS], bits = IMAGE_BITS(flags);
  const auto [sharp, level, share, side, long_, e] = lean_of(p, at, how);
  const float beside = std::ceil((long_ - 1.f) * .5f), last = (long_ + 1.f) * .5f - beside;
  const auto step_of = [&](float v) { return int64_t(std::floor((v * side) * 256.f + .5f)) << (bits - 8); };
  const int64_t du = step_of(e.x), dv = step_of(e.y);
  auto [u, v] = middle_of(p, at.x, at.y);
  u -= int64_t(beside) * du, v -= int64_t(beside) * dv;
  const int64_t far_u = wide(IMAGE_END), far_v = wide(IMAGE_END + 2);
  const uint32_t reads = 2 * uint32_t(beside) + 1;
  const uint32_t* const all = p.copies[0]->operator->()->words.data();
  Seen sum{};
  for (uint32_t k = 0; k < reads; ++k, u += du, v += dv) {
    const int64_t s = wrapped(u, far_u, IMAGE_WRAP_U(flags)), t = wrapped(v, far_v, IMAGE_WRAP_V(flags));
    const auto of = [&](uint32_t n, float by) {
      return read(all + all[2 * n], all[2 * n + 1], s, t, bits + n, far_u, far_v, how, std::max(1.f, sharp[0] * by), std::max(1.f, sharp[1] * by), !(flags & IMAGE_LIGHT) ? Holds::Numbers : n == 0 && (flags & IMAGE_CODES) ? Holds::Codes : Holds::Light);
    };
    Seen c = of(level, 1.f);
    if (share != 0.f) {
      const Seen b = of(level + 1, 2.f);
      for (size_t i = 0; i < 5; ++i) c[i] = (1.f - share) * c[i] + share * b[i];
    }
    const float counts = reads == 1 ? 1.f : k == 0 || k + 1 == reads ? last : 1.f;
    for (size_t i = 0; i < 5; ++i) sum[i] = sum[i] + counts * c[i];
  }
  if (reads != 1)
    for (float& c : sum) c = c * reads::inverse(long_);
  return sum;
}

// What the pixel sees of it, each number up to 255.
Seen mean_at(const PlacedPicture& p, float px, float py, Weigh how) {
  const auto& w = p.place;
  const auto real = [&](size_t at) { return std::bit_cast<float>(w[at]); };
  const auto wide = [&](size_t at) { return int64_t(uint64_t(w[at + 1]) << 32 | w[at]); };
  const uint32_t flags = w[IMAGE_FLAGS], bits = IMAGE_BITS(flags), reads = w[IMAGE_READS];
  const float share = real(IMAGE_SHARE);
  auto [u, v] = middle_of(p, px, py);  // of its first read
  const int64_t far_u = wide(IMAGE_END), far_v = wide(IMAGE_END + 2);
  Seen sum{};
  for (uint32_t k = 0; k < reads; ++k, u += int32_t(w[IMAGE_STEP]), v += int32_t(w[IMAGE_STEP + 1])) {
    const int64_t s = wrapped(u, far_u, IMAGE_WRAP_U(flags)), t = wrapped(v, far_v, IMAGE_WRAP_V(flags));
    const ImageCopy& finer = **p.copies[0];
    Seen c = read(finer.words.data(), finer.pitch(), s, t, bits, far_u, far_v, how, real(IMAGE_SHARP), real(IMAGE_SHARP + 1));
    if (share != 0) {  // half as large, so its coordinates have a bit more below a pixel
      const ImageCopy& coarser = **p.copies[1];
      const Seen b = read(coarser.words.data(), coarser.pitch(), s, t, bits + 1, far_u, far_v, how, real(IMAGE_SHARP + 2), real(IMAGE_SHARP + 3));
      for (size_t i = 0; i < 5; ++i) c[i] = (1.f - share) * c[i] + share * b[i];
    }
    const float counts = k == 0 || k + 1 == reads ? real(IMAGE_LAST) : 1.f;
    for (size_t i = 0; i < 5; ++i) sum[i] = reads == 1 ? c[i] : sum[i] + counts * c[i];
  }
  if (reads != 1)
    for (float& c : sum) c = c * real(IMAGE_PER);
  return sum;
}
}  // namespace

std::array<float, 5> image_spread(const PlacedPicture& p, const PixelPlace& place) {
  Seen sum = place.leans ? lean(p, place.at, Weigh::Spread) : mean_at(p, place.at.x, place.at.y, Weigh::Spread);
  for (size_t i = 0; i < 4; ++i) sum[i] = sum[i] * kCode;
  sum[3] = (sum[3] * kCode) * .25f, sum[4] = sum[4] * (kCode * kCode);  // by one number: a compiler makes one of two
  return sum;
}

// Where the reads of image_spread lie, and what each counts, of the finer copy: the coarser one's pixels are means of strokes.
namespace {
struct ImageReads {
  std::array<int64_t, 2> at, step;
  uint32_t reads, bits;
  float per, last;  // what a read counts, and the first and the last beside the others
  const uint32_t* copy;
  size_t pitch;
};
ImageReads reads_of(const PlacedPicture& p, const PixelPlace& place) {
  const auto& w = p.place;
  ImageReads out{.at = middle_of(p, place.at.x, place.at.y), .step = {int32_t(w[IMAGE_STEP]), int32_t(w[IMAGE_STEP + 1])}, .reads = w[IMAGE_READS], .bits = IMAGE_BITS(w[IMAGE_FLAGS]),
                 .per = std::bit_cast<float>(w[IMAGE_PER]), .last = std::bit_cast<float>(w[IMAGE_LAST]), .copy = (**p.copies[0]).words.data(), .pitch = 0};
  if (!place.leans) out.pitch = (**p.copies[0]).pitch();
  else {
    const Lean l = lean_of(p, place.at, Weigh::Spread);
    const float beside = std::ceil((l.long_ - 1.f) * .5f);
    const auto step_of = [&](float v) { return int64_t(std::floor((v * l.side) * 256.f + .5f)) << (out.bits - 8); };
    out.step = {step_of(l.e.x), step_of(l.e.y)};
    for (size_t i = 0; i < 2; ++i) out.at[i] -= int64_t(beside) * out.step[i];
    out.reads = 2 * uint32_t(beside) + 1, out.per = reads::inverse(l.long_), out.last = (l.long_ + 1.f) * .5f - beside, out.bits += l.level;
    out.pitch = out.copy[2 * l.level + 1], out.copy += out.copy[2 * l.level];
  }
  if (out.reads == 1) out.per = out.last = 1;
  return out;
}
}  // namespace

TwoStrokes image_two(const PlacedPicture& p, const PixelPlace& place, float mx, float my) {
  const auto& w = p.place;
  const std::array far{int64_t(uint64_t(w[IMAGE_END + 1]) << 32 | w[IMAGE_END]), int64_t(uint64_t(w[IMAGE_END + 3]) << 32 | w[IMAGE_END + 2])};
  const std::array wrap{IMAGE_WRAP_U(w[IMAGE_FLAGS]), IMAGE_WRAP_V(w[IMAGE_FLAGS])};
  const ImageReads walk = reads_of(p, place);
  const int64_t half = int64_t(1) << (walk.bits - 1);
  // The stroke that lies the farthest from there, of all that the reads take. One that a read hardly counts lies mostly in the next
  // pixel, and so do most of an end read's: what a read counts is taken twice.
  const auto farthest = [&](float fx, float fy) {
    std::array<float, 3> best{};
    float most = -1;
    auto at = walk.at;
    for (uint32_t k = 0; k < walk.reads; ++k, at[0] += walk.step[0], at[1] += walk.step[1]) {
      std::array<int, 2> first;
      std::array<F4, 2> by;
      for (size_t i = 0; i < 2; ++i) {
        const int64_t in = std::clamp(wrapped(at[i], far[i], wrap[i]), -half, far[i] + half) - half;
        first[i] = int(in >> walk.bits) - 1 + IMAGE_BEFORE, by[i] = weights(std::bit_cast<float>(uint32_t(in) << (32 - walk.bits) >> 9 | 0x3f800000u) - 1.f, Weigh::Spread, 1);
      }
      const float own = (k == 0 || k + 1 == walk.reads ? walk.last : 1.f) * walk.per, counts = (own * own) * 40.f;
      for (uint32_t i = 0; i < 16; ++i) {
        const uint32_t c = walk.copy[size_t(first[1] + int(i >> 2)) * walk.pitch + size_t(first[0] + int(i & 3u))];
        const std::array one{float(c & 255u) * kCode, float(c >> 8 & 255u) * kCode, float(c >> 16 & 255u) * kCode};
        const float dx = one[0] - fx, dy = one[1] - fy, off = (dx * dx + dy * dy) * std::min((by[0][i & 3u] * by[1][i >> 2]) * counts, 1.f);
        if (off > most) most = off, best = one;
      }
    }
    return best;
  };
  TwoStrokes out;
  out.first = farthest(mx, my);
  out.second = farthest(out.first[0], out.first[1]);
  const float dx = out.first[0] - out.second[0], dy = out.first[1] - out.second[1];
  out.share = std::clamp(((mx - out.second[0]) * dx + (my - out.second[1]) * dy) * reads::inverse((dx * dx + dy * dy) + 0x1p-60f), 0.f, 1.f);
  return out;
}

C4 image_at(const PlacedPicture& p, const std::array<float, 4>& tint, const PixelPlace& place) {
  const uint32_t flags = p.place[IMAGE_FLAGS];
  const Weigh how = flags & IMAGE_SQUARE ? Weigh::Square : Weigh::Cubic;
  if (!place.leans) return shown(mean_at(p, place.at.x, place.at.y, how), flags, tint);
  const Seen sum = lean(p, place.at, how);
  if (!(flags & IMAGE_LIGHT)) return shown(sum, flags, tint);
  const float alpha = flags & IMAGE_OPAQUE ? 1.f : std::clamp(sum[3] * ((1 + 0x1p-20f) / 65535), 0.f, 1.f);
  if (!(alpha > 0)) return kClear;
  const float per = reads::inverse(alpha) * (1.f / 65535);
  C4 out;
  for (size_t k = 0; k < 3; ++k) out[k] = reads::fixed((reads::code_of(std::clamp(sum[k] * per, 0.f, 1.f)) * alpha) * tint[k]);
  out[3] = reads::fixed(alpha * tint[3]);
  return out;
}
C4 image_at(const PlacedPicture& p, const std::array<float, 4>& tint, float px, float py) {
  const RestPlace here{px, py};
  return image_at(p, tint, {here, here});
}
std::array<float, 2> grain_at(const PlacedPicture& p, const PixelPlace& place) {
  const C4 of = image_at(p, {1, 1, 1, 1}, place);
  float left = 1;
  if (const auto& m = place.at.turn; place.leans) {
    const float area = std::fabs(m[0] * m[3] - m[1] * m[2]) + 0x1p-60f, wide = std::bit_cast<float>(p.place[IMAGE_GRAIN]);
    left = std::clamp(wide * reads::inverse_root(area), 0.f, 1.f);
  }
  return {float(((of[0] + of[1]) + of[2]) >> 4) * (1.f / 3145728), left};
}

}  // namespace palladion::render::coverage2d
