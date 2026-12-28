#include "palladion/render/view3d/mark_tree.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <vector>

#include "palladion/render/view3d/abi.h"

namespace palladion::render::view3d {
namespace {
using U = std::uint32_t;
constexpr U kNone = 0xffffffffu, kNode = 1u << 31;
constexpr double kFar = 1e30;  // farther than any place, and what a float still holds a 255th of twice

struct Box {
  std::array<double, 3> lo{-kFar, -kFar, -kFar}, hi{kFar, kFar, kFar};
};
struct Entry {
  Box box;
  U mark;
};
// How many of a node's `n` go below each of its eight: all but the last are full, so how many nodes there are follows from `n`.
U below(U n) {
  U full = 1;
  while (full * 8 < n) full *= 8;
  return full;
}
U nodes_for(U n) {
  if (n == 0) return 0;
  const U full = below(n);
  if (full == 1) return 1;
  const U whole = n / full, rest = n % full;
  return 1 + whole * nodes_for(full) + (rest > 1 ? nodes_for(rest) : 0);
}
constexpr double kSteepest = 4;  // less leaves long marks unbounded, more has every place ask as far as one of them needs
bool always(const scene::DrawMark& m) { return !(m.mark->size[0] > 0); }  // it has no edge

// The box round what a mark can paint within `room`, in the space that its places are told in; and how much farther than round a place it
// may count, for a pixel is asked as the box round it in the mark's own space (markWithin).
Box reach_of(const scene::DrawMark& m, const Box& room, const scene::Vec3d& origin, std::size_t step, double& spread) {
  const scene::CutterPlace& into = m.into.size() == 1 ? m.into[0] : m.into.at(step);
  const scene::Mark& mark = *m.mark;
  double a[3][3], w[3], lo[3], hi[3];
  for (std::size_t r = 0; r < 3; ++r) {
    w[r] = into[9 + r];
    for (std::size_t c = 0; c < 3; ++c) {
      a[r][c] = into[3 * c + r];
      if (m.from_scene) w[r] += a[r][c] * origin[c];
    }
    hi[r] = r < 2 ? mark.size[r] / 2. : std::min(double(mark.far), kFar);
    lo[r] = r < 2 ? -hi[r] : std::max(double(mark.near), -kFar);
  }
  Box out = room;
  double way[3][3], room_of = 0;  // back
  for (std::size_t c = 0; c < 3; ++c) {
    const std::size_t d = (c + 1) % 3, e = (c + 2) % 3;
    for (std::size_t r = 0; r < 3; ++r) {
      const std::size_t s = (r + 1) % 3, t = (r + 2) % 3;
      way[c][r] = a[s][d] * a[t][e] - a[s][e] * a[t][d];
    }
  }
  double long_[3], most = 1, slope[3];
  for (std::size_t r = 0; r < 3; ++r) room_of += a[0][r] * way[r][0], long_[r] = std::hypot(a[r][0], a[r][1], a[r][2]), most *= long_[r];
  if (!(std::abs(room_of) > 1e-9 * most) || !std::isfinite(room_of)) return out;  // pressed flat
  for (std::size_t c = 0; c < 3; ++c) {
    double from = 0, to = 0, far = 0;
    for (std::size_t r = 0; r < 3; ++r) {
      const double by = way[c][r] / room_of;
      far += std::abs(by) * long_[r];
      if (std::abs(by) * long_[r] < 1e-12) continue;
      from += std::min(by * (lo[r] - w[r]), by * (hi[r] - w[r])), to += std::max(by * (lo[r] - w[r]), by * (hi[r] - w[r]));
    }
    // The place asked is in the room, or as far out as the middle of a pixel that the thing's edge goes through.
    slope[c] = from > room.lo[c] || to < room.hi[c] ? std::max(1., far) : 1;
    out.lo[c] = std::max(out.lo[c], from), out.hi[c] = std::min(out.hi[c], to);
  }
  // A long one that leans goes through a thin thing at a short stretch of itself: each of its sides holds an axis by what the others leave.
  // What a pixel's reach moves the sides by, and the others, moves such a bound by `s` times as much; one that goes far by that is not taken.
  for (int again = 0; again < 3; ++again)
    for (std::size_t r = 0; r < 3; ++r)
      for (std::size_t c = 0; c < 3; ++c) {
        if (std::abs(a[r][c]) < 1e-6 * long_[r]) continue;
        double least = lo[r] - w[r], top = hi[r] - w[r], s = long_[r];
        for (std::size_t o = 0; o < 3; ++o)
          if (o != c) least -= std::max(a[r][o] * out.lo[o], a[r][o] * out.hi[o]), top -= std::min(a[r][o] * out.lo[o], a[r][o] * out.hi[o]), s += std::abs(a[r][o]) * slope[o];
        s /= std::abs(a[r][c]);
        if (s > std::max(kSteepest, slope[c])) continue;
        const double x = least / a[r][c], y = top / a[r][c];
        if (std::min(x, y) <= out.lo[c] && std::max(x, y) >= out.hi[c]) continue;
        out.lo[c] = std::max(out.lo[c], std::min(x, y)), out.hi[c] = std::min(out.hi[c], std::max(x, y)), slope[c] = std::max(slope[c], s);
      }
  for (std::size_t c = 0; c < 3; ++c) {
    if (out.lo[c] > out.hi[c]) std::swap(out.lo[c], out.hi[c]);  // it misses the thing, but for a pixel that reaches over both
    spread = std::max(spread, slope[c]);
    const double loose = 1e-6 * (std::abs(out.lo[c]) + std::abs(out.hi[c]) + std::abs(room.lo[c] > -kFar ? room.hi[c] - room.lo[c] : 0)) + 1e-30;  // what floats lose
    out.lo[c] = std::max(out.lo[c] - loose, -kFar), out.hi[c] = std::min(out.hi[c] + loose, kFar);
  }
  return out;
}

struct Builder {
  std::vector<abi::MarkNode>& nodes;
  std::vector<Entry>& all;
  std::size_t first;  // the root

