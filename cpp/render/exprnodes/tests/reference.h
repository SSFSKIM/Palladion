// What a surface's streams must be, from its graph on the CPU: eval::Program in binary64 at the binary32 parameters and
// leaves that the kernels read, and abi.h's rules for the flags, the fallback normals, the triangles and the seam. It
// shares no code with either evaluator of the GPU.
//
// The tolerances are S5's, registered before any GPU ran (docs/doperpowers/ledgers/2026-12-05-p1-s5-findings.md):
// - a position within 1e-4 of the step's largest coordinate, or within twice the bound that the evaluator gives of a
//   binary32 evaluation's error where that is more, and as far again as the sample's parameters may have been rounded;
//   Where the evaluator gives no bound (a square root at 0), twice what moving the leaves and parameters as below does;
// - a normal within 1e-3 rad, or twice its bound; a direction whose bound is above 0.5 rad (the tangents cancel, or
//   vanish, or are a coarse table's) is only at right angles to tangents within their bounds, and counted as undecided;
// - at a decision within 2^-16 of its threshold, the value on either side of it.
// Flags, triangles, welded positions and the seam's decision are exact, except where a rounding inside those bounds
// decides one: such a sample's flag or a seam word's bit is undecided and counted. What is not finite in binary64 must be
// flagged where it stays so with every leaf and parameter moved by 2^-16 of itself, a zero not at all (reads sqrt's
// slope at an exact 0, but not at a 0 that a rounding moves). No word of the draw stream is NaN or infinite, flagged or not.
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/expr_program.h"
#include "palladion/render/expr/abi.h"
#include "palladion/render/expr/lowering.h"
#include "palladion/render/exprnodes/layout.h"
#include "palladion/scene/description.h"

namespace palladion::render::exprnodes::test {

/// What a surface's streams have against the reference: the words (S), triangles (I), flags (F) and positions and normals
/// (A) that are not what they must be, and how much was decided.
struct Judged {
  std::uint64_t a = 0, f = 0, i = 0, s = 0, length = 0;
  std::uint64_t samples = 0, positions = 0, normals = 0, fallbacks = 0, welded = 0, seam_bits = 0, undecided_bits = 0;
  std::uint64_t sides = 0;  // normals of the sides of folds
  double worst_position = 0, worst_normal = 0;  // of the largest coordinate, and radians, where S5's floors held
  std::vector<std::string> first;
  std::uint64_t faults() const { return a + f + i + s + length; }
  void say(const std::string& what) {
    if (first.size() < 8) first.push_back(what);
  }
  void add(const Judged& o) {
    a += o.a, f += o.f, i += o.i, s += o.s, length += o.length;
    samples += o.samples, positions += o.positions, normals += o.normals, fallbacks += o.fallbacks, welded += o.welded;
    sides += o.sides, seam_bits += o.seam_bits, undecided_bits += o.undecided_bits;
    worst_position = std::max(worst_position, o.worst_position), worst_normal = std::max(worst_normal, o.worst_normal);
    for (const auto& x : o.first) say(x);
  }
};

class Reference {
 public:
  /// Of the surface `k`, whose resource is `graph`. Evaluates every sample of every step.
  static std::optional<Reference> of(const eval::Graph& graph, const scene::Kernel& k, std::string& error) {
    Reference r;
    auto program = eval::Program::compile(graph, k.outputs, 2, error);
    const auto lowered = expr::lower(graph, k.outputs, 2, error);
    if (!program || !lowered) return std::nullopt;
    r.program_ = std::move(*program);
    r.gu_ = k.u_samples, r.gv_ = k.v_samples;
    r.domain_ = k.domain;
    r.steps_ = k.leaf_count ? std::uint32_t(k.params.size() / k.leaf_count) : 1;
    r.folds_ = k.folds;
    for (const eval::ExprNode& node : lowered->graph.nodes) r.inverses_ |= node.op == eval::ExprOp::Asin || node.op == eval::ExprOp::Acos;
    for (const auto& [index, table] : graph.tables) r.smooth_ |= table && !table->corners;
    // The leaves' order is the lowering's; what a leaf is, its node says.
    for (std::uint32_t s = 0; s < r.steps_; ++s) {
      Step step;
      for (std::uint32_t n = 0; n < lowered->graph.nodes.size(); ++n) {
        const std::uint32_t slot = lowered->leaf_slot[n];
        if (slot == expr::kNone) continue;
        const eval::ExprNode& node = lowered->graph.nodes[n];
        const double value = k.params[std::size_t(s) * k.leaf_count + slot];
        if (node.op == eval::ExprOp::Time) step.time = value;
        if (node.op != eval::ExprOp::Read) continue;
        if (step.reads.size() <= node.index) step.reads.resize(node.index + 1);
        step.reads[node.index] = value;
      }
      r.step_.push_back(std::move(step));
    }
    if (!r.find_folds(graph, k.outputs, error)) return std::nullopt;
    // The surface's own samples at each step, and then those of each side.
    const std::uint32_t threads = std::clamp(std::thread::hardware_concurrency(), 1u, 8u), rows = (1 + r.sides()) * r.steps_ * r.gv_;
    r.at_.resize(std::size_t(rows) * r.gu_);
    std::vector<std::thread> pool;
    for (std::uint32_t t = 0; t < threads; ++t)
      pool.emplace_back([&r, t, threads, rows] {
        for (std::uint32_t row = t; row < rows; row += threads)
          for (std::uint32_t x = 0; x < r.gu_; ++x) r.at_[std::size_t(row) * r.gu_ + x] = r.evaluate(row / r.gv_ % r.steps_, x, row % r.gv_, nullptr, row / r.gv_ / r.steps_);
      });
    for (std::thread& t : pool) t.join();
    return r;
  }

