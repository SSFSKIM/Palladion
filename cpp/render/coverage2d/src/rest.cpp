// The place at rest: a draw's net under a camera, as words that every executor reads alike (paint_layout.h).
#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <iterator>
#include <list>
#include <map>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <tuple>
#include <utility>
#include <vector>

#include "palladion/render/coverage2d/maps.h"
#include "palladion/render/coverage2d/paint.h"
#include "palladion/render/coverage2d/sample_layout.h"
#include "reads.h"

namespace palladion::render::coverage2d {
namespace {
using maps::Box;

struct Triangle {
  std::array<double, 3> l1, l2;  // shares as forms of a place in pixels
  std::array<std::array<double, 2>, 3> at, rest;  // its corners, in pixels and at rest
  std::array<uint32_t, 3> corner;
};

double distance(const Triangle& t, double x, double y) {  // of its middle
  return std::hypot((t.at[0][0] + t.at[1][0] + t.at[2][0]) / 3 - x, (t.at[0][1] + t.at[1][1] + t.at[2][1]) / 3 - y);
}
}  // namespace

struct NetStore::Impl {
  using Key = std::tuple<ir::Hash, scene::Affine2d, int, int, bool, size_t>;
  struct Entry {
    Key key;
    std::optional<PlacedNet> net;
    size_t bytes;
  };
  size_t limit, held = 0;
  std::mutex mutex;
  std::list<Entry> order;  // the last used first
  std::map<Key, std::list<Entry>::iterator> entries;
  std::atomic<uint64_t> made{0};
};
NetStore::NetStore(size_t bytes) : impl_(std::make_shared<Impl>()) { impl_->limit = bytes; }
uint64_t NetStore::made() const { return impl_->made; }
std::optional<PlacedNet> NetStore::get(const scene::Rest& rest, const scene::Affine2d& px, int width, int height, bool smooth, size_t pixels) {
  Impl& s = *impl_;
  const Impl::Key key{rest.hash, px, width, height, smooth, pixels};
  {
    std::lock_guard lock(s.mutex);
    if (const auto at = s.entries.find(key); at != s.entries.end()) {
      s.order.splice(s.order.begin(), s.order, at->second);
      return at->second->net;
    }
  }
  auto net = place_net(rest, px, width, height, smooth, pixels);
  ++s.made;
  std::list<Impl::Entry> gone;  // freed outside the lock
  std::lock_guard lock(s.mutex);
  if (s.entries.contains(key)) return net;
  s.order.push_front({key, net, sizeof(Impl::Entry) + (net ? net->words.size() * 4 : 0)});
  s.entries.emplace(key, s.order.begin()), s.held += s.order.front().bytes;
  while (s.held > s.limit && s.order.size() > 1) {
    s.held -= s.order.back().bytes, s.entries.erase(s.order.back().key);
    gone.splice(gone.begin(), s.order, std::prev(s.order.end()));
  }
  return net;
}

uint32_t Nets::add(const scene::Rest& rest, const scene::Affine2d& px, int width, int height, bool smooth, NetStore* kept, size_t pixels) {
  for (const auto& [hash, map, w, h, is_smooth, count, at] : known_)
    if (hash == rest.hash && map == px && w == width && h == height && is_smooth == smooth && count == pixels) return at;
  auto net = kept ? kept->get(rest, px, width, height, smooth, pixels) : place_net(rest, px, width, height, smooth, pixels);
  if (net) placed.push_back(std::move(*net));
  known_.emplace_back(rest.hash, px, width, height, smooth, pixels, net ? uint32_t(placed.size()) : 0);
  return std::get<6>(known_.back());
}

namespace {
// A map of tiles (CREASES_*), those from x0, y0 up to and with x1, y1.
class Creases {
 public:
  Creases(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) : x0_(x0), y0_(y0), pitch_((x1 - x0 + 32) / 32), words_{x0 | y0 << 16, (x1 - x0 + 1) | (y1 - y0 + 1) << 16} {
    words_.resize(CREASES_BITS + size_t(pitch_) * (y1 - y0 + 1));
  }
  void set(uint32_t x, uint32_t y) { words_[CREASES_BITS + size_t(y - y0_) * pitch_ + (x - x0_) / 32] |= 1u << ((x - x0_) % 32), any_ = true; }
  uint32_t put(std::vector<uint32_t>& to) const {  // the word that it begins at; 0: it has none, and is left out
    if (!any_) return 0;
    const size_t at = to.size();
    to.insert(to.end(), words_.begin(), words_.end());
    return uint32_t(at);
  }

