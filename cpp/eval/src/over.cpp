#include "palladion/eval/over.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <vector>

#include "palladion/eval/range.h"

namespace palladion::eval {

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
// Answers kept, which things of one span share (what holds them both): so many that a scene of a few hundred goes through a span
// with them, and so few that they stay in a processor's cache.
constexpr std::size_t kAnswers = 1 << 15;

std::string said(const ir::Diagnostics& d) {
  std::string out;
  for (const ir::Diagnostic& i : d.items()) out += (out.empty() ? "" : "; ") + i.message;
  return out;
}

/// What the numbers of `m` make of a point of `of`, along an axis: the ends of it.
Interval along(const Over::Places& m, const Bounds& of, std::size_t axis) {
  double lo = m[12 + axis].lo, hi = m[12 + axis].hi;
  bool known = !m[12 + axis].may_be_nan && !m[12 + axis].empty();
  for (std::size_t k = 0; k < 3; ++k) {
    const Interval& x = m[4 * k + axis];
    known = known && !x.may_be_nan && !x.empty();
    if (x.lo == 0 && x.hi == 0) continue;  // however far it reaches there
    const auto [least, most] = std::minmax({x.lo * of.min[k], x.lo * of.max[k], x.hi * of.min[k], x.hi * of.max[k]});
    lo += least, hi += most;
  }
  return known && !std::isnan(lo) && !std::isnan(hi) ? Interval::of(lo, hi) : Interval::of(-kInf, kInf);
}

}  // namespace

double apart(const Over::Places& a, const Over::Places& b, const Bounds& of) {
  if (of.empty()) return 0;
  // One point under two matrices: their difference, which is a matrix too. Of the box' eight corners one is moved the most by any.
  double sum = 0;
  for (std::size_t axis = 0; axis < 3; ++axis) {
    Over::Places less = a;
    for (std::size_t k = 0; k < 4; ++k) {
      const Interval &x = a[4 * k + axis], &y = b[4 * k + axis];
      Interval& to = less[4 * k + axis];
      to = Interval::of(x.lo - y.hi, x.hi - y.lo);
      to.may_be_nan = x.may_be_nan || y.may_be_nan || x.empty() || y.empty();
    }
    const Interval d = along(less, of, axis);
    const double most = std::max(std::abs(d.lo), std::abs(d.hi));
    sum += most * most;
  }
  return std::isnan(sum) ? kInf : std::sqrt(sum);
}

Bounds held(const Over::Places& a, const Bounds& of) {
  Bounds out;
  if (of.empty()) return out;
  for (std::size_t axis = 0; axis < 3; ++axis) {
    const Interval v = along(a, of, axis);
    out.min[axis] = v.lo, out.max[axis] = v.hi;
  }
  return out;
}

struct Over::Impl {
  std::shared_ptr<const ir::Container> container;
  std::mutex m;
  bool tried = false;
  std::optional<RangeEvaluator> range;
  std::string why;

  RangeEvaluator* get() {
    if (!std::exchange(tried, true)) {
      ir::Diagnostics d;
      range = container ? RangeEvaluator::create(*container, d) : std::nullopt;
      if (!range) why = said(d);
    }
    return range ? &*range : nullptr;
  }
  std::optional<Places> places(const Seen& of, std::int64_t t0, std::int64_t t1, std::string* reason) {
    const RangeEvaluator* e = get();
    ir::Diagnostics d;
    std::optional<Places> out;
    if (e) out = e->placed(of.node, of.from, t0, t1 + 1, d);
    if (!out && reason) *reason = e ? said(d) : why;
    if (range) range->let_go(kAnswers);
    if (out && of.turned_alone) std::fill(out->begin() + 12, out->begin() + 15, Interval::of(0, 0));
    return out;
  }
};

Over::Over(std::shared_ptr<const ir::Container> container) : impl_(std::make_unique<Impl>()) { impl_->container = std::move(container); }
Over::~Over() = default;

std::optional<Over::Places> Over::places(const Seen& of, std::int64_t t0, std::int64_t t1, std::string* why) const {
  const std::lock_guard l(impl_->m);
  return impl_->places(of, t0, t1, why);
}

Goes Over::goes(const Seen& thing, const Bounds& of, std::int64_t t0, std::int64_t t1, std::uint32_t parts) const {
  const std::lock_guard l(impl_->m);
  Goes out;
  if (t1 < t0) std::swap(t0, t1);
  if (RangeEvaluator* e = impl_->get()) {
    ir::Diagnostics d;
    if (const auto shown = e->visible(thing.node, t0, t1 + 1, d)) out.present = shown->may, out.always = shown->always;
  }
  parts = std::uint32_t(std::clamp<std::int64_t>(parts, 1, std::max<std::int64_t>(t1 - t0, 1)));
  const auto first = impl_->places(thing, t0, t0, &out.why), last = first ? impl_->places(thing, t1, t1, &out.why) : std::nullopt;
  if (!last) return out;
  std::vector<Places> at;
  double extent = 0, astray = 0;
  Bounds box;
  for (std::uint32_t k = 0; k < parts; ++k) {
    const std::int64_t length = t1 - t0, a = t0 + length / parts * k + length % parts * k / parts, b = k + 1 == parts ? t1 : t0 + length / parts * (k + 1) + length % parts * (k + 1) / parts;
    const auto p = impl_->places(thing, a, b, &out.why);
    if (!p) return out;
    astray = std::max(astray, std::min(apart(*p, *first, of), apart(*p, *last, of)));
    const Bounds h = held(*p, of);
    for (std::size_t j = 0; j < 3 && !h.empty(); ++j) {
      box.min[j] = std::min(box.min[j], h.min[j]), box.max[j] = std::max(box.max[j], h.max[j]);
      extent = std::max({extent, std::abs(h.min[j]), std::abs(h.max[j])});
    }
    out.jumps = out.jumps || std::ranges::any_of(*p, &Interval::may_jump);
    at.push_back(*p);
  }
  // Of any two instants: of their parts. With many parts the figure is the sum of the two ways from the first one, at most twice too large.
  double most = 0;
  if (parts <= 32) {
    for (std::size_t i = 0; i < at.size(); ++i)
      for (std::size_t j = i; j < at.size(); ++j) most = std::max(most, apart(at[i], at[j], of));
  } else {
    std::array<double, 2> far{};
    for (const Places& p : at)
      if (const double d = apart(p, *first, of); d > far[0]) far = {d, far[0]};
      else far[1] = std::max(far[1], d);
    most = far[0] + far[1];
  }
  out.box = box;
  out.apart = most, out.astray = astray;
  out.ends = apart(*first, *last, of);
  if (!std::isfinite(most)) {
    out.why = "it may go anywhere, as far as the rules over intervals tell";
    return out;
  }
  out.why.clear();
  // A turn of a thing far away is rounded at its place's size.
  out.does = most <= 0x1p-40 * std::max(extent, 1.0) ? Does::Rests : astray > out.ends * (1 + 0x1p-20) ? Does::Returns : Does::Goes;
  return out;
}

}  // namespace palladion::eval