  // Those from `from` on, `n` of them, so that the first `half` lie to one side.
  void halve(std::size_t from, std::size_t n, std::size_t half) {
    std::array<double, 3> lo{kFar, kFar, kFar}, hi{-kFar, -kFar, -kFar};
    const auto middle = [](const Entry& e, std::size_t c) { return e.box.lo[c] / 2 + e.box.hi[c] / 2; };
    for (std::size_t k = from; k < from + n; ++k)
      for (std::size_t c = 0; c < 3; ++c) lo[c] = std::min(lo[c], middle(all[k], c)), hi[c] = std::max(hi[c], middle(all[k], c));
    std::size_t axis = 0;
    for (std::size_t c = 1; c < 3; ++c)
      if (hi[c] - lo[c] > hi[axis] - lo[axis]) axis = c;
    const auto at = all.begin() + std::ptrdiff_t(from);
    std::nth_element(at, at + std::ptrdiff_t(half), at + std::ptrdiff_t(n), [&](const Entry& x, const Entry& y) {
      const double p = middle(x, axis), q = middle(y, axis);
      return p < q || (p == q && x.mark < y.mark);
    });
  }
  void part(std::size_t from, std::size_t n, std::size_t full) {
    const std::size_t parts = (n + full - 1) / full;
    if (parts < 2) return;
    const std::size_t half = (parts + 1) / 2 * full;
    halve(from, n, half), part(from, half, full), part(from + half, n - half, full);
  }
  Box node(std::size_t at, std::size_t from, U n) {
    const U full = below(n);
    part(from, n, full);
    std::array<Box, 8> boxes;
    Box round;
    round.lo = {kFar, kFar, kFar}, round.hi = {-kFar, -kFar, -kFar};
    std::array<U, 8> child;
    child.fill(kNone);
    U count = 0;
    for (U k = 0; k < n; k += full, ++count) {
      const U has = std::min(full, n - k);
      if (has == 1) {
        boxes[count] = all[from + k].box, child[count] = all[from + k].mark;
      } else {
        child[count] = kNode | U(nodes.size() - first);
        nodes.emplace_back();
        boxes[count] = node(nodes.size() - 1, from + k, has);
      }
      for (std::size_t c = 0; c < 3; ++c) round.lo[c] = std::min(round.lo[c], boxes[count].lo[c]), round.hi[c] = std::max(round.hi[c], boxes[count].hi[c]);
    }
    abi::MarkNode& o = nodes[at];
    o = {};
    std::ranges::copy(child, o.child);
    for (std::size_t c = 0; c < 3; ++c) {
      o.lo[c] = float(round.lo[c]);
      if (o.lo[c] > round.lo[c]) o.lo[c] = std::nextafter(o.lo[c], -HUGE_VALF);
      int power = std::clamp(std::ilogb(std::max((round.hi[c] - o.lo[c]) / 253, 1e-36)) + 1, -120, 120);
      const double by = std::ldexp(1., power);
      o.steps |= U(power + 127) << 8 * c;
      for (U k = 0; k < count; ++k) {  // a step wider on each side, for what the kernel rounds
        const U low = U(std::clamp(std::floor((boxes[k].lo[c] - o.lo[c]) / by) - 1, 0., 255.)), high = U(std::clamp(std::floor((boxes[k].hi[c] - o.lo[c]) / by) + 1, 0., 255.));
        o.boxes[2 * c + k / 4] |= low << 8 * (k % 4), o.boxes[6 + 2 * c + k / 4] |= high << 8 * (k % 4);
      }
    }
    return round;
  }
};
struct Sorts {
  U always = 0, own = 0, scene = 0;
};
Sorts sorts_of(std::span<const scene::DrawMark* const> marks) {
  Sorts n;
  for (const scene::DrawMark* m : marks) ++(always(*m) ? n.always : m->from_scene ? n.scene : n.own);
  return n;
}
std::size_t head_bytes(U always) { return sizeof(abi::MarkTree) + (always + 11) / 12 * 48; }
}  // namespace

std::size_t mark_tree_bytes(std::span<const scene::DrawMark* const> marks) {
  if (marks.size() <= marks_in_turn) return 0;
  const Sorts n = sorts_of(marks);
  return head_bytes(n.always) + (nodes_for(n.own) + nodes_for(n.scene)) * sizeof(abi::MarkNode);
}

void put_mark_tree(std::span<const scene::DrawMark* const> marks, const double* box, const scene::Vec3d& origin, std::size_t step, std::byte* to) {
  const Sorts n = sorts_of(marks);
  abi::MarkTree tree{n.always, nodes_for(n.own), nodes_for(n.scene), 1, 1, {}};
  std::vector<U> of_all;
  std::vector<abi::MarkNode> nodes;
  nodes.reserve(tree.own + tree.scene);
  Box room;
  if (box)
    for (std::size_t c = 0; c < 3; ++c) room.lo[c] = box[c], room.hi[c] = box[3 + c];
  for (const bool scene : {false, true}) {
    std::vector<Entry> all;
    all.reserve(scene ? n.scene : n.own);
    double spread = 1;
    for (std::size_t k = 0; k < marks.size(); ++k) {
      if (always(*marks[k])) {
        if (!scene) of_all.push_back(U(k));
      } else if (marks[k]->from_scene == scene) {
        all.push_back({reach_of(*marks[k], scene ? Box{} : room, origin, step, spread), U(k)});
      }
    }
    (scene ? tree.spread_scene : tree.spread_own) = float(spread * (1 + 1e-6));
    if (all.empty()) continue;
    const std::size_t first = nodes.size();
    nodes.emplace_back();
    Builder{nodes, all, first}.node(first, 0, U(all.size()));
  }
  std::memset(to, 0, head_bytes(n.always));
  std::memcpy(to, &tree, sizeof tree);
  if (!of_all.empty()) std::memcpy(to + sizeof tree, of_all.data(), of_all.size() * sizeof(U));
  std::memcpy(to + head_bytes(n.always), nodes.data(), nodes.size() * sizeof(abi::MarkNode));
}
}  // namespace palladion::render::view3d
