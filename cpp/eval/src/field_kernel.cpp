#include "field_kernel.h"
#include "field_rule.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <map>
#include <set>
#include <tuple>

#include "palladion/eval/expr_ops.h"

namespace palladion::eval {
namespace {

using Kind = schema::ColumnKind;
constexpr double kMostPlace = 1e6;  // steps past an end: a whole number and its half in 32 bits

/// The texels of one group of textures (KernelInfo::Field), read by one node of the kernel.
struct Reader {
  Builder& b;
  const GridField& f;
  std::uint32_t first, main;  // of its textures and its values column

  /// A place in steps from the first sample of each axis, and a level of the copies: the size of its cells in samples.
  struct Place {
    std::array<E, 3> q;
    E size, after;  // `after`: 0 in the numbers themselves, else 1
    bool level = false;
  };
  E n(double v) const { return b.constant(v); }
  E held(E a) const { return b.op(kHeld, a); }
  E ceil(E a) const { return b.op(ExprOp::Ceil, a); }

  /// The sample that the whole number `i` stands for, of `count` along axis `a`.
  E within(E i, E last, std::uint32_t a) const {
    const E zero = n(0);
    if (f.axis(a).past == schema::Spread::Pad) return min(max(i, zero), last);
    if (f.axis(a).past == schema::Spread::Repeat) {
      const E count = last + 1.0;
      return min(max(i - count * floor(i / count), zero), last);
    }
    const E round = max(last * 2.0, n(1));
    const E r = i - round * floor(i / round);
    return min(max(min(r, round - r), zero), last);
  }
  E last(const Place& p, std::uint32_t a) const {
    const double count = f.axis(a).count;
    return p.level ? ceil(n(count) / p.size) - 1.0 : n(count - 1);
  }

  /// Component `j` of texture `t` at the sample of whole numbers `at`.
  E texel(std::uint32_t t, std::uint32_t j, const Place& p, const std::array<E, 3>& at,
          std::optional<std::array<E, 2>>* coords = nullptr) const {
    if (coords && *coords) return b.texel(4 * (first + t) + j, (**coords)[0], (**coords)[1]);
    const std::uint32_t x = f.axis(0).count, y = f.axes() > 1 ? f.axis(1).count : 1, z = f.axes() > 2 ? f.axis(2).count : 1;
    E u = at[0], v = f.axes() > 1 ? at[1] : n(0);
    constexpr std::uint32_t kMost = GridTexture::kMost;
    if (z > 1) {  // plane beside plane (GridTexture::texel)
      const double across = GridTexture::of({x, y, z}).across;
      const E down = floor(at[2] / across);
      u = u + double(x) * (at[2] - across * down), v = v + double(y) * down;
    } else {
      const E right = x > kMost ? floor(u / double(kMost)) : n(0), under = y > kMost ? floor(v / double(kMost)) : n(0);
      if (x > kMost) u = u - double(kMost) * right, v = v + double(y) * right;
      if (y > kMost) v = v - double(kMost) * under, u = u + double(x) * under;
    }
    if (p.level) {  // GridCopies
      const double whole = double(std::bit_ceil(std::max(x, y)));
      const E along = p.after * (whole - 2 * whole / p.size), beside = p.after * double(x >= y ? y : x);
      u = u + (x >= y ? along : beside), v = v + (x >= y ? beside : along);
    }
    if (coords) *coords = std::array{u, v};
    return b.texel(4 * (first + t) + j, u, v);
  }
  static E mixed(E x, E y, E w) { return x + (y - x) * w; }