 private:
  uint32_t x0_, y0_, pitch_;
  std::vector<uint32_t> words_;
  bool any_ = false;
};
}  // namespace

std::optional<PlacedNet> place_net(const scene::Rest& rest, const scene::Affine2d& px, int width, int height, bool smooth, size_t pixels) {
  if (!rest.net || rest.corners.size() != rest.net->places.size()) throw std::invalid_argument("coverage2d: a net without its corners");
  const auto too_many = [] { throw std::length_error("coverage2d: too many words in a net"); };
  if (rest.net->triangles.size() / 3 > UINT32_MAX / TRIANGLE_WORDS) too_many();
  const scene::Affine2d to = maps::after(px, rest.place);
  std::vector<std::array<double, 2>> corners(rest.corners.size());
  for (size_t i = 0; i < corners.size(); ++i) {
    const double x = double(rest.corners[i][0]), y = double(rest.corners[i][1]);
    corners[i] = {to[0] * x + to[2] * y + to[4], to[1] * x + to[3] * y + to[5]};
  }
  const auto side = [](const std::array<std::array<double, 2>, 3>& p) {  // the longest
    double longest = 0;
    for (size_t k = 0; k < 3; ++k) {
      const double x = p[k][0] - p[(k + 1) % 3][0], y = p[k][1] - p[(k + 1) % 3][1];
      longest = std::max(longest, x * x + y * y);
    }
    return std::sqrt(longest);
  };
  static thread_local std::vector<Triangle> all;
  all.clear();
  all.reserve(rest.net->triangles.size() / 3);
  double now = 0, then = 0;
  std::array<double, 2> turns{};  // how much of it goes round as it did at rest, and how much the other way
  double first = 0;               // which way round the first is at rest, as they all are here
  std::array<double, 3> square{};  // the sum of J^T J times the area at rest: xx, xy, yy
  Box own{INFINITY, INFINITY, -INFINITY, -INFINITY}, seen = own;
  for (size_t i = 0; i + 2 < rest.net->triangles.size(); i += 3) {
    Triangle t;
    for (size_t k = 0; k < 3; ++k) {
      const uint32_t c = rest.net->triangles[i + k];
      if (c >= corners.size()) throw std::invalid_argument("coverage2d: a net's triangle without a corner");
      t.at[k] = corners[c], t.rest[k] = {double(rest.net->places[c][0]), double(rest.net->places[c][1])}, t.corner[k] = c;
    }
    const auto twice = [](const auto& p) { return (p[1][0] - p[0][0]) * (p[2][1] - p[0][1]) - (p[1][1] - p[0][1]) * (p[2][0] - p[0][0]); };
    double area = twice(t.at), before = twice(t.rest);
    // Without a height that single precision can hold beside its length, or without a place.
    if (const double longest = side(t.at); !(std::fabs(area) > 0 && std::fabs(area) >= longest * std::max(1e-3, 1e-6 * longest) && std::fabs(area) <= 1e18)) continue;
    if (first == 0) first = before;
    if (before * first < 0) std::swap(t.at[1], t.at[2]), std::swap(t.rest[1], t.rest[2]), std::swap(t.corner[1], t.corner[2]), area = -area, before = -before;
    const double ax = t.at[0][0], ay = t.at[0][1];
    const double bx = (t.at[2][1] - ay) / area, by = (ax - t.at[2][0]) / area, cx = (ay - t.at[1][1]) / area, cy = (t.at[1][0] - ax) / area;
    t.l1 = {bx, by, -(bx * ax + by * ay)}, t.l2 = {cx, cy, -(cx * ax + cy * ay)};
    now += .5 * std::fabs(area), turns[area < 0] += std::fabs(before);
    if (std::fabs(before) > 0) {  // J takes the triangle at rest to its place in pixels
      const double ux = t.rest[1][0] - t.rest[0][0], uy = t.rest[1][1] - t.rest[0][1], vx = t.rest[2][0] - t.rest[0][0], vy = t.rest[2][1] - t.rest[0][1];
      std::array<double, 2> jx, jy;
      for (size_t k = 0; k < 2; ++k) {
        const double p = t.at[1][k] - t.at[0][k], q = t.at[2][k] - t.at[0][k];
        jx[k] = (p * vy - q * uy) / before, jy[k] = (q * ux - p * vx) / before;
      }
      const double counts = std::fabs(before);
      then += counts;
      square[0] += counts * (jx[0] * jx[0] + jx[1] * jx[1]), square[1] += counts * (jx[0] * jy[0] + jx[1] * jy[1]), square[2] += counts * (jy[0] * jy[0] + jy[1] * jy[1]);
    }
    for (size_t k = 0; k < 3; ++k) {
      own = {std::min(own[0], t.at[k][0]), std::min(own[1], t.at[k][1]), std::max(own[2], t.at[k][0]), std::max(own[3], t.at[k][1])};
      seen = {std::min(seen[0], t.rest[k][0]), std::min(seen[1], t.rest[k][1]), std::max(seen[2], t.rest[k][0]), std::max(seen[3], t.rest[k][1])};
    }
    all.push_back(t);
  }
  // A row that is squashed to less than a quarter of a pixel across, as where a limb bends at once, has no place to show: what lies beside goes on.
  // Under a form's light, one of less than a pixel: its lean, which is of no side of the limb, would be in that of its neighbours.
  // Whether or not the net has folded over: a row is as thin just before, and a figure must not change at once.
  if (then > 0) {
    const double size = std::sqrt(2 * now / then), thin = smooth ? 1. : .25;
    const auto high = [&](const std::array<std::array<double, 2>, 3>& p) {
      return std::fabs((p[1][0] - p[0][0]) * (p[2][1] - p[0][1]) - (p[1][1] - p[0][1]) * (p[2][0] - p[0][0])) / side(p);
    };
    const auto squashed = [&](const Triangle& t) { return high(t.at) < std::min(thin, .25 * size * high(t.rest)); };
    if (!std::ranges::all_of(all, squashed)) std::erase_if(all, squashed);
  }
  // The symmetric root of the mean of J^T J.
  const double xx = square[0] / then, xy = square[1] / then, yy = square[2] / then, root = std::sqrt(std::max(0., xx * yy - xy * xy)), by = 1 / std::sqrt(xx + yy + 2 * root);
  const scene::Affine2d stretch{(xx + root) * by, -xy * by, xy * by, -(yy + root) * by, 0, 0};  // y down
  if (all.empty() || !(then > 0) || !maps::inverse(stretch)) return std::nullopt;

  PlacedNet net;
  net.frame = maps::after(stretch, {1, 0, 0, 1, -.5 * (seen[0] + seen[2]), -.5 * (seen[1] + seen[3])});
  // What lies outside of the net goes on for a while past it.
  net.box = maps::widened(maps::mapped(net.frame, seen), 64, 64);

  int shift = now < 200. * double(all.size()) ? 3 : 4;
  if (pixels) {
    // Bound both the cells and the pairs. Even a net folded over itself many times costs the picture and the triangles.
    const double budget = double(std::clamp<size_t>(pixels / 32, 256, 1 << 17));
    const auto work = [&](int s) {
      const double cell = 1 << s;
      const auto across = [&](double a, double b, int end) {
        return std::floor(std::clamp(b, 0., double(end - 1)) / cell) - std::floor(std::clamp(a, 0., double(end - 1)) / cell) + 1;
      };
      if (across(own[0], own[2], width) * across(own[1], own[3], height) > budget) return true;
      double left = 4 * (budget + double(all.size()));
      for (const auto& t : all) {
        const auto span = [&](size_t k, int end) {
          const auto [a, b] = std::minmax({t.at[0][k], t.at[1][k], t.at[2][k]});
          return across(a - 2, b + 2, end);
        };
        left -= span(0, width) * span(1, height);
        if (left < 0) return true;
      }
      return false;
    };
    while (shift < 20 && work(shift)) ++shift;
  }
  const int kCell = 1 << shift;
  const auto cells = [&](double from, double to, int end) {  // the cells over a stretch, of those of the frame
    const int most = (end - 1) / kCell;
    const int a = int(std::clamp(std::floor(from / kCell), 0., double(most))), b = int(std::clamp(std::floor(to / kCell), 0., double(most)));
    return std::array{a, b};
  };
  const auto [x0, x1] = cells(own[0], own[2], width);
  const auto [y0, y1] = cells(own[1], own[3], height);
  const uint32_t columns = uint32_t(x1 - x0 + 1), rows = uint32_t(y1 - y0 + 1);
  const size_t cell_count = size_t(columns) * rows;
  if (cell_count > (UINT32_MAX - NET_HEADER) / 2) too_many();
  const size_t list = NET_HEADER + 2 * cell_count;
  // The triangles that a place in a cell can lie in, up to the slack: pairs by triangle, then the cells' lists in one.
  static thread_local std::vector<std::array<uint32_t, 2>> pairs;
  size_t many = 0;  // of them, so far
  std::vector<uint32_t> ends(cell_count, 0);  // how many each cell has, then where its next goes
  // Where each triangle of a cell would have the cell's middle at rest: near one another, or those of limbs that lie over one another there.
  // x, y, -x and -y, the least of each.
  using F4 = float __attribute__((vector_size(16)));
  static thread_local std::vector<F4> there;
  constexpr float kNone = 0x1p100f;
  there.assign(cell_count, F4{kNone, kNone, kNone, kNone});
  static thread_local std::vector<uint8_t> ways;  // which way round they go: 1, 2, or both
  ways.assign(cell_count, 0);
  for (uint32_t i = 0; i < all.size(); ++i) {
    const Triangle& t = all[i];
    // With some pixels to every side, for those outside of all triangles.
    const auto along = [&](size_t k, int from, int to) {
      const double lo = std::min({t.at[0][k], t.at[1][k], t.at[2][k]}), hi = std::max({t.at[0][k], t.at[1][k], t.at[2][k]});
      return std::array{int(std::clamp((lo - 2) / kCell, double(from), double(to) + 1)), int(std::clamp((hi + 2) / kCell, double(from) - 1, double(to)) + 1) - 1};
    };
    const auto [cx0, cx1] = along(0, x0, x1);
    const auto [cy0, cy1] = along(1, y0, y1);
    if (cx0 > cx1 || cy0 > cy1) continue;
    // Each share is largest at one corner of the cells: at the same one in all of them.
    const std::array<double, 3> l0{-t.l1[0] - t.l2[0], -t.l1[1] - t.l2[1], 1 - t.l1[2] - t.l2[2]};
    const std::array<std::array<double, 3>, 3> l{t.l1, t.l2, l0};
    std::array<double, 3> step, row, down;
    for (size_t s = 0; s < 3; ++s) {
      step[s] = l[s][0] * kCell, down[s] = l[s][1] * kCell;
      row[s] = l[s][0] * (kCell * cx0 + (l[s][0] > 0 ? kCell + 2 : -2)) + l[s][1] * (kCell * cy0 + (l[s][1] > 0 ? kCell + 2 : -2)) + l[s][2];
    }
    F4 middle, across, up;  // of the first cell, and by a cell
    {
      const double ux = t.rest[1][0] - t.rest[0][0], uy = t.rest[1][1] - t.rest[0][1], vx = t.rest[2][0] - t.rest[0][0], vy = t.rest[2][1] - t.rest[0][1];
      const auto by = [&](double a, double b, bool from) {
        const double x = from * t.rest[0][0] + a * ux + b * vx, y = from * t.rest[0][1] + a * uy + b * vy;
        const float p = float(net.frame[0] * x + net.frame[2] * y), q = float(net.frame[1] * x + net.frame[3] * y);
        return F4{p, q, -p, -q};
      };
      const auto share = [&](size_t s) { return l[s][0] * kCell * (cx0 + .5) + l[s][1] * kCell * (cy0 + .5) + l[s][2]; };
      middle = by(share(0), share(1), true), across = by(step[0], step[1], false), up = by(down[0], down[1], false);
    }
    const uint8_t way = t.l1[0] * t.l2[1] - t.l1[1] * t.l2[0] < 0 ? 2 : 1;
    for (int cy = cy0; cy <= cy1; ++cy) {
      const uint32_t first = uint32_t(cy - y0) * columns - uint32_t(x0);
      const double a = row[0] + down[0] * (cy - cy0), b = row[1] + down[1] * (cy - cy0), c = row[2] + down[2] * (cy - cy0);
      const F4 along_row = middle + up * float(cy - cy0);
      const size_t end = many + size_t(cx1 - cx0 + 1);
      if (end > UINT32_MAX - list) too_many();
      if (pairs.size() < end) pairs.resize(std::min(end + many + 1024, UINT32_MAX - list));
      for (int cx = cx0; cx <= cx1; ++cx) {
        const double n = cx - cx0;
        const bool in = (a + step[0] * n >= 0) & (b + step[1] * n >= 0) & (c + step[2] * n >= 0);
        const uint32_t cell = first + uint32_t(cx);
        pairs[many] = {cell, i}, many += in, ends[cell] += in, ways[cell] |= in ? way : 0;
        const F4 at = along_row + across * float(cx - cx0) + float(!in) * kNone, was = there[cell];
        there[cell] = at < was ? at : was;
      }
    }
  }
  // A cell without one has those of the nearest that has some, going from cell to cell.
  std::vector<uint32_t> of(cell_count, UINT32_MAX), next;
  next.reserve(cell_count);
  for (uint32_t c = 0; c < cell_count; ++c)
    if (ends[c]) of[c] = c, next.push_back(c);
  if (next.empty()) {  // the net is out of the frame: the triangle nearest to its middle
    uint32_t best = 0;
    const double x = .5 * width, y = .5 * height;
    for (uint32_t i = 1; i < all.size(); ++i)
      if (distance(all[i], x, y) < distance(all[best], x, y)) best = i;
    pairs.assign(1, {0, best}), many = 1, ends[0] = 1, of[0] = 0, next.push_back(0);
  }
  for (size_t at = 0; next.size() < cell_count; ++at) {
    const uint32_t c = next[at], x = c % columns, y = c / columns;
    const auto give = [&](uint32_t to) {
      if (of[to] == UINT32_MAX) of[to] = of[c], next.push_back(to);
    };
    if (x) give(c - 1);
    if (x + 1 < columns) give(c + 1);
    if (y) give(c - columns);
    if (y + 1 < rows) give(c + columns);
  }

  // Only the triangles that a cell names, in their order.
  const std::span<const std::array<uint32_t, 2>> named(pairs.data(), many);
  std::vector<uint32_t> number(all.size(), UINT32_MAX);
  uint32_t used = 0;
  for (const auto& [cell, i] : named)
    if (number[i] == UINT32_MAX) number[i] = used++;
  std::vector<uint32_t> w;
  const size_t triangles = (list + many + 3) / 4 * 4 + (smooth ? size_t(used) * TRIANGLE_WORDS : 0);
  if (triangles + size_t(used) * TRIANGLE_WORDS > UINT32_MAX) too_many();
  w.assign(triangles + size_t(used) * TRIANGLE_WORDS, 0);
  w[NET_CORNER] = uint32_t(x0 * kCell), w[NET_CORNER + 1] = uint32_t(y0 * kCell), w[NET_COLUMNS] = columns, w[NET_ROWS] = rows, w[NET_SHIFT] = uint32_t(shift);
  w[NET_LIST] = uint32_t(list), w[NET_TRIANGLES] = uint32_t(triangles), w[NET_FOLDED] = turns[0] > 0 && turns[1] > 0 ? turns[1] <= turns[0] ? NET_FOLDS_BACK : NET_FOLDS_ON : 0;
  if (smooth) w[NET_FOLDED] |= NET_SMOOTH;
  // Without a triangle that has folded over, only what comes to lie quite elsewhere on itself, as an arm before a body, lies on itself at all.
  const float apart = turns[0] > 0 && turns[1] > 0 ? NET_CREASE : 4.f * float(kCell);
  // The two sides of a crease that goes through a cell's middle agree there and nowhere else.
  for (uint32_t c = 0, first = 0; c < cell_count; ++c) {
    const F4& t = there[c];
    w[NET_HEADER + 2 * c] = first, w[NET_HEADER + 2 * c + 1] = ends[c] | (ways[c] == 3 || -t[2] - t[0] > apart || -t[3] - t[1] > apart ? NET_LAPS : 0);
    first += std::exchange(ends[c], first);
  }
  using Turn = std::array<double, 4>;  // what places at rest gain by a pixel along x, then along y
  const auto turn = [&](const Triangle& t) {
    const auto& f = net.frame;
    Turn r{};
    for (size_t s = 0; s < 2; ++s) {
      const double x = t.rest[s + 1][0] - t.rest[0][0], y = t.rest[s + 1][1] - t.rest[0][1], u = f[0] * x + f[2] * y, v = f[1] * x + f[3] * y;
      const auto& l = s ? t.l2 : t.l1;
      r[0] += l[0] * u, r[1] += l[0] * v, r[2] += l[1] * u, r[3] += l[1] * v;
    }
    return r;
  };
  static thread_local std::vector<uint32_t> squeezed;  // NET_SQUEEZES, or 0
  squeezed.resize(all.size());
  for (size_t i = 0; i < all.size(); ++i) {
    if (number[i] == UINT32_MAX) continue;
    const Turn by = turn(all[i]);
    const double a = by[0] * by[0] + by[1] * by[1], b = by[0] * by[2] + by[1] * by[3], c = by[2] * by[2] + by[3] * by[3];
    squeezed[i] = .5 * (a + c) + std::sqrt(.25 * (a - c) * (a - c) + b * b) > double(NET_SQUEEZED) * double(NET_SQUEEZED) ? NET_SQUEEZES : 0;
  }
  for (const auto& [cell, i] : named) w[list + ends[cell]++] = number[i], w[NET_HEADER + 2 * cell + 1] |= squeezed[i];
  for (size_t c = 0; c < cell_count; ++c)
    if (of[c] != c) w[NET_HEADER + 2 * c] = w[NET_HEADER + 2 * of[c]], w[NET_HEADER + 2 * c + 1] = w[NET_HEADER + 2 * of[c] + 1];
  uint32_t* to_word = w.data() + triangles;
  const auto real = [&](double v) { *to_word++ = std::bit_cast<uint32_t>(float(v)); };
  for (size_t i = 0; i < all.size(); ++i) {
    if (number[i] == UINT32_MAX) continue;
    const Triangle& t = all[i];
    for (const auto& l : {t.l1, t.l2}) real(l[0]), real(l[1]), real(.5 * (l[0] + l[1]) + l[2]);  // of a pixel's number
    std::array<std::array<double, 2>, 3> r;
    const auto& f = net.frame;
    for (size_t k = 0; k < 3; ++k) r[k] = {f[0] * t.rest[k][0] + f[2] * t.rest[k][1] + f[4] - .5, f[1] * t.rest[k][0] + f[3] * t.rest[k][1] + f[5] - .5};
    real(r[0][0]), real(r[0][1]);
    real(r[1][0] - r[0][0]), real(r[1][1] - r[0][1]), real(r[2][0] - r[0][0]), real(r[2][1] - r[0][1]);
  }
  if (smooth) {
    // Of those about a corner that go round one way: the others are what has folded over there.
    static thread_local std::vector<std::array<Turn, 2>> about;
    about.assign(rest.corners.size(), {});
    const auto back = [](const Triangle& t) { return size_t(t.l1[0] * t.l2[1] - t.l1[1] * t.l2[0] < 0); };
    const auto large = [](const Triangle& t) {
      return std::fabs((t.rest[1][0] - t.rest[0][0]) * (t.rest[2][1] - t.rest[0][1]) - (t.rest[1][1] - t.rest[0][1]) * (t.rest[2][0] - t.rest[0][0]));
    };
    static thread_local std::vector<std::array<double, 2>> much;
    much.assign(rest.corners.size(), {});
    for (const Triangle& t : all) {
      const Turn by = turn(t);
      const double counts = large(t);
      for (const uint32_t c : t.corner) {
        much[c][back(t)] += counts;
        for (size_t i = 0; i < 4; ++i) about[c][back(t)][i] += counts * by[i];
      }
    }
    for (size_t i = 0; i < all.size(); ++i) {
      if (number[i] == UINT32_MAX) continue;
      to_word = w.data() + triangles - size_t(TRIANGLE_WORDS) * (number[i] + size_t(1));
      const Triangle& t = all[i];
      const Turn own = turn(t);
      for (const uint32_t c : t.corner)
        for (size_t k = 0; k < 4; ++k) real(much[c][back(t)] > 0 ? about[c][back(t)][k] / much[c][back(t)] : own[k]);
    }
  }
  // The tiles that have a pixel of a cell with either bit; on a plane, where a pixel is read at one place of each part, with the first.
  if (pixels)
    while (net.tile < uint32_t(kCell) || uint32_t(std::max(width, height)) / net.tile > UINT16_MAX - 1) net.tile *= 2;
  Creases creases(uint32_t(x0 * kCell) / net.tile, uint32_t(y0 * kCell) / net.tile, uint32_t((x1 + 1) * kCell - 1) / net.tile, uint32_t((y1 + 1) * kCell - 1) / net.tile);
  Creases laps = creases;
  for (uint32_t cy = 0; cy < rows; ++cy)
    for (uint32_t cx = 0; cx < columns; ++cx) {
      const uint32_t is = w[NET_HEADER + 2 * (cy * columns + cx) + 1];
      if (!(is & (pixels ? NET_LAPS : NET_LAPS | NET_SQUEEZES))) continue;
      const uint32_t px = (uint32_t(x0) + cx) * uint32_t(kCell), py = (uint32_t(y0) + cy) * uint32_t(kCell), last = uint32_t(kCell) - 1;
      for (uint32_t y = py / net.tile; y <= (py + last) / net.tile; ++y)
        for (uint32_t x = px / net.tile; x <= (px + last) / net.tile; ++x) {
          creases.set(x, y);
          if (is & NET_LAPS) laps.set(x, y);
        }
    }
  net.creases = creases.put(w), net.laps = pixels ? net.creases : laps.put(w);
  net.words = std::move(w);
  return net;
}

// coverage2d_rest.slang.
RestPlace plane_at(std::span<const uint32_t> net, float x, float y) {
  const auto real = [&](size_t i) { return std::bit_cast<float>(net[i]); };
  const auto form = [&](size_t i) { return (real(i) * x + real(i + 1) * y) + real(i + 2); };
  const float per = reads::inverse(std::max(form(PLANE_Q), real(PLANE_LEAST)));
  const auto held = [](float v) { return std::clamp(v, -2.f * NET_FAR, 2.f * NET_FAR); };
  const float u = held(form(PLANE_U) * per), v = held(form(PLANE_V) * per);
  const auto gain = [&](size_t of, float at, size_t along) { return held((real(of + along) - at * real(PLANE_Q + along)) * per); };
  return {u, v, {gain(PLANE_U, u, 0), gain(PLANE_V, v, 0), gain(PLANE_U, u, 1), gain(PLANE_V, v, 1)}};
}

std::optional<std::vector<uint32_t>> plane_words(const scene::OnPlane& plane, const scene::Affine2d& px) {
  const auto back = maps::inverse(px);
  if (!back) return std::nullopt;
  std::vector<uint32_t> words(PLANE_WORDS, 0);
  const auto row = [&](size_t from, size_t to, double less) {  // of a pixel's number, less so much of Q
    const auto& m = *back;
    const double* r = plane.back.data();
    const auto of = [&](size_t k) { return r[from + k] - less * r[6 + k]; };
    const double x = of(0) * m[0] + of(1) * m[1], y = of(0) * m[2] + of(1) * m[3], one = of(0) * m[4] + of(1) * m[5] + of(2);
    for (size_t k = 0; const double v : {x, y, .5 * (x + y) + one}) words[to + k++] = std::bit_cast<uint32_t>(float(v));
  };
  row(6, PLANE_Q, 0), row(0, PLANE_U, .5), row(3, PLANE_V, .5);
  words[PLANE_LEAST] = std::bit_cast<uint32_t>(float(plane.least)), words[PLANE_FINE] = std::bit_cast<uint32_t>(float(plane.fine));
  return words;
}

uint32_t Nets::lean(const scene::OnPlane& plane, const scene::Affine2d& px, int width, int height, uint32_t within) {
  auto words = plane_words(plane, px);
  if (!words) return 0;
  PlacedNet net;
  net.leans = true, net.within = within, net.fine = plane.fine;
  if (const PlacedNet* own = within ? &placed[within - 1] : nullptr; own && own->creases) {
    // A tile's pixels lie on the plane between where its corners' do, and all tiles count where one of those lies behind the eye.
    const uint32_t across = uint32_t(width - 1) / net.tile, down = uint32_t(height - 1) / net.tile;
    Creases creases(0, 0, across, down);
    const auto real = [&](size_t i) { return std::bit_cast<float>((*words)[i]); };
    for (uint32_t ty = 0; ty <= down; ++ty)
      for (uint32_t tx = 0; tx <= across; ++tx) {
        std::array<float, 4> box{INFINITY, INFINITY, -INFINITY, -INFINITY};
        bool behind = false;
        for (uint32_t k = 0; k < 4; ++k) {
          const float x = float(net.tile * (tx + k % 2)), y = float(net.tile * (ty + k / 2));
          behind |= !((real(PLANE_Q) * x + real(PLANE_Q + 1) * y) + real(PLANE_Q + 2) > real(PLANE_LEAST));
          const RestPlace at = plane_at(*words, x, y);
          box = {std::min(box[0], at.x), std::min(box[1], at.y), std::max(box[2], at.x), std::max(box[3], at.y)};
        }
        const auto of = [&](float v) { return uint32_t(std::clamp(v, 0.f, 0x1p30f)) / own->tile; };  // a pixel more to every side, for what is rounded
        if (behind || own->creased_in(own->creases, of(box[0] - 1), of(box[1] - 1), of(box[2] + 1), of(box[3] + 1))) creases.set(tx, ty);
      }
    net.creases = net.laps = creases.put(*words);
  }
  net.words = std::move(*words);
  placed.push_back(std::move(net));
  return uint32_t(placed.size());
}

// coverage2d_rest.slang.
// The square of how far a place is from the stretch that goes from 0 to (ex, ey).
static float off_stretch(float x, float y, float ex, float ey) {
  const float s = std::clamp((x * ex + y * ey) * reads::inverse((ex * ex + ey * ey) + 0x1p-60f), 0.f, 1.f), dx = x - s * ex, dy = y - s * ey;
  return dx * dx + dy * dy;
}

float RestPlaces::Part::place(size_t i) const { return std::clamp((real(6 + i) + l1 * real(8 + i)) + l2 * real(10 + i), -NET_FAR, NET_FAR); }

// Where the drawing is squeezed, a pixel goes over more of it than one place stands for: over so many as the gain by a pixel is, side by side
// the way it is squeezed most, and across. Of a part that has less of the pixel, less.
void RestPlaces::Part::spread() {
  const float xx = real(0) * real(8) + real(3) * real(10), xy = real(0) * real(9) + real(3) * real(11);
  const float yx = real(1) * real(8) + real(4) * real(10), yy = real(1) * real(9) + real(4) * real(11);
  const float a = xx * xx + xy * xy, b = xx * yx + xy * yy, c = yx * yx + yy * yy;
  const float half = .5f * (a - c), square = half * half + b * b, root = square * reads::inverse_root(square + 0x1p-60f);
  const float most = .5f * (a + c) + root, gain = most * reads::inverse_root(most + 0x1p-60f);
  if (gain <= NET_SQUEEZED) return;
  const float less = std::fabs(xx * yy - xy * yx) * reads::inverse(gain), wide = float(counts) * 0x1p-6f;
  const auto many = [&](float g, float limit) { return uint32_t(std::clamp(std::ceil(g * wide - (NET_SQUEEZED - 1.f)), 1.f, limit)); };
  along = std::min(many(gain, NET_ALONG), counts), across = many(less, NET_ACROSS);
  if (along * across > counts) across = 1;
  float dx = half >= 0.f ? half + root : b, dy = half >= 0.f ? b : root - half;
  if (!(dx * dx + dy * dy > 0x1p-40f)) dx = 1.f, dy = 0.f;  // squeezed alike every way
  const float per = wide * reads::inverse_root(dx * dx + dy * dy), one = per * reads::inverse(float(along)), other = per * reads::inverse(float(across));
  steps = {dx * one, dy * one, -(dy * other), dx * other};
}

PixelPlace RestPlaces::at(uint32_t part, uint32_t i, uint32_t& counts) const {
  Part p = parts_[part];
  const uint32_t all = size(part);
  counts = (64 * (i + 1)) / all - (64 * i) / all;
  if (all > 1) {
    const float u = float(i % p.along) - .5f * float(p.along - 1), v = float(i / p.along) - .5f * float(p.across - 1);
    const float ox = u * p.steps[0] + v * p.steps[2], oy = u * p.steps[1] + v * p.steps[3];
    p.l1 = (p.l1 + p.gain[0] * ox) + p.gain[1] * oy, p.l2 = (p.l2 + p.gain[2] * ox) + p.gain[3] * oy;
  }
  return place(p);
}

PixelPlace RestPlaces::place(const Part& p) const {
  PixelPlace r;
  r.on = r.at = on_, r.leans = leans_;
  if (!net_) return r;
  r.at.x = p.place(0), r.at.y = p.place(1);
  if (net_[NET_FOLDED] & NET_SMOOTH) {
    const uint32_t* first_turn = net_ + net_[NET_TRIANGLES] - (p.triangle - (net_ + net_[NET_TRIANGLES])) - TRIANGLE_WORDS;
    const float b = std::clamp(p.l1, 0.f, 1.f), c = std::clamp(p.l2, 0.f, 1.f - b), a = (1.f - b) - c;
    for (size_t k = 0; k < 4; ++k) {
      const auto of = [&](size_t j) { return std::bit_cast<float>(first_turn[4 * j + k]); };
      r.bent[k] = (a * of(0) + b * of(1)) + c * of(2);
    }
  } else {
    for (size_t along = 0; along < 2; ++along)
      for (size_t k = 0; k < 2; ++k) r.bent[2 * along + k] = p.real(along) * p.real(8 + k) + p.real(3 + along) * p.real(10 + k);
  }
  r.at.turn = leans_ ? reads::through(on_.turn, r.bent) : r.bent;
  return r;
}

RestPlaces::RestPlaces(const RestPlace& on, bool leans, std::span<const uint32_t> net) : on_(on), leans_(leans), net_(net.empty() ? nullptr : net.data()) {
  if (!net_) return;
  const float x = on.x, y = on.y;
  const int px = int(std::floor(x)), py = int(std::floor(y));
  const auto cell = [&](int at, uint32_t corner, uint32_t count) { return uint32_t(std::clamp((at - int32_t(corner)) >> net[NET_SHIFT], 0, int32_t(count) - 1)); };
  const uint32_t c = NET_HEADER + 2 * (cell(py, net[NET_CORNER + 1], net[NET_ROWS]) * net[NET_COLUMNS] + cell(px, net[NET_CORNER], net[NET_COLUMNS]));
  const uint32_t first = net[NET_LIST] + net[c], count = net[c + 1] & NET_COUNT, folds = net[NET_FOLDED] & NET_FOLDS;
  const auto in = [&](uint32_t k) {
    Part r{net_ + net[NET_TRIANGLES] + size_t(TRIANGLE_WORDS) * net[first + k]};
    r.l1 = (r.real(0) * x + r.real(1) * y) + r.real(2), r.l2 = (r.real(3) * x + r.real(4) * y) + r.real(5);
    r.gain = {r.real(0), r.real(1), r.real(3), r.real(4)};
    if (leans)
      for (size_t k = 0; k < 4; k += 2) {
        const float a = r.gain[k], b = r.gain[k + 1];
        r.gain[k] = a * on.turn[0] + b * on.turn[1], r.gain[k + 1] = a * on.turn[2] + b * on.turn[3];
      }
    return r;
  };
  const auto det = [](const Part& i) { return i.real(0) * i.real(4) - i.real(1) * i.real(3); };
  const auto over = [&](const Part& i) { return folds != 0 && (det(i) < 0.f) == (folds == NET_FOLDS_BACK); };  // folded over

  // The last that holds the pixel's centre, or the one it is least outside of.
  Part& best = parts_[0];
  best = in(count - 1);
  float most = -1.0e30f;
  for (uint32_t k = count; k > 0 && most < -NET_SLACK;) {
    const Part i = in(--k);
    const float least = std::min(std::min(i.l1, i.l2), (1.f - i.l1) - i.l2);
    if (least > most) most = least, best = i;
  }
  // Where limbs lie over one another, a pixel is that one's which lies on top only as far as this goes on in it: so many of its samples see the
  // one, and so many the next. A sample is of the last triangle that holds it. One of what has folded over, the other side of a cloth, counts
  // only where nothing else shows, for an outline ends there.
  if (net[c + 1] & NET_LAPS) {
    struct Side {
      Part in;                         // of its triangles the one that most samples see,
      float x, y;                      // the place at rest of the pixel's centre by that,
      uint32_t samples = 0, most = 0;  // how many see any of them, and this one,
      int32_t dx = 0, dy = 0;          // and the sum of their places
      float off(float px, float py) const { return (px - x) * (px - x) + (py - y) * (py - y); }
    };
    const float apart = folds ? NET_CREASE : NET_ANOTHER;
    std::array<Side, 2> sides{};
    for (const bool backs : {false, true}) {
      uint64_t left = ~uint64_t(0);
      for (uint32_t k = count; k > 0 && left;) {
        const Part i = in(--k);
        const float w1 = .5f * (std::fabs(i.gain[0]) + std::fabs(i.gain[1])), w2 = .5f * (std::fabs(i.gain[2]) + std::fabs(i.gain[3]));  // how far shares go in a pixel
        const float l0 = (1.f - i.l1) - i.l2, w0 = w1 + w2;
        if (std::min(std::min(i.l1 + w1, i.l2 + w2), l0 + w0) < -NET_SLACK) continue;
        uint32_t own = 0;
        int32_t dx = 0, dy = 0;
        if (left == ~uint64_t(0) && std::min(std::min(i.l1 - w1, i.l2 - w2), l0 - w0) >= 0.f) {  // all of the pixel sees this one
          own = 64, left = 0;
        } else {
          std::array<uint8_t, 64> sees;
          for (uint32_t s = 0; s < 64; ++s) {
            const float ox = float(kG2SampleX[s] - 64) * 0x1p-7f, oy = float(kG2SampleY[s] - 64) * 0x1p-7f;
            const float a = (i.l1 + i.gain[0] * ox) + i.gain[1] * oy, b = (i.l2 + i.gain[2] * ox) + i.gain[3] * oy;
            sees[s] = std::min(std::min(a, b), (1.f - a) - b) >= -NET_SLACK;
          }
          for (uint32_t s = 0; s < 64; ++s)
            if (sees[s] & left >> s & 1) left ^= uint64_t(1) << s, ++own, dx += kG2SampleX[s] - 64, dy += kG2SampleY[s] - 64;
        }
        if (!own || over(i) != backs) continue;
        const float at_x = i.place(0), at_y = i.place(1);
        // A third part goes with the nearer of the two.
        const float to_first = sides[0].samples ? sides[0].off(at_x, at_y) : 0.f, to_second = sides[1].samples ? sides[1].off(at_x, at_y) : 0.f;
        Side& to = sides[to_first <= apart * apart || (sides[1].samples && to_first <= to_second) ? 0 : 1];
        if (own > to.most) to.most = own, to.in = i, to.x = at_x, to.y = at_y;
        to.samples += own, to.dx += dx, to.dy += dy;
      }
      if (sides[0].samples) break;
    }
    if (sides[1].samples) {
      const uint32_t all = sides[0].samples + sides[1].samples;
      for (size_t k = 0; k < 2; ++k) {
        // Each is read in the middle of what is seen of it: past its border may lie the soft edge of a painting.
        const Side& side = sides[k];
        const float per = reads::inverse(float(side.samples)) * 0x1p-7f, ox = float(side.dx) * per, oy = float(side.dy) * per;
        Part& p = parts_[k] = side.in;
        p.l1 = (p.l1 + p.gain[0] * ox) + p.gain[1] * oy, p.l2 = (p.l2 + p.gain[2] * ox) + p.gain[3] * oy;
        p.counts = k ? 64 - parts_[0].counts : (64 * side.samples + all / 2) / all;
      }
      shared_ = true, most = 0;
    } else if (sides[0].samples && most >= -NET_SLACK) {  // its centre may be seen by what doesn't count
      if (sides[0].off(best.place(0), best.place(1)) > apart * apart) best = sides[0].in;
    }
  }
  // A border's pixels may lie beside all: theirs is the place in the last triangle that is within NET_BESIDE of them, or in the
  // nearest. By its shares it would be a large one, though of another limb, or what has folded over.
  if (most < -NET_SLACK && count > 1) {
    float near = 1.0e38f;
    for (uint32_t k = count; k-- > 0;) {
      const Part i = in(k);
      const float d = det(i), one = reads::inverse(std::fabs(d)), per = d < 0.f ? -one : one;
      const float ex = i.real(4) * per, ey = -(i.real(3) * per), fx = -(i.real(1) * per), fy = i.real(0) * per;  // its sides from the first corner
      const float qx = i.l1 * ex + i.l2 * fx, qy = i.l1 * ey + i.l2 * fy;
      const float beside = std::min(std::min(off_stretch(qx, qy, ex, ey), off_stretch(qx, qy, fx, fy)), off_stretch(qx - ex, qy - ey, fx - ex, fy - ey));
      const float off = std::max(beside - NET_BESIDE * NET_BESIDE, 0.f) + (over(i) ? 1.f : 0.f);
      if (off < near) near = off, best = i;
    }
  }
  if (leans || !(net[c + 1] & NET_SQUEEZES)) return;
  parts_[0].spread();
  if (shared_) parts_[1].spread();
}

}  // namespace palladion::render::coverage2d
