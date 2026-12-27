#include "skin.h"

#include <atomic>
#include <exception>
#include <map>
#include <mutex>
#include <random>
#include <stdexcept>
#include <thread>

namespace palladion::reference::scene {
namespace {
struct Flat {
  double x, y;
};
struct Line {
  Flat from, to;
};
double beside(const Line& l, const Flat& p) {  // on the left of it, times its length
  return (l.to.x - l.from.x) * (p.y - l.from.y) - (l.to.y - l.from.y) * (p.x - l.from.x);
}
double long_(const Line& l) { return std::hypot(l.to.x - l.from.x, l.to.y - l.from.y); }

/// The part of a line that runs through a convex shape, whose corners go round to the left, further than `least` from its sides.
bool within(const std::vector<Flat>& shape, const Line& l, double least) {
  double from = 0, to = 1;
  for (std::size_t k = 0; k < shape.size(); ++k) {
    const Line side{shape[k], shape[(k + 1) % shape.size()]};
    const double size = long_(side);
    if (!(size > 0)) continue;
    const double a = beside(side, l.from) / size - least, b = beside(side, l.to) / size - least;
    if (a <= 0 && b <= 0) return false;
    if (a < 0) from = std::max(from, a / (a - b));
    if (b < 0) to = std::min(to, a / (a - b));
  }
  return from < to;
}

/// What of a convex shape lies on the left of a line, however long that is.
std::vector<Flat> left_of(const std::vector<Flat>& shape, const Line& l) {
  std::vector<Flat> out;
  for (std::size_t k = 0; k < shape.size(); ++k) {
    const Flat &p = shape[k], &q = shape[(k + 1) % shape.size()];
    const double a = beside(l, p), b = beside(l, q);
    if (a >= 0) out.push_back(p);
    if ((a > 0 && b < 0) || (a < 0 && b > 0)) out.push_back({p.x + (q.x - p.x) * (a / (a - b)), p.y + (q.y - p.y) * (a / (a - b))});
  }
  return out;
}

double far_from(const Vec& p, const Triangle& t) {
  const Vec n = cross(t.b - t.a, t.c - t.a);
  const Vec* corner[3] = {&t.a, &t.b, &t.c};
  bool over = dot(n, n) > 0;
  double nearest = std::numeric_limits<double>::infinity();
  for (int k = 0; k < 3; ++k) {
    const Vec &a = *corner[k], side = *corner[(k + 1) % 3] - a;
    over = over && dot(cross(side, p - a), n) >= 0;
    const double size = dot(side, side), at = size > 0 ? std::clamp(dot(p - a, side) / size, 0.0, 1.0) : 0;
    nearest = std::min(nearest, length(p - a - side * at));
  }
  return over ? std::fabs(dot(p - t.a, n)) / length(n) : nearest;
}

Vec any_way(std::minstd_rand& luck) {
  std::uniform_real_distribution<double> any(-1, 1);
  Vec along;
  do along = {any(luck), any(luck), any(luck)};
  while (!(dot(along, along) > .01) || dot(along, along) > 1);
  return unit(along);
}
constexpr const char* kOpen = "a body whose surfaces are not closed";
}  // namespace

Skin::Boxes::Boxes(std::vector<Triangle> of) : triangles(std::move(of)) {
  if (triangles.empty()) return;
  nodes.reserve(2 * triangles.size());
  nodes.emplace_back(), part(0, 0, std::uint32_t(triangles.size()));
}

void Skin::Boxes::part(std::size_t at, std::uint32_t first, std::uint32_t last) {
  Node n{{1e300, 1e300, 1e300}, {-1e300, -1e300, -1e300}, first, last - first};
  Vec low = n.low, high = n.high;  // of the middles
  const auto take = [](Vec& l, Vec& h, const Vec& p) {
    l = {std::min(l.x, p.x), std::min(l.y, p.y), std::min(l.z, p.z)}, h = {std::max(h.x, p.x), std::max(h.y, p.y), std::max(h.z, p.z)};
  };
  const auto middle = [](const Triangle& t) { return t.a + t.b + t.c; };
  for (std::uint32_t k = first; k < last; ++k) {
    const Triangle& t = triangles[k];
    for (const Vec* p : {&t.a, &t.b, &t.c}) take(n.low, n.high, *p);
    take(low, high, middle(t));
  }
  if (last - first > 3) {
    const Vec wide = high - low;
    const int axis = wide.x >= wide.y && wide.x >= wide.z ? 0 : wide.y >= wide.z ? 1 : 2;
    const std::uint32_t half = first + (last - first) / 2;
    std::nth_element(triangles.begin() + first, triangles.begin() + half, triangles.begin() + last, [&](const Triangle& a, const Triangle& b) { return middle(a)[axis] < middle(b)[axis]; });
    n.first = std::uint32_t(nodes.size()), n.count = 0;
    nodes[at] = n, nodes.emplace_back(), nodes.emplace_back();
    part(n.first, first, half), part(n.first + 1, half, last);
  } else nodes[at] = n;
}

Skin::Skin(std::vector<Triangle> triangles, int threads) : tree_(triangles), all_(std::move(triangles)) {
  if (all_.triangles.empty()) return;
  flush_ = kFlush * length(tree_.high() - tree_.low());
  closed();
  constexpr std::size_t kEach = 256;
  std::map<std::size_t, std::vector<Triangle>> parts;  // by where they begin: the same whoever comes first
  std::atomic<std::size_t> next = 0;
  std::mutex hold;
  std::exception_ptr wrong;
  const auto work = [&] {
    try {
      for (std::size_t from; (from = next.fetch_add(kEach)) < all_.triangles.size();) {
        std::vector<Triangle> found;
        for (std::size_t k = from; k < std::min(from + kEach, all_.triangles.size()); ++k) cut(all_.triangles[k], found);
        const std::lock_guard<std::mutex> alone(hold);
        parts[from] = std::move(found);
      }
    } catch (...) {
      const std::lock_guard<std::mutex> alone(hold);
      wrong = std::current_exception();
    }
  };
  std::vector<std::thread> pool;
  for (int k = 1; k < threads; ++k) pool.emplace_back(work);
  work();
  for (std::thread& t : pool) t.join();
  if (wrong) std::rethrow_exception(wrong);
  std::vector<Triangle> skin;
  for (const auto& [from, found] : parts) skin.insert(skin.end(), found.begin(), found.end());
  skin_ = Boxes(std::move(skin));
}

int Skin::winds(const Vec& p, const Vec& along) const {
  const Frame beside(along);
  int winds = 0;  // far away it winds around nothing
  tree_.walk({p, along}, std::numeric_limits<double>::infinity(), [&](const Meeting& m, double&) { winds -= passed(m, along, beside); });
  return winds;
}

/// Around any place what is closed winds as often by one way as by another. Next to no ray goes through a crack, and many go
/// through a face that is missing. No edges are matched: a side and its cap are closed though their corners lie apart.
void Skin::closed() const {
  constexpr int kPlaces = 512, kWays = 8, kAstray = kPlaces * kWays / 500;
  // A little about them too: beside a flat sheet, which has no places within its box.
  const Vec wide = (tree_.high() - tree_.low()), more = Vec{1, 1, 1} * (1e-3 * length(wide)), low = tree_.low() - more, size = wide + more * 2;
  std::minstd_rand luck(11);
  std::uniform_real_distribution<double> any(0, 1);
  int astray = 0;
  for (int k = 0; k < kPlaces; ++k) {
    const double x = any(luck), y = any(luck), z = any(luck);
    std::map<int, int> said;
    int most = 0;
    for (int way = 0; way < kWays; ++way) most = std::max(most, ++said[winds(low + size * Vec{x, y, z}, any_way(luck))]);
    astray += kWays - most;
  }
  if (astray > kAstray) throw std::runtime_error(kOpen);
}

int Skin::winds(const Vec& p) const {
  // Any way tells; one through an edge that rounding has opened doesn't, so that two have to agree.
  std::minstd_rand luck(7);
  std::map<int, int> said;
  for (int k = 0; k < 15; ++k)
    if (const int times = winds(p, any_way(luck)); ++said[times] == 2) return times;
  throw std::runtime_error(kOpen);
}

/// Adds what of `t` is skin.
void Skin::cut(const Triangle& t, std::vector<Triangle>& out) const {
  const Vec n = cross(t.b - t.a, t.c - t.a);
  if (!(dot(n, n) > 0)) return;
  const Vec up = unit(n), x = unit(t.b - t.a), y = cross(up, x);
  const auto flat = [&](const Vec& p) { return Flat{dot(p - t.a, x), dot(p - t.a, y)}; };
  const auto place = [&](const Flat& p) { return t.a + x * p.x + y * p.y; };
  const std::vector<Flat> whole{flat(t.a), flat(t.b), flat(t.c)};
  const double least = flush_ * 1e-3;  // narrower than that nothing is told apart

  // Where others meet its plane, within it.
  std::vector<Line> lines;
  const auto add = [&](const Line& l) {
    if (long_(l) > least && within(whole, l, least)) lines.push_back(l);
  };
  const auto low = [&](int k) { return std::min({t.a[k], t.b[k], t.c[k]}) - flush_; };
  const auto high = [&](int k) { return std::max({t.a[k], t.b[k], t.c[k]}) + flush_; };
  std::vector<std::uint32_t> left{0};
  while (!left.empty()) {
    const Boxes::Node& node = all_.nodes[left.back()];
    left.pop_back();
    bool apart = false;
    for (int k = 0; k < 3; ++k) apart = apart || node.low[k] > high(k) || node.high[k] < low(k);
    if (apart) continue;
    if (!node.count) {
      left.push_back(node.first), left.push_back(node.first + 1);
      continue;
    }
    for (std::uint32_t k = node.first; k < node.first + node.count; ++k) {
      const Triangle& o = all_.triangles[k];
      const Vec* corner[3] = {&o.a, &o.b, &o.c};
      double over[3];
      for (int c = 0; c < 3; ++c) over[c] = dot(*corner[c] - t.a, up);
      // What of it is flush with the plane: all of it, as of itself, a part, as of one that rises slowly, or next to nothing.
      Flat near[6];
      int sides = 0;
      for (int c = 0; c < 3; ++c) {
        const double a = over[c], b = over[(c + 1) % 3], first = a < b ? -flush_ : flush_;
        if (std::fabs(a) <= flush_) near[sides++] = flat(*corner[c]);
        for (const double limit : {first, -first})
          if ((a < limit && b > limit) || (a > limit && b < limit)) near[sides++] = flat(*corner[c] + (*corner[(c + 1) % 3] - *corner[c]) * ((a - limit) / (a - b)));
      }
      for (int k = 0; k < sides; ++k) add({near[k], near[(k + 1) % sides]});
      if (std::max({std::fabs(over[0]), std::fabs(over[1]), std::fabs(over[2])}) <= flush_) continue;
      Flat met[4];
      int count = 0;
      for (int c = 0; c < 3; ++c) {
        const double a = over[c], b = over[(c + 1) % 3];
        if (a == 0) met[count++] = flat(*corner[c]);
        if ((a < 0 && b > 0) || (a > 0 && b < 0)) met[count++] = flat(*corner[c] + (*corner[(c + 1) % 3] - *corner[c]) * (a / (a - b)));
      }
      if (count == 2) add({met[0], met[1]});
    }
  }
  // One line after the other, in any order that goes by no place; a shape goes on with those that run through it.
  std::shuffle(lines.begin(), lines.end(), std::minstd_rand(t.index + 1));
  std::vector<std::pair<std::vector<Flat>, std::vector<Line>>> todo;
  todo.emplace_back(whole, std::move(lines));
  while (!todo.empty()) {
    const auto [shape, by] = std::move(todo.back());
    todo.pop_back();
    if (!by.empty()) {
      const Line one = by.back(), back{one.to, one.from};
      for (const Line& l : {one, back}) {
        std::vector<Flat> half = left_of(shape, l);
        if (half.size() < 3) continue;
        std::vector<Line> rest;
        for (std::size_t k = 0; k + 1 < by.size(); ++k)
          if (within(half, by[k], least)) rest.push_back(by[k]);
        todo.emplace_back(std::move(half), std::move(rest));
      }
      continue;
    }
    Flat middle{0, 0};
    for (const Flat& p : shape) middle.x += p.x / double(shape.size()), middle.y += p.y / double(shape.size());
    // Skin has the inside on one side alone. Of a sheet thinner than what counts as flush neither side does so far off.
    bool front = false, back = false;
    for (double off = flush_; !front && !back && off > flush_ * 1e-3; off /= 4) front = winds(place(middle) + up * off) > 0, back = winds(place(middle) - up * off) > 0;
    if (front == back) continue;
    for (std::size_t k = 2; k < shape.size(); ++k) out.push_back({place(shape[0]), place(shape[k - 1]), place(shape[k]), t.node, t.index});
  }
}

double Skin::far(const Vec& p) const {
  double nearest = std::numeric_limits<double>::infinity();
  const auto off = [&](const Boxes::Node& n) {
    Vec d;
    d.x = std::max({n.low.x - p.x, p.x - n.high.x, 0.0}), d.y = std::max({n.low.y - p.y, p.y - n.high.y, 0.0}), d.z = std::max({n.low.z - p.z, p.z - n.high.z, 0.0});
    return length(d);
  };
  std::vector<std::pair<double, std::uint32_t>> left;
  if (!skin_.nodes.empty()) left.push_back({0, 0});
  while (!left.empty()) {
    const auto [least, at] = left.back();
    left.pop_back();
    if (least >= nearest) continue;
    const Boxes::Node& node = skin_.nodes[at];
    for (std::uint32_t k = node.first; k < node.first + node.count; ++k) nearest = std::min(nearest, far_from(p, skin_.triangles[k]));
    if (node.count) continue;
    std::pair<double, std::uint32_t> a{off(skin_.nodes[node.first]), node.first}, b{off(skin_.nodes[node.first + 1]), node.first + 1};
    if (a.first < b.first) std::swap(a, b);
    left.push_back(a), left.push_back(b);  // the nearer on top
  }
  return nearest;
}

}  // namespace palladion::reference::scene
