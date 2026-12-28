#include "palladion/render/coverage2d/outline.h"
#include "palladion/render/coverage2d/stroke_sides.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <utility>

#include "palladion/scene/compose.h"

namespace palladion::render::coverage2d::sides {
namespace {
__attribute__((always_inline)) inline void ends(const SidesCurve& q, float r, uint n, curve::Point* to) {
  for (uint at = 1; at < n; at += 8) {  // always eight, some of them too many, so that short sides take lanes too
    float x[8], y[8];
    for (uint j = 0; j < 8; ++j) {
      const curve::Point p = sides_end(q, r, n, at + j);
      x[j] = p.x, y[j] = p.y;
    }
    for (uint j = 0; j < std::min(n - at, 8u); ++j) to[at - 1 + j] = {x[j], y[j]};
  }
}
void plain(const SidesCurve& q, float r, uint n, curve::Point* to) { ends(q, r, n, to); }
#if defined(__x86_64__)
__attribute__((target("avx2"))) void avx2(const SidesCurve& q, float r, uint n, curve::Point* to) { ends(q, r, n, to); }
#endif
}  // namespace
void sides_ends(const SidesCurve& q, float r, uint n, curve::Point* to) {
#if defined(__x86_64__)
  static const bool found = __builtin_cpu_supports("avx2");
  if (found) return avx2(q, r, n, to);
#endif
  plain(q, r, n, to);
}
}  // namespace palladion::render::coverage2d::sides