  /// Component `j` of `of`, a column's texture `t`, mixed at `p`: straight between places, its slopes too, or `lit`: those
  /// of the places, each from the two beside it, mixed likewise, so that what is drawn from it is lit as one smooth thing. One that is
  /// folded at its places has the slopes of its cells however it is asked.
  E value(std::uint32_t t, std::uint32_t of, std::uint32_t j, const Place& p, bool lit) const {
    const std::uint32_t axes = f.axes();
    const bool curve = f.curved(of), folded = f.folded(of), smooth = lit && !folded;
    t = t < 2 ? t * f.textures(main) : 2 * f.textures(main) + (t - 2) * f.textures(of);
    const bool whole = f.kind(of) == Kind::Whole, light = f.kind(of) == Kind::Light && f.width(of) == 4 && j < 3;
    std::array<std::array<E, 4>, 3> at;  // the samples before, at, after and past the cell's low end
    std::array<E, 3> w, end;
    for (std::uint32_t a = 0; a < axes; ++a) {
      end[a] = last(p, a);
      E low = floor(whole ? p.q[a] + 0.5 : p.q[a]);
      // At an end that is held the slope is still that of the cell inside.
      if (((folded && !p.level) || (!curve && f.curved(main))) && f.axis(a).past == schema::Spread::Pad && f.axis(a).count > 1)
        low = select(eq(p.q[a], end[a]), end[a] - 1.0, low);
      w[a] = p.q[a] - low;
      for (int k = 0; k < 4; ++k)
        if ((!curve && smooth) || k == 1 || k == 2) at[a][std::size_t(k)] = within(low + double(k - 1), end[a], a);
    }
    const auto number = [&](const std::array<int, 3>& k) {
      std::array<E, 3> i;
      for (std::uint32_t a = 0; a < axes; ++a) i[a] = at[a][std::size_t(k[a])];
      const E v = texel(t, j, p, i);
      return light ? v * texel(t, 3, p, i) : v;
    };
    if (whole) return number({1, 1, 1});
    if (curve) {
      // Each corner has the value and every derivative. Keep its texel coordinates common across
      // components so codegen emits one fetch per four numbers, including for the normal.
      std::array<E, 3> direction;
      for (std::uint32_t a = 0; a < axes; ++a) {
        direction[a] = f.axis(a).past == schema::Spread::Reflect ? select(lt(at[a][2], at[a][1]), n(-1), n(1)) : n(1);
        if (f.axis(a).past == schema::Spread::Pad) {
          // A held sample is read at f=0, with a tangent only at the actual endpoint.
          w[a] = select(lt(p.q[a], n(0)), n(0), select(lt(end[a], p.q[a]), n(0), w[a]));
        }
      }
      std::array<std::optional<std::array<E, 2>>, 8> coords{};
      const auto sample = [&](const auto& k) {
        std::array<E, 3> i;
        std::uint32_t mask = 0, corner = 0;
        for (std::uint32_t a = 0; a < axes; ++a) {
          i[a] = at[a][1 + (k[a] >> 1)];
          mask |= (k[a] & 1) << a, corner |= (k[a] >> 1) << a;
        }
        return texel(t + j * (axes == 3 ? 2 : 1) + (mask >> 2), mask & 3, p, i, &coords[corner]);
      };
      const auto mix = [&](std::uint32_t a, const std::array<E, 4>& v) {
        const bool mirror = f.axis(a).past == schema::Spread::Reflect;
        const E m = mirror ? v[1] * direction[a] : v[1], next = mirror ? v[3] * direction[a] : v[3];
        const E r = SampleCurve<E>(v[0], v[2], m, next).value(w[a]);
        return select(eq(w[a], n(0)), v[0] + w[a] * m, r);
      };
      return across_axes<E>(axes, sample, mix);
    }
    const auto cell = [&](const std::function<E(std::array<int, 3>)>& corner, bool still) {
      std::array<E, 8> r;
      for (std::uint32_t c = 0; c < 1u << axes; ++c) r[c] = corner({1 + int(c & 1), 1 + int(c >> 1 & 1), 1 + int(c >> 2 & 1)});
      for (std::uint32_t a = 0; a < axes; ++a)
        for (std::uint32_t c = 0; c < 1u << (axes - 1 - a); ++c) r[c] = mixed(r[2 * c], r[2 * c + 1], still ? held(w[a]) : w[a]);
      return r[0];
    };
    const E v = cell(number, smooth);
    if (!smooth) return v;
    E out = v;
    for (std::uint32_t a = 0; a < axes; ++a) {
      const E slope = cell(
          [&](std::array<int, 3> k) {
            std::array<int, 3> lo = k, hi = k;
            --lo[a], ++hi[a];
            const E apart = f.axis(a).past == schema::Spread::Pad ? max(at[a][std::size_t(hi[a])] - at[a][std::size_t(lo[a])], n(1)) : n(2);
            return (number(hi) - number(lo)) / apart;
          },
          true);
      // Past an end that is held nothing changes.
      const E inside = f.axis(a).past == schema::Spread::Pad ? select(lt(p.q[a], n(0)), n(0), select(lt(end[a], p.q[a]), n(0), n(1))) : n(1);
      out = out + slope * inside * (p.q[a] - held(p.q[a]));  // 0, with the slope
    }
    return out;
  }
  /// At `p`, between the field's two moments `share` of the way.
  E at(std::uint32_t column, std::uint32_t j, const Place& p, const E* share, bool smooth) const {
    if (!share) return value(0, column, j, p, smooth);
    const E w = *share, left = 1.0 - w;
    const double h = f.rows().seconds();
    if (f.flow() != kNone) {
      Place x = p, y = p;
      for (std::uint32_t a = 0; a < f.axes(); ++a) {
        const double by = h / f.axis(a).step;
        x.q[a] = p.q[a] - value(2, f.flow(), a, p, smooth) * w * by, y.q[a] = p.q[a] + value(3, f.flow(), a, p, smooth) * left * by;
      }
      return mixed(value(0, column, j, x, smooth), value(1, column, j, y, smooth), w);
    }
    const E now = value(0, column, j, p, smooth), next = value(1, column, j, p, smooth);
    if (f.rate(column) == kNone) return mixed(now, next, w);
    const E a = value(2, f.rate(column), j, p, smooth), c = value(3, f.rate(column), j, p, smooth);
    return now + (next - now) * (w * w * (3.0 - w * 2.0)) + w * left * h * (a * left - c * w);
  }
};

}  // namespace

Graph with_fields(const Graph& kernel, std::span<std::uint32_t> outputs, const std::function<KernelReading(std::uint32_t)>& read,
                  const std::function<std::uint32_t(std::uint32_t)>& moment, std::vector<std::uint32_t>& leaves, std::vector<KernelInfo::Field>& fields, std::string& error) {
  struct Use {
    KernelReading of;
    std::uint32_t field = kNone;
  };
  // The groups of textures first, and the share of each moment: these are the kernel's first leaves.
  std::map<std::uint32_t, Use> uses;
  std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>, std::uint32_t> groups;
  std::uint32_t textures = 0;
  std::vector<std::uint32_t> shares;
  for (std::uint32_t i = 0; i < kernel.nodes.size(); ++i) {
    const ExprNode& node = kernel.nodes[i];
    if (node.op != ExprOp::Field) continue;
    Use u{read(i)};
    if (!u.of.field) return error = "reads a field that can't be read", Graph{};
    const GridField& f = *u.of.field;
    const bool moves = f.moves(u.of.column), wide = node.args.size() > (f.axes() + 1);
    std::uint32_t at = kNone;
    if (f.rows().sampled(u.of.column) && (at = moment(i)) == kNone) return error = "reads a field at a moment that differs over the surface; it is one for all of it", Graph{};
    if (wide && !f.made(u.of.column)) return error = "asks the mean of a field whose numbers are given; only one that a shader makes has smaller copies yet", Graph{};
    const auto [g, fresh] = groups.try_emplace({u.of.node, u.of.column, at}, std::uint32_t(fields.size()));
    u.field = g->second;
    if (fresh) {
      KernelInfo::Field& x = fields.emplace_back();
      x.node = u.of.node, x.column = u.of.column, x.moment = at, x.first = textures, x.field = u.of.field;
      x.textures = f.textures(x.column) * (moves ? 2 : 1);
      const auto beside = f.flow() != kNone ? f.flow() : f.rate(x.column);
      if (moves && beside != kNone) x.textures += 2 * f.textures(beside);
      textures += x.textures;
      if (moves) x.share = std::uint32_t(shares.size()), shares.push_back(kShareLeaf | g->second);
    }
    uses.emplace(i, u);
  }
  // What the outputs need now: the moments are the frame's to know.
  std::vector<std::uint8_t> live(kernel.nodes.size(), 0);
  std::vector<std::uint32_t> stack(outputs.begin(), outputs.end());
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    if (live[x]) continue;
    live[x] = 1;
    const auto use = uses.find(x);
    const std::uint32_t seconds = use == uses.end() ? kNone : use->second.of.field->axes();
    const ExprNode::Operands all = kernel.nodes[x].operands();
    for (std::uint32_t k = 0; k < all.size(); ++k)
      if (k != seconds) stack.push_back(all[k]);
  }