  /// `got`: the surface's streams, laid out as `l` says. `loose_inverses`: the driver's asin and acos have the error that
  /// Vulkan allows them (inherited from atan2's 4,096 ULP, of values up to pi) and no less, as Mesa's CPU driver's have.
  Judged judge(const StreamsLayout& l, std::span<const std::uint32_t> got, const std::string& what, bool loose_inverses) const {
    Judged out;
    const double share = loose_inverses && inverses_ ? std::max(kPosition, 0x1p-11) : kPosition;
    if (l != streams_layout(gu_, gv_, steps_, false, folds_) || got.size() * 4 != l.bytes()) {
      out.length = 1;
      out.say(what + ": " + std::to_string(got.size() * 4) + " bytes for a layout of " + std::to_string(l.bytes()));
      return out;
    }
    for (std::uint32_t s = 0; s < steps_; ++s) judge_step(l, got, s, share, what + " step " + std::to_string(s), out);
    return out;
  }

 private:
  using V3 = std::array<double, 3>;
  static constexpr double kPosition = 1e-4, kDirection = 1e-3, kUndecidedDirection = 0.5, kBounds = 2, kNear = 0x1p-16;
  static constexpr std::uint32_t kFlags = expr::abi::kFlagNormalFallback | expr::abi::kFlagDerivative |
                                          expr::abi::kFlagPosition | expr::abi::kFlagNormalUndetermined;

  struct Step {
    double time = 0;
    std::vector<double> reads;
  };
  struct Sample {
    std::array<eval::Dual, 3> v;
    std::array<eval::Err, 3> e;
    bool near = false;     // a decision lies at its threshold
    bool bounded = false;  // every number is finite, and so is its bound
    bool nan = false;      // a position is no number
    V3 most{};             // where it is not bounded: how far moving what the formula reads moves a coordinate, or NaN
    /// How far coordinate k of a binary32 evaluation may be from here, `slack` the parameters' own rounding.
    double reach(int k, const std::array<double, 2>& slack) const {
      if (!bounded) return kBounds * most[k];
      return kBounds * e[k].v + std::abs(v[k].d[0]) * slack[0] + std::abs(v[k].d[1]) * slack[1];
    }
    V3 p() const { return {v[0].v, v[1].v, v[2].v}; }
    V3 d(int t) const { return {v[0].d[t], v[1].d[t], v[2].d[t]}; }
    V3 de(int t) const { return {e[0].d[t], e[1].d[t], e[2].d[t]}; }
  };
  /// The words of one step.
  struct Words {
    std::span<const std::uint32_t> all;
    std::uint64_t draw, flags;
    std::uint32_t flag(std::uint32_t i) const { return all[flags + i]; }
    bool out(std::uint32_t i) const { return flag(i) & expr::abi::kFlagPosition; }
    V3 vec(std::uint32_t i, std::uint32_t at) const {
      const std::uint32_t* w = &all[draw + std::uint64_t(i) * expr::abi::kStreamFloats + at];
      return {std::bit_cast<float>(w[0]), std::bit_cast<float>(w[1]), std::bit_cast<float>(w[2])};
    }
    V3 p(std::uint32_t i) const { return vec(i, 0); }
    V3 n(std::uint32_t i) const { return vec(i, 3); }
  };