namespace palladion::render::coverage2d {
namespace {

using ShapeBits = std::array<uint32_t, sizeof(OutlineKey::Shape) / 4>;
static_assert(sizeof(ShapeBits) == sizeof(OutlineKey::Shape));

constexpr float kCairoStep = 0x1p-8f;  // px: one step of Cairo's 24.8 grid

// The camera's linear part is k times a rotation, within the slack.
bool uniform(const scene::Affine2d& m, double k) {
  const double off = kCameraSlack * k;
  return k > 0 && std::isfinite(k) && std::fabs(m[0] - m[3]) <= off && std::fabs(m[1] + m[2]) <= off &&
         std::fabs(m[0] * m[0] + m[1] * m[1] - k * k) <= 2 * off * k;
}

curve::Cap cap(schema::LineCap c) {
  return c == schema::LineCap::Square ? curve::Cap::Square :
         c == schema::LineCap::Round  ? curve::Cap::Round : curve::Cap::Butt;
}

// Frame units, y up from the middle, to px, y down from the corner.
std::array<double, 6> device(const scene::Affine2d& m, double px, int width, int height) {
  return {px * m[0], -px * m[1], px * m[2], -px * m[3], px * m[4] + .5 * width, .5 * height - px * m[5]};
}

// The draw's transform before it is narrowed, where the description has that.
scene::Affine2d widest(const scene::Draw2& d, const std::optional<scene::OverlayHeader>& header) {
  if (d.place == scene::Place::InView && header) return scene::composed_affine(header->transform, d.placement);
  scene::Affine2d m;
  std::ranges::copy(d.transform, m.begin());
  return m;
}

}  // namespace

bool OutlineKey::operator==(const OutlineKey& o) const {
  return kind == o.kind && path == o.path && std::bit_cast<ShapeBits>(shape) == std::bit_cast<ShapeBits>(o.shape) &&
         closed == o.closed;
}

uint64_t OutlineKey::hash() const {
  uint64_t h;  // the path's own hash is already well mixed
  std::memcpy(&h, path.bytes.data(), sizeof h);
  auto mix = [&](uint64_t v) {
    h = (h ^ v) * 0x9e3779b97f4a7c15u;
    h ^= h >> 32;
  };
  for (uint32_t w : std::bit_cast<ShapeBits>(shape)) mix(w);
  for (uint32_t w : closed) mix(w);
  return h;
}

double camera_step(double k) {
  int e;
  const double m = std::frexp(k, &e);  // exact; m in [1/2, 1)
  if (m == .5) return std::ldexp(1., e - 1);
  constexpr double kRootHalf = 0x1.6a09e667f3bcdp-1;
  return m <= kRootHalf ? std::ldexp(kRootHalf, e) : std::ldexp(1., e);
}

LastMap fill_map(const scene::Draw2& d, const std::optional<scene::OverlayHeader>& header, float px, int width,
                 int height) {
  const auto t = scene::composed_transform(d, header);
  const curve::Affine view{px, 0, 0, -px, float(width) * .5f, float(height) * .5f};
  return last_map(view * curve::Affine{t[0], t[1], t[2], t[3], t[4], t[5]},
                  device(widest(d, header), px, width, height), width, height);
}

void plan_stroke(const scene::Draw2& d, const std::optional<scene::OverlayHeader>& header, const scene::Path32& path,
                 float px, int width, int height, float tolerance, StrokePlan& out) {
  auto& [key, to_px] = out;
  auto& s = key.shape;
  key.kind = d.geometry.kind;
  key.path = d.geometry.hash;
  // Every field by name: one added to scene::Stroke stops the build here until
  // the key has it. (Its width is composed below.)
  [[maybe_unused]] const auto& [own_width, join, line_cap, miter_limit] = *d.stroke;
  s.join = uint32_t(join);
  s.cap = uint32_t(cap(line_cap));
  s.miter_limit = miter_limit;
  if (d.place == scene::Place::InView && header && uniform(header->transform, header->stroke_scale)) {
    // Each value is computed in binary64 and narrowed once.
    const auto& h = header->transform;
    const auto& p = d.placement;
    const auto m = scene::composed_affine(h, p);
    const double step = camera_step(header->stroke_scale), at = px;
    s.linear = {float(at * p[0]), float(-at * p[1]), float(at * p[2]), float(-at * p[3])};
    s.width = float(at * d.width_in_view);
    s.tolerance = float(tolerance / step);
    s.closing = float(kCairoStep / step);
    // The camera between two frames whose y points down.
    const auto to = device(m, at, width, height);
    to_px = last_map({float(h[0]), float(-h[1]), float(-h[2]), float(h[3]), float(to[4]), float(to[5])},
                     {h[0], -h[1], -h[2], h[3], to[4], to[5]}, width, height);
  } else {
    const auto t = scene::composed_transform(d, header);
    s.linear = {px * t[0], -px * t[1], px * t[2], -px * t[3]};
    s.width = scene::composed_width(d, header) * px;
    s.tolerance = tolerance;
    s.closing = kCairoStep;
    const auto to = device(widest(d, header), px, width, height);
    to_px = last_map({1, 0, 0, 1, px * t[4] + float(width) * .5f, -px * t[5] + float(height) * .5f},
                     {1, 0, 0, 1, to[4], to[5]}, width, height);
  }
  const auto u = scene::scene_units_map(d);
  curve::closed_subpaths(path.verbs, path.points, {u[0], u[1], u[2], u[3], u[4], u[5]}, key.closed);
}

namespace {
curve::StrokeStyle style_of(const OutlineKey& key, const scene::Path32& path) {
  const auto& s = key.shape;
  curve::StrokeStyle style;
  auto& [width, cap, join, miter_limit, widths] = style;  // all of them, from the key alone, whose path names its widths too
  width = s.width;
  cap = curve::Cap(s.cap);
  join = curve::Join(s.join);
  miter_limit = s.miter_limit;
  widths = path.widths;
  return style;
}
scene::Path32 path_of(const curve::Contours& made) {
  scene::Path32 out;
  out.points.resize(made.points.size());
  for (size_t i = 0; i < made.points.size(); ++i) out.points[i] = {made.points[i].x, made.points[i].y};
  out.verbs.reserve(made.points.size() + made.ends.size());
  size_t at = 0;
  for (uint32_t end : made.ends) {
    out.verbs.push_back(uint8_t(curve::Verb::Move));
    for (++at; at < end; ++at) {
      out.verbs.push_back(uint8_t(made.controls[at] ? curve::Verb::Quad : curve::Verb::Line));
      at += made.controls[at];
    }
    out.verbs.push_back(uint8_t(curve::Verb::Close));
  }
  return out;
}
}  // namespace

const curve::Contours& outline_contours(const OutlineKey& key, const scene::Path32& path, curve::Stroker& by) {
  const auto& s = key.shape;
  return by.outline(path.verbs, path.points, s.linear, key.closed, s.closing, style_of(key, path), s.tolerance);
}
const curve::Contours& outline_sides(const OutlineKey& key, const scene::Path32& path, curve::Stroker& by) {
  const auto& s = key.shape;
  return by.sides(path.verbs, path.points, s.linear, key.closed, s.closing, style_of(key, path), s.tolerance);
}

scene::Path32 build_outline(const OutlineKey& key, const scene::Path32& path) {
  curve::Stroker stroker;
  return path_of(outline_contours(key, path, stroker));
}
Outline build_sides(const OutlineKey& key, const scene::Path32& path) {
  curve::Stroker stroker;
  const auto& made = outline_sides(key, path, stroker);
  return {path_of(made), made.sides, made.curves, made.half};
}

float part_loose(const curve::Contours::Curve& c) {
  float far = 0;
  for (size_t k = 1; k < 4 && c.depth; ++k) far = std::max({far, std::fabs(c.p[k].x - c.p[0].x), std::fabs(c.p[k].y - c.p[0].y)});
  return 0x1p-20f * far;
}
std::array<float, 4> sides_box(const curve::Contours::Curve& c, float half) {
  std::array<float, 4> box{1e30f, 1e30f, -1e30f, -1e30f};
  for (const curve::Point p : c.part()) box = {std::min(box[0], p.x), std::min(box[1], p.y), std::max(box[2], p.x), std::max(box[3], p.y)};
  float most = 0;
  for (const float v : box) most = std::max(most, std::fabs(v));
  const float grow = half + 0x1p-22f * (most + half) + part_loose(c);
  return {box[0] - grow, box[1] - grow, box[2] + grow, box[3] + grow};
}

// ------------------------------------------------------------------ the store
struct OutlineStore::Entry {
  OutlineKey key;
  uint64_t hash;
  Outline outline;
  mutable std::atomic<uint32_t> tables{0};  // that hold it