  Builder b;
  std::vector<E> share;
  for (std::uint32_t k = 0; k < shares.size(); ++k) share.push_back(b.read(k));
  std::vector<std::uint32_t> kept = shares;
  std::size_t leaf = 0;
  std::set<std::uint32_t> folds;
  std::vector<std::uint32_t> to(kernel.nodes.size(), kNone);
  for (std::uint32_t i = 0; i < kernel.nodes.size(); ++i) {
    const ExprNode& node = kernel.nodes[i];
    const auto use = uses.find(i);
    const bool given = node.op == ExprOp::Read || node.op == ExprOp::Time;
    const std::uint32_t name = given ? leaves[leaf++] : 0;
    if (!live[i]) continue;
    if (use == uses.end()) {
      ExprNode copy = node;
      for (std::uint32_t* o : {&copy.a, &copy.b, &copy.c})
        if (*o != kNone) *o = to[*o];
      for (std::uint32_t& o : copy.args) o = to[o];
      if (node.op == ExprOp::Read) copy.index = std::uint32_t(kept.size());
      if (given) kept.push_back(name);
      to[i] = b.append(std::move(copy)).id;
      continue;
    }
    const KernelReading& of = use->second.of;
    const KernelInfo::Field& x = fields[use->second.field];
    const GridField& f = *of.field;
    const Reader r{b, f, x.first, x.column};
    Reader::Place p;
    for (std::uint32_t a = 0; a < f.axes(); ++a)
      p.q[a] = min(max((E{&b, to[node.args[a]]} - f.axis(a).first) / f.axis(a).step, b.constant(-kMostPlace)), b.constant(f.axis(a).count + kMostPlace));
    // What is carried by a flow is folded where it comes from, which is no line of the surface's grid.
    if (f.folded(of.column) && f.flow() == kNone)
      for (std::uint32_t a = 0; a < f.axes(); ++a)
        if (f.axis(a).count > 1 && folds.insert(p.q[a].id).second) b.graph.grid_folds.emplace_back(f.axis(a).count - 1., p.q[a].id, f.axis(a).past != schema::Spread::Pad);
    const E* w = x.share == kNone ? nullptr : &share[x.share];
    E v;
    const auto told = [&](const std::function<E(std::uint32_t)>& component) {
      const E c = component(of.component);
      if (f.kind(of.column) != Kind::Light || f.width(of.column) != 4 || of.component == 3) return c;
      const E alpha = component(3);
      return c / select(eq(alpha, b.constant(0)), b.constant(1), alpha);
    };
    if (node.args.size() <= (f.axes() + 1)) {
      const auto beside = f.flow() != kNone ? f.flow() : f.rate(of.column);
      const bool smooth = f.kind(of.column) != Kind::Whole && !f.curved(of.column) && (!w || beside == kNone || !f.curved(beside));
      v = told([&](std::uint32_t j) { return r.at(of.column, j, p, w, smooth); });
    } else {
      // The mean over a cell: of the two levels of copies about its size, as FieldGrid.mean has it.
      const E width = E{&b, to[node.args.back()]};
      std::array<std::uint32_t, 3> count{1, 1, 1};
      E cells = b.constant(1);
      for (std::uint32_t a = 0; a < f.axes(); ++a) cells = max(cells, abs(width / f.axis(a).step)), count[a] = f.axis(a).count;
      const double levels = GridCopies::of(GridTexture::of(count)).levels;
      if (levels == 0) {
        v = told([&](std::uint32_t j) { return r.at(of.column, j, p, w, false); });
      } else {
        const E level = r.held(min(log(cells) * (1 / std::log(2.0)), b.constant(levels))), low = min(floor(level), b.constant(levels - 1));
        const auto in = [&](E l) {
          Reader::Place at;
          at.level = true;
          at.size = floor(exp(l * std::log(2.0)) + 0.5);  // a power of two to the last bit
          at.after = min(l, b.constant(1));
          for (std::uint32_t a = 0; a < f.axes(); ++a) at.q[a] = (p.q[a] + 0.5) / at.size - 0.5;
          return at;
        };
        const Reader::Place fine = in(low), coarse = in(low + 1.0);
        const E way = f.kind(of.column) == Kind::Whole ? floor(level - low + 0.5) : level - low;
        v = told([&](std::uint32_t j) { return Reader::mixed(r.at(of.column, j, fine, w, false), r.at(of.column, j, coarse, w, false), way); });
      }
    }
    to[i] = v.id;
  }
  for (std::uint32_t& o : outputs) o = to[o];
  leaves = std::move(kept);
  b.graph.contents = kernel.contents, b.graph.tables = kernel.tables;
  return std::move(b.graph);
}

}  // namespace palladion::eval
