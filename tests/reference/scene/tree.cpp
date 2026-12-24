#include "tree.h"

#include <numeric>
#include <stdexcept>

namespace palladion::reference::scene {

struct Box {
  Vec low{1e300, 1e300, 1e300}, high{-1e300, -1e300, -1e300};
  void take(const Vec& p) {
    low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
    high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
  }
  void take(const Box& b) { take(b.low), take(b.high); }
  Vec middle() const { return (low + high) * 0.5; }
  double area() const {
    const Vec s = high - low;
    return s.x < 0 ? 0 : s.x * s.y + s.y * s.z + s.z * s.x;
  }
};

namespace {
constexpr std::uint32_t kLeaf = 3;
constexpr int kBins = 24;

/// Where [first, last) of `order` parts into two by the surface area heuristic; `first` where it stays one leaf.
std::uint32_t part(std::uint32_t first, std::uint32_t last, const std::vector<Box>& boxes, std::vector<std::uint32_t>& order) {
  const std::uint32_t n = last - first;
  if (n <= kLeaf) return first;
  Box middles;
  for (std::uint32_t i = first; i < last; ++i) middles.take(boxes[order[i]].middle());
  double best = 1e300;
  int axis = -1, cut = 0;
  for (int k = 0; k < 3; ++k) {
    const double low = middles.low[k], size = middles.high[k] - low;
    if (!(size > 0)) continue;
    Box bin[kBins];
    std::uint32_t count[kBins] = {};
    for (std::uint32_t i = first; i < last; ++i) {
      const Box& b = boxes[order[i]];
      const int j = std::min(kBins - 1, int((b.middle()[k] - low) / size * kBins));
      bin[j].take(b), ++count[j];
    }
    double right[kBins];
    Box all;
    std::uint32_t c = 0;
    for (int j = kBins - 1; j > 0; --j) {
      if (count[j]) all.take(bin[j]);
      right[j] = all.area() * (c += count[j]);
    }
    all = Box{}, c = 0;
    for (int j = 1; j < kBins; ++j) {
      if (count[j - 1]) all.take(bin[j - 1]);
      c += count[j - 1];
      const double cost = all.area() * c + right[j];
      if (c && c < n && cost < best) best = cost, axis = k, cut = j;
    }
  }
  if (axis < 0) return first + n / 2;  // every middle at one point
  const double low = middles.low[axis], size = middles.high[axis] - low;
  const auto it = std::partition(order.begin() + first, order.begin() + last, [&](std::uint32_t i) {
    return std::min(kBins - 1, int((boxes[i].middle()[axis] - low) / size * kBins)) < cut;
  });
  return std::uint32_t(it - order.begin());
}
}  // namespace

std::int32_t Tree::build(std::uint32_t first, std::uint32_t last, std::vector<Box>& boxes, std::vector<std::uint32_t>& order) {
  std::uint32_t from[4] = {first}, to[4] = {last};
  bool whole[4] = {};
  int n = 1;
  while (n < 4) {  // parts the largest of them until there are four
    int pick = -1;
    for (int i = 0; i < n; ++i)
      if (!whole[i] && (pick < 0 || to[i] - from[i] > to[pick] - from[pick])) pick = i;
    if (pick < 0) break;
    const std::uint32_t at = part(from[pick], to[pick], boxes, order);
    if (at == from[pick]) {
      whole[pick] = true;
      continue;
    }
    from[n] = at, to[n] = to[pick], to[pick] = at, ++n;
  }
  // A box is as much wider as a ray's own rounding may stray: else the triangle test may give a ray that runs along an
  // edge to the one side and the boxes to the other.
  const double stray = 1e-14 * (1 + size_);
  const std::size_t self = nodes_.size();
  nodes_.emplace_back();
  Node node{};
  for (int i = 0; i < 4; ++i) {
    Box b;
    if (i < n)
      for (std::uint32_t k = from[i]; k < to[i]; ++k) b.take(boxes[order[k]]);
    for (int k = 0; k < 3; ++k) node.low[k][i] = i < n ? b.low[k] - stray : 1e300, node.high[k][i] = i < n ? b.high[k] + stray : 1e300;
    node.child[i] = -1;
    if (i >= n) continue;
    if (to[i] - from[i] <= kLeaf)
      node.child[i] = ~std::int32_t(from[i]), node.count[i] = std::uint8_t(to[i] - from[i]);
    else
      node.child[i] = build(from[i], to[i], boxes, order);
  }
  nodes_[self] = node;
  return std::int32_t(self);
}

Tree::Tree(std::vector<Triangle> triangles) {
  if (triangles.empty()) return;
  if (triangles.size() > 0x7FFFFFFFu) throw std::runtime_error("more triangles than a tree holds");
  std::vector<Box> boxes(triangles.size());
  std::vector<std::uint32_t> order(triangles.size());
  std::iota(order.begin(), order.end(), 0u);
  for (std::size_t i = 0; i < triangles.size(); ++i)
    for (const Vec& p : {triangles[i].a, triangles[i].b, triangles[i].c}) boxes[i].take(p), size_ = std::max(size_, largest(p));
  Box all;
  for (const Box& b : boxes) all.take(b);
  low_ = all.low, high_ = all.high;
  build(0, std::uint32_t(triangles.size()), boxes, order);
  triangles_.reserve(triangles.size());
  for (const std::uint32_t i : order) triangles_.push_back(triangles[i]);
}

}  // namespace palladion::reference::scene