  size_t bytes() const {
    return sizeof(Entry) + key.closed.capacity() * 4 + outline.path.verbs.capacity() + outline.path.points.capacity() * sizeof(scene::Vec2) +
           outline.sides.capacity() * sizeof(curve::Contours::Side) + outline.curves.capacity() * sizeof(curve::Contours::Curve);
  }
};

// Open addressing, insert only. An entry is complete before its slot is
// published and never changes, so a reader needs one acquire load a probe.
struct OutlineStore::Table {
  Table(size_t n, size_t limit) : slots(std::make_unique<std::atomic<const Entry*>[]>(n)), mask(n - 1), limit(limit) {}
  ~Table() {
    for (size_t i = 0; i <= mask; ++i)
      if (const Entry* e = slots[i].load(std::memory_order_relaxed);
          e && e->tables.fetch_sub(1, std::memory_order_acq_rel) == 1)
        delete e;
  }

  const Entry* find(uint64_t hash, const OutlineKey& key) const {
    for (size_t i = hash & mask;; i = (i + 1) & mask) {
      const Entry* e = slots[i].load(std::memory_order_acquire);
      if (!e || (e->hash == hash && e->key == key)) return e;
    }
  }
  // The entry now in the table under e's key: e, or one that was first.
  // Null when there is no room, which marks the table full. The table holds
  // a reference to what it takes. Room is reserved before anything shows.
  const Entry* insert(const Entry* e) {
    const size_t size = e->bytes();
    auto give_back = [&] {
      count.fetch_sub(1, std::memory_order_relaxed);
      bytes.fetch_sub(size, std::memory_order_relaxed);
    };
    // A quarter of the slots stay free, so that probes end soon.
    const bool slot = count.fetch_add(1, std::memory_order_relaxed) < mask / 4 * 3;
    if (bytes.fetch_add(size, std::memory_order_relaxed) + size > limit || !slot) {
      give_back();
      full.store(true, std::memory_order_relaxed);
      return nullptr;
    }
    e->tables.fetch_add(1, std::memory_order_relaxed);
    for (size_t i = e->hash & mask;; i = (i + 1) & mask) {
      const Entry* there = nullptr;
      if (slots[i].compare_exchange_strong(there, e, std::memory_order_acq_rel, std::memory_order_acquire))
        return e;
      if (there->hash == e->hash && there->key == e->key) {
        e->tables.fetch_sub(1, std::memory_order_relaxed);
        give_back();
        return there;
      }
    }
  }