  static V3 sub(const V3& a, const V3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
  static V3 cross(const V3& a, const V3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
  }
  static double length(const V3& a) { return std::hypot(a[0], a[1], a[2]); }
  static double angle(const V3& a, const V3& b) {
    return std::atan2(length(cross(a, b)), a[0] * b[0] + a[1] * b[1] + a[2] * b[2]);
  }
  static double largest(const V3& a) { return std::max({std::abs(a[0]), std::abs(a[1]), std::abs(a[2])}); }

  float parameter(int axis, std::uint32_t x) const {
    const std::uint32_t n = axis ? gv_ : gu_;
    const float a = domain_[2 * axis], b = domain_[2 * axis + 1];
    return a + (b - a) * (float(x) / float(n - 1));
  }
  /// How far the kernel's own binary32 parameter may be from `parameter`: it may fuse, and divide within 2.5 ulp.
  std::array<double, 2> slack() const {
    std::array<double, 2> out;
    for (int k = 0; k < 2; ++k) {
      const double a = domain_[2 * k], b = domain_[2 * k + 1];
      out[k] = 0x1p-23 * (std::max(std::abs(a), std::abs(b)) + 3 * std::abs(b - a));
    }
    return out;
  }

  /// The formula with the sample's parameters and the step's leaves each moved down, not and up, by 2^-16 of itself (and a
  /// parameter by what the kernel's own may be off): `see` has each value, and ends it by false.
  template <class See>
  void moved(std::uint32_t s, std::uint32_t x, std::uint32_t y, See see) const {
    const std::array<double, 2> rounded = slack();
    const double centre[2] = {parameter(0, x), parameter(1, y)};
    std::array<double, 2> move;
    for (int k = 0; k < 2; ++k) {
      const std::uint32_t i = k ? y : x, last = (k ? gv_ : gu_) - 1;
      const double a = domain_[2 * k], b = domain_[2 * k + 1];
      const bool exact = i == 0 || (i == last && double(float(b - a)) == b - a);  // the kernel's parameter is this one
      move[k] = kNear * std::abs(centre[k]) + (exact ? 0 : rounded[k]);
    }
    for (int m = 0; m < 27; ++m) {
      const double du = m % 3 - 1, dv = m / 3 % 3 - 1, dl = 1 + (m / 9 - 1) * kNear;
      const double params[2] = {centre[0] + du * move[0], centre[1] + dv * move[1]};
      std::vector<double> reads = step_[s].reads;
      for (double& r : reads) r *= dl;
      std::array<eval::Dual, 3> v;
      program_.evaluate(eval::Point{step_[s].time * dl, params, reads}, v);
      if (!see(v)) return;
    }
  }

  std::uint32_t sides() const { return folds_ == 3 ? 4 : folds_ ? 2 : 0; }
  /// Whether side `side` (from 1 on) lies after a line across `axis`, and not before it.
  bool after(std::uint32_t side, int axis) const { return (side - 1) >> (folds_ == 3 ? axis : 0) & 1; }
  /// Which lines of the grid lie on a fold, from the graph in binary64.
  bool find_folds(const eval::Graph& graph, std::span<const std::uint32_t> outputs, std::string& error) {
    if (!folds_) return true;
    for (int axis : {0, 1}) on_[axis].assign(std::size_t(steps_) * (axis ? gv_ : gu_), false);
    for (const eval::Fold& f : eval::folds_of(graph, outputs)) {
      const eval::ExprNode& n = graph.nodes[f.node];
      const eval::SampledTable& t = *graph.tables.at(n.resource);
      const std::uint32_t place[] = {n.a};
      const auto program = eval::Program::compile(graph, place, 2, error);
      if (!program) return false;
      const std::uint32_t lines = f.axis ? gv_ : gu_;
      for (std::uint32_t s = 0; s < steps_; ++s) {
        std::vector<double> places;
        for (std::uint32_t i = 0; i < lines; ++i) {
          const double params[2] = {f.axis ? 0.4 : parameter(0, i), f.axis ? parameter(1, i) : 0.4};
          std::array<eval::Dual, 1> v;
          program->evaluate(eval::Point{step_[s].time, params, step_[s].reads}, v);
          places.push_back((v[0].v - t.domain_min) / (t.domain_max - t.domain_min) * (t.count() - 1));
        }
        for (std::uint32_t i = 0; i < lines; ++i) {
          double cell = 1;
          if (i) cell = std::min(cell, std::abs(places[i] - places[i - 1]));
          if (i + 1 < lines) cell = std::min(cell, std::abs(places[i + 1] - places[i]));
          const double entry = std::round(places[i]);
          if (entry >= 0 && entry < t.count() && std::abs(places[i] - entry) < std::max(1e-6 * t.count(), cell / 256)) on_[f.axis][std::size_t(s) * lines + i] = true;
        }
      }
    }
    return true;
  }
  /// The side of which a corner of the cell (x, y) is: 0 where no fold passes through it.
  std::uint32_t side_of(std::uint32_t s, std::uint32_t corner, std::uint32_t x, std::uint32_t y) const {
    if (!folds_) return 0;
    const std::uint32_t at[2] = {corner % gu_, corner / gu_}, cell[2] = {x, y}, lines[2] = {gu_, gv_};
    std::uint32_t side = 0;
    bool any = false, later[2];
    for (int a : {0, 1}) {
      const bool on = on_[a][std::size_t(s) * lines[a] + at[a]];
      any |= on, later[a] = on ? at[a] == cell[a] : at[a] + 1 < lines[a];
    }
    for (int a = 1; a >= 0; --a)
      if (folds_ >> a & 1) side = 2 * side + later[a];
    return any ? 1 + side : 0;
  }

  /// `side`, from 1 on: a 64th of a cell away, on that side of the lines.
  Sample evaluate(std::uint32_t s, std::uint32_t x, std::uint32_t y, eval::Decisions* decisions, std::uint32_t side = 0) const {
    double params[2] = {parameter(0, x), parameter(1, y)};
    for (int a = 0; side && a < 2; ++a)
      if (folds_ >> a & 1) params[a] += (after(side, a) ? 1 : -1) * (double(domain_[2 * a + 1]) - domain_[2 * a]) / ((a ? gv_ : gu_) - 1) / 64;
    eval::Decisions own;
    own.near_margin = kNear;
    eval::Decisions& d = decisions ? *decisions : own;
    Sample out;
    program_.bound({step_[s].time, params, step_[s].reads}, out.v, out.e, &d);
    out.near = !d.near.empty();
    out.bounded = true;
    for (int k = 0; k < 3; ++k) {
      out.nan |= std::isnan(out.v[k].v);
      for (const double n : {out.v[k].v, out.v[k].d[0], out.v[k].d[1], out.e[k].v, out.e[k].d[0], out.e[k].d[1]})
        out.bounded &= std::isfinite(n);
      out.bounded &= !out.e[k].unbounded;
    }
    if (!out.bounded) {
      moved(s, x, y, [&](const std::array<eval::Dual, 3>& v) {
        for (int k = 0; k < 3; ++k) {
          const double off = std::abs(v[k].v - out.v[k].v);
          out.most[k] = std::isnan(off) || std::isnan(out.most[k]) ? std::numeric_limits<double>::quiet_NaN() : std::max(out.most[k], off);
        }
        return true;
      });
    }
    return out;
  }
  const Sample& at(std::uint32_t s, std::uint32_t i) const { return at_[std::size_t(s) * gu_ * gv_ + i]; }

  /// What sample `i` has against `c`: "" where nothing, else the fault, with its region first.
  std::string fault(const Sample& c, const Words& w, std::uint32_t i, bool welded, double largest_coordinate, double floor, Judged* count) const {
    namespace abi = expr::abi;
    const std::uint32_t flags = w.flag(i);
    const V3 want = c.p(), p = w.p(i), n = w.n(i);
    const std::array<double, 2> rounded = slack();
    if (c.bounded && (flags & (abi::kFlagPosition | abi::kFlagDerivative))) return "F: flagged where every number is finite";
    if (!w.out(i) && !c.nan && !welded) {
      double worst = 0;
      bool floors = true;
      for (int k = 0; k < 3; ++k) {
        const double reach = c.reach(k, rounded), off = std::abs(p[k] - want[k]);
        if (!std::isfinite(want[k]) || !std::isfinite(reach)) return "";
        if (!(off <= std::max(floor, reach))) return "A: a position " + number(off) + " off";
        worst = std::max(worst, off / largest_coordinate);
        floors &= reach <= floor;
      }
      if (count) {
        ++count->positions;
        if (floors) count->worst_position = std::max(count->worst_position, worst);
      }
    }
    const V3 pu = c.d(0), pv = c.d(1), normal = cross(pu, pv);
    const double bound = (length(c.de(0)) * length(pv) + length(pu) * length(c.de(1))) / length(normal) + 0x1p-21;
    if (c.bounded && !(bound <= kUndecidedDirection) && !(flags & abi::kFlagNormalFallback)) {
      // n's own rounding, where the tangents nearly cancel.
      const double own = kDirection + 0x1p-21 * length(pu) * length(pv) / length(normal);
      for (int t = 0; t < 2; ++t) {
        double along = 0, reach = own * length(c.d(t));
        for (int k = 0; k < 3; ++k) along += n[k] * c.d(t)[k], reach += kBounds * std::abs(n[k]) * c.de(t)[k];
        if (std::abs(along) > reach) return "A: a normal " + number(std::abs(along)) + " along a tangent";
      }
    }
    if (c.bounded && bound <= kUndecidedDirection) {
      if (flags & abi::kFlagNormalFallback) return "F: a fallback where the tangents give a normal";
      const double off = angle(normal, n);
      if (!(off <= std::max(kDirection, kBounds * bound))) return "A: a normal " + number(off) + " rad off";
      if (count) {
        ++count->normals;
        if (kBounds * bound <= kDirection) count->worst_normal = std::max(count->worst_normal, off);
      }
    }
    return "";
  }
  static std::string number(double v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.3g", v);
    return b;
  }

  void judge_step(const StreamsLayout& l, std::span<const std::uint32_t> got, std::uint32_t s, double share, const std::string& what, Judged& out) const {
    namespace abi = expr::abi;
    const std::uint32_t count = gu_ * gv_;
    const Words w{got, l.draw_offset(s) / 4, l.flags_offset(s) / 4};
    double extent = 0;
    for (std::uint32_t i = 0; i < count; ++i)
      for (const double v : at(s, i).p())
        if (std::isfinite(v)) extent = std::max(extent, std::abs(v));
    const double floor = share * extent;

    // The seam: a bit of a word is any of its pairs'.
    const std::uint32_t* seam = &got[l.seam_offset(s) / 4];
    std::uint32_t closed = 0;
    for (std::uint32_t k = 0; k < l.seam_words; ++k) {
      Bits any;
      for (std::uint32_t t = k * abi::kGroupSize; t < std::min((k + 1) * abi::kGroupSize, gu_ + gv_); ++t) {
        const Bits b = t < gv_ ? pair(w, s, true, t) : pair(w, s, false, t - gv_);
        any.set |= b.set, any.undecided |= b.undecided;
      }
      any.undecided &= ~any.set;
      out.undecided_bits += std::popcount(any.undecided), out.seam_bits += 4 - std::popcount(any.undecided);
      if ((seam[k] & ~any.undecided) != any.set) {
        ++out.s;
        out.say(what + " S: seam word " + std::to_string(k) + " is " + std::to_string(seam[k]) + ", not " + std::to_string(any.set) +
                (any.undecided ? " (undecided: " + std::to_string(any.undecided) + ")" : ""));
      }
      closed |= seam[k];
    }
    const bool u = gu_ >= 3 && !(closed & abi::kSeamOpenU) && (closed & abi::kSeamExtentU);
    const bool v = gv_ >= 3 && !(closed & abi::kSeamOpenV) && (closed & abi::kSeamExtentV);

    for (std::uint32_t i = 0; i < count; ++i) {
      const std::uint32_t x = i % gu_, y = i / gu_, flags = w.flag(i);
      const std::string where = what + " sample (" + std::to_string(x) + ", " + std::to_string(y) + ") ";
      ++out.samples;
      const std::uint32_t from = (v && y + 1 == gv_ ? 0 : y) * gu_ + (u && x + 1 == gu_ ? 0 : x);
      if (from != i) {
        out.welded += !w.out(i);
        const std::uint32_t *a = &got[w.draw + std::uint64_t(i) * abi::kStreamFloats], *b = &got[w.draw + std::uint64_t(from) * abi::kStreamFloats];
        if (!std::equal(a, a + 3, b)) ++out.a, out.say(where + "A: is not welded to its other side");
      }
      const Sample& c = at(s, i);
      if (!finite(w.p(i)) || !finite(w.n(i))) {
        ++out.a, out.say(where + "A: a word that is NaN or infinite");
        continue;
      }
      std::string why = fault(c, w, i, from != i, extent, floor, &out);
      if (!why.empty() && c.near) {  // either side of a decision at its threshold is right
        eval::Decisions near;
        near.near_margin = kNear;
        evaluate(s, x, y, &near);
        for (std::uint32_t m = 0; near.near.size() <= 4 && m < 1u << near.near.size() && !why.empty(); ++m) {
          eval::Decisions forced;
          for (std::size_t k = 0; k < near.near.size(); ++k) forced.forced.push_back({near.near[k].at, int(m >> k & 1)});
          if (fault(evaluate(s, x, y, &forced), w, i, from != i, extent, floor, nullptr).empty()) why.clear();
        }
      }
      if (why.empty()) why = unflagged(c, flags, s, x, y, out);
      if (why.empty()) why = rest(w, i, flags, u, v, out);
      if (why.empty()) continue;
      ++(why[0] == 'F' ? out.f : out.a);
      out.say(where + why);
    }

    // The sides of the samples on its folds: the surface's own places, and the normals that it has on each side.
    for (std::uint32_t side = 1; side <= sides(); ++side)
      for (std::uint32_t i = 0; i < count; ++i) {
        if (!on_[0][std::size_t(s) * gu_ + i % gu_] && !on_[1][std::size_t(s) * gv_ + i / gu_]) continue;  // named by no triangle
        const std::uint32_t c = side * l.side_corners() + i;
        const std::string where = what + " side " + std::to_string(side) + " of sample (" + std::to_string(i % gu_) + ", " + std::to_string(i / gu_) + ") ";
        if (w.flag(c)) ++out.f, out.say(where + "F: is flagged");
        const std::uint32_t *a = &got[w.draw + std::uint64_t(i) * abi::kStreamFloats], *b = &got[w.draw + std::uint64_t(c) * abi::kStreamFloats];
        if (!std::equal(a, a + 3, b)) ++out.a, out.say(where + "A: is elsewhere");
        const Sample& sample = at_[std::size_t(side * steps_ + s) * count + i];
        const V3 normal = cross(sample.d(0), sample.d(1)), n = w.n(c);
        if (!finite(n) || !(std::abs(length(n) - 1) <= 1e-5 || n == V3{})) ++out.a, out.say(where + "A: a normal of no length");
        // Off its line a table with corners has one slope, and here no bound is asked for, which allows a coarse table's to be
        // mixed. A smooth one's is; and outside of the surface there may be nothing.
        if (smooth_ || !finite(normal) || !(length(normal) > 1e-6 * length(sample.d(0)) * length(sample.d(1)))) continue;
        ++out.sides;
        if (const double off = angle(normal, n); !(off <= 1e-2)) ++out.a, out.say(where + "A: a normal " + number(off) + " rad off its side's");
      }

    // The triangles, from the flags that the streams hold.
    const bool flip = (domain_[1] < domain_[0]) != (domain_[3] < domain_[2]);
    const std::uint32_t* index = &got[l.index_offset(s) / 4];
    const auto left_out = [&](std::uint32_t corner) {  // by one list for all steps, where it has no place at one of them
      if (l.index_streams() == l.steps) return w.out(corner);
      for (std::uint32_t k = 0; k < l.steps; ++k)
        if (Words{got, l.draw_offset(k) / 4, l.flags_offset(k) / 4}.out(corner)) return true;
      return false;
    };
    for (std::uint32_t c = 0; c < l.cells; ++c) {
      const std::uint32_t i00 = c / (gu_ - 1) * gu_ + c % (gu_ - 1), i10 = i00 + 1, i01 = i00 + gu_, i11 = i01 + 1;
      std::array<std::uint32_t, 6> want{i00, i10, i11, i00, i11, i01};
      if (flip) std::swap(want[1], want[2]), std::swap(want[4], want[5]);
      for (std::uint32_t t : {0u, 3u})
        if (left_out(want[t]) || left_out(want[t + 1]) || left_out(want[t + 2])) want[t + 1] = want[t + 2] = i00;
        else
          for (std::uint32_t n = t; n < t + 3; ++n) want[n] += side_of(s, want[n], c % (gu_ - 1), c / (gu_ - 1)) * l.side_corners();
      if (std::equal(want.begin(), want.end(), index + std::size_t(c) * 6)) continue;
      ++out.i;
      out.say(what + " I: cell " + std::to_string(c) + "'s triangles");
    }
  }

  static bool finite(const V3& a) { return std::isfinite(a[0]) && std::isfinite(a[1]) && std::isfinite(a[2]); }

  /// The flags that binary64 values ask for, once rounded to binary32. A fallback where the normal has nothing to come
  /// from: a tangent that is not finite, or no product of two components that is not 0 (a difference of equal products may
  /// be a rounding's).
  static std::uint32_t asked(const std::array<eval::Dual, 3>& v) {
    namespace abi = expr::abi;
    bool position = true, derivative = true, turned = false;
    for (int k = 0; k < 3; ++k) {
      position &= std::isfinite(float(v[k].v)) != 0;
      for (int t = 0; t < 2; ++t) derivative &= std::isfinite(float(v[k].d[t])) != 0;
      for (int o = 0; o < 3; ++o) turned |= o != k && v[k].d[0] * v[o].d[1] != 0;
    }
    return (position ? 0 : abi::kFlagPosition) | (derivative ? 0 : abi::kFlagDerivative) |
           (derivative && turned ? 0 : abi::kFlagNormalFallback);
  }

  /// Whether a flag is missing that every evaluation near the sample asks for.
  std::string unflagged(const Sample& c, std::uint32_t flags, std::uint32_t s, std::uint32_t x, std::uint32_t y, Judged& out) const {
    namespace abi = expr::abi;
    const std::uint32_t here = asked(c.v);
    if (here & flags & abi::kFlagPosition) ++out.positions;
    if (here & flags & abi::kFlagNormalFallback) ++out.normals;
    std::uint32_t missing = here & ~flags;
    if (!missing) return "";
    moved(s, x, y, [&](const std::array<eval::Dual, 3>& v) { return (missing &= asked(v)) != 0; });
    if (missing & abi::kFlagPosition) return "F: no position flag where there is no surface";
    if (missing & abi::kFlagDerivative) return "F: no derivative flag where a tangent is not finite";
    if (missing) return "F: no fallback where the tangents give no normal";
    return "";
  }

  /// What abi.h says of a sample's own words: the flags that there are, a unit normal, and the ring's where it fell back.
  std::string rest(const Words& w, std::uint32_t i, std::uint32_t flags, bool u, bool v, Judged& out) const {
    namespace abi = expr::abi;
    if (flags & ~kFlags) return "F: a flag that there is not";
    const V3 n = w.n(i);
    const bool fell = flags & abi::kFlagNormalFallback, zero = n == V3{};
    if (((flags & abi::kFlagNormalUndetermined) != 0) != (fell && zero)) return "F: the undetermined flag and the normal disagree";
    if (!zero && !(std::abs(length(n) - 1) <= 1e-5)) return "A: a normal of length " + number(length(n));
    if (zero && !fell) return "A: no normal and no fallback";
    if (w.out(i) && !(fell && zero)) return "A: a normal where there is no surface";
    if (!fell || w.out(i)) return "";
    // Its ring, counter-clockwise; one that holds a welded sample was read before the weld, and is left.
    constexpr int kRing[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
    const int x = int(i % gu_), y = int(i / gu_), gu = int(gu_), gv = int(gv_);
    if ((u && x + 2 >= gu) || (v && y + 2 >= gv)) return "";
    V3 sum{};
    double all = 0, sides = 0;
    for (int k = 0; k < 8; ++k) {
      const int ax = x + kRing[k][0], ay = y + kRing[k][1], bx = x + kRing[(k + 1) % 8][0], by = y + kRing[(k + 1) % 8][1];
      if (std::min({ax, ay, bx, by}) < 0 || std::max(ax, bx) >= gu || std::max(ay, by) >= gv) continue;
      const std::uint32_t a = std::uint32_t(ay * gu + ax), b = std::uint32_t(by * gu + bx);
      if (w.out(a) || w.out(b)) continue;
      const V3 to_a = sub(w.p(a), w.p(i)), to_b = sub(w.p(b), w.p(i)), c = cross(to_a, to_b);
      all += length(c), sides += length(to_a) * length(to_b);
      for (int d = 0; d < 3; ++d) sum[d] += c[d];
    }
    if ((domain_[1] < domain_[0]) != (domain_[3] < domain_[2])) sum = {-sum[0], -sum[1], -sum[2]};
    if (sides == 0) return zero ? "" : "A: a fallback normal of no triangle";
    // The ring's faces cancel, or have no area but what binary32 leaves of two products that are one: nothing without a
    // fused multiply-add, and with one (Metal's compiler makes them) a rounding, up to 2^-22 of the sides, of any direction.
    // No triangle there has a pixel, so its normal is seen by nobody.
    if (length(sum) < std::max(1e-2 * all, 0x1p-15 * sides)) return "";
    ++out.fallbacks;
    if (zero) return "A: no fallback normal where its ring gives one";
    const double off = angle(sum, n);
    return off <= 1e-2 ? "" : "A: a fallback normal " + number(off) + " rad off its ring's";
  }

  struct Bits {
    std::uint32_t set = 0, undecided = 0;
  };
  /// The seam bits of one pair of end samples of the range along u or v, from the evaluator's positions.
  Bits pair(const Words& w, std::uint32_t s, bool along_u, std::uint32_t k) const {
    namespace abi = expr::abi;
    const std::uint32_t n = along_u ? gu_ : gv_, m = along_u ? gv_ : gu_, stride = along_u ? 1 : gu_, line = along_u ? gu_ : 1;
    const std::uint32_t open = along_u ? abi::kSeamOpenU : abi::kSeamOpenV, extent = along_u ? abi::kSeamExtentU : abi::kSeamExtentV;
    if (n < 3) return {};
    const std::array<double, 2> rounded = slack();
    const auto off = [&](std::uint32_t a, std::uint32_t b, int d) { return at(s, a).reach(d, rounded) + at(s, b).reach(d, rounded); };
    double cell = 0, cell_off = 0;
    for (std::int64_t row = std::int64_t(k) - 1; row <= std::int64_t(k) + 1; ++row) {
      if (row < 0 || row >= m) continue;
      const std::uint32_t first = std::uint32_t(row) * line, last = first + (n - 1) * stride;
      for (const auto& [a, b] : {std::pair(first, first + stride), std::pair(last, last - stride)}) {
        if (w.out(a) || w.out(b)) continue;
        if (!at(s, a).bounded || !at(s, b).bounded) return {0, open | extent};
        cell = std::max(cell, largest(sub(at(s, b).p(), at(s, a).p())));
        for (int d = 0; d < 3; ++d) cell_off = std::max(cell_off, off(a, b, d));
      }
    }
    Bits out;
    if (cell > cell_off) out.set |= extent;
    else if (cell_off > 0) out.undecided |= extent;
    const std::uint32_t a = k * line, b = a + (n - 1) * stride;
    if (w.out(a) || w.out(b)) {
      if (w.out(a) != w.out(b)) out.set |= open;
      return out;
    }
    if (!at(s, a).bounded || !at(s, b).bounded) return {out.set, out.undecided | open};
    const V3 pa = at(s, a).p(), pb = at(s, b).p();
    bool apart = false, unsure = false;
    for (int d = 0; d < 3; ++d) {
      const double gap = std::abs(pb[d] - pa[d]), near = off(a, b, d), size = 0x1p-18 * std::max(std::abs(pa[d]), std::abs(pb[d]));
      const auto bound = [&](double c) { return 0x1p-14 * double(n - 1) * std::max(c, 0.0) + size; };
      apart |= gap - near > bound(cell + cell_off);
      unsure |= gap + near > bound(cell - cell_off);
    }
    if (apart) out.set |= open;
    else if (unsure) out.undecided |= open;
    return out;
  }

  Reference() = default;
  eval::Program program_;
  std::uint32_t gu_ = 0, gv_ = 0, steps_ = 0, folds_ = 0;
  std::array<std::vector<bool>, 2> on_;  // of the lines across u and across v at each step, whether one lies on a fold
  std::array<float, 4> domain_{};
  bool inverses_ = false;  // asin or acos is in the graph
  bool smooth_ = false;    // and a table without corners
  std::vector<Step> step_;
  std::vector<Sample> at_;
};

}  // namespace palladion::render::exprnodes::test