  std::unique_ptr<std::atomic<const Entry*>[]> slots;
  size_t mask, limit;
  std::atomic<size_t> count{0}, bytes{0};
  std::atomic<bool> full{false};
};

struct OutlineStore::Impl {
  size_t half, slots;
  mutable std::mutex lock;  // of the two pointers; never held for a lookup or a build
  std::shared_ptr<Table> now, before;
  std::atomic<uint64_t> built{0};
};

OutlineStore::OutlineStore(size_t bytes) : impl_(std::make_shared<Impl>()) {
  impl_->half = bytes / 2;
  // An entry is a few hundred bytes at least, so the bytes run out first.
  impl_->slots = std::bit_ceil(std::max<size_t>(bytes / 512, 64));
  impl_->now = std::make_shared<Table>(impl_->slots, impl_->half);
}
OutlineStore::~OutlineStore() = default;

OutlineStore::Reader OutlineStore::read() {
  Reader r;
  r.store_ = impl_;
  std::shared_ptr<Table> dropped;  // freed after the lock
  std::lock_guard hold(impl_->lock);
  if (impl_->now->full)
    dropped = std::exchange(impl_->before,
                            std::exchange(impl_->now, std::make_shared<Table>(impl_->slots, impl_->half)));
  r.now_ = impl_->now;
  r.before_ = impl_->before;
  return r;
}

size_t OutlineStore::bytes() const {
  std::lock_guard hold(impl_->lock);
  return impl_->now->bytes + (impl_->before ? impl_->before->bytes.load() : 0);
}
uint64_t OutlineStore::built() const { return impl_->built; }

OutlineStore::Reader::Got::Got(const Outline* p, std::unique_ptr<const Entry> o, bool b)
    : outline(p), own(std::move(o)), built(b) {}
OutlineStore::Reader::Got::Got(Got&&) noexcept = default;
OutlineStore::Reader::Got::~Got() = default;

OutlineStore::Reader::Got OutlineStore::Reader::get(const OutlineKey& key, const scene::Path32& path) const {
  const uint64_t hash = key.hash();
  if (const Entry* e = now_->find(hash, key)) return {&e->outline, nullptr, false};
  if (before_)
    if (const Entry* e = before_->find(hash, key)) {
      now_->insert(e);  // found again: it outlives the older table
      return {&e->outline, nullptr, false};
    }
  auto made = std::make_unique<Entry>();
  made->key = key;
  made->hash = hash;
  made->outline = build_sides(key, path);
  store_->built.fetch_add(1, std::memory_order_relaxed);
  if (made->bytes() <= store_->half)  // a larger one would push out everything else
    if (const Entry* e = now_->insert(made.get())) {
      if (e == made.get()) made.release();
      return {&e->outline, nullptr, true};
    }
  const auto* outline = &made->outline;
  return {outline, std::move(made), true};
}

}  // namespace palladion::render::coverage2d
