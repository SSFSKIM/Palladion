// One moment of a column. Even a stencil down a column runs over whole lines of adjacent samples.
#include "palladion/eval/fields.h"

#include <algorithm>
#include <barrier>
#include <thread>

namespace palladion::eval {
namespace {

using U = std::uint32_t;
using Axis = GridField::Axis;

enum class Write { First, Mean, Add };

#if defined(__x86_64__) && defined(__clang__) && !defined(__APPLE__)
__attribute__((target_clones("avx512f", "avx2", "default")))
#endif
void line(double* __restrict out, const double* v, std::size_t stride, std::size_t count, Write how) {
  const double* b = v - stride;
  const double* a = b - stride;
  const double* d = v + stride;
  const double* e = d + stride;
  for (std::size_t i = 0; i < count; ++i) {
    const double m = sample_slope(a[i], b[i], v[i], d[i], e[i]);
    out[i] = how == Write::First ? m : how == Write::Mean ? (out[i] + m) * .5 : out[i] + m;
  }
}

/// One stripe of one plane. At either end the four neighbours need not be consecutive.
void along(const Axis& x, std::size_t stride, const double* v, double* out, std::size_t first, std::size_t last, Write how) {
  for (std::size_t i = first; i < last;) {
    const std::size_t k = i / stride % x.count, offset = i % stride;
    if (k >= 2 && k + 2 < x.count) {
      const auto n = std::min(last - i, (x.count - 2 - k) * stride - offset);
      line(out + i, v + i, stride, n, how);
      i += n;
      continue;
    }
    const auto side = [&](int by) -> const double* {
      const double to = double(k) + by;
      if (x.past == schema::Spread::Pad && (to < 0 || to >= x.count)) return nullptr;
      return v + (i - k * stride + x.within(to) * stride);
    };
    const double *a = side(-2), *b = side(-1), *d = side(1), *e = side(2);
    const auto n = std::min(last - i, stride - offset);
    for (std::size_t j = 0; j < n; ++j) {
      const double m = sample_slope(a ? a[j] : NAN, b ? b[j] : NAN, v[i + j], d ? d[j] : NAN, e ? e[j] : NAN);
      double& y = out[i + j];
      y = how == Write::First ? m : how == Write::Mean ? (y + m) * .5 : y + m;
    }
    i += n;
  }
}

void prepare(GridField::Curve& c, RowTable::Numbers v, std::span<const Axis> axes, U width) {
  const U dimensions = U(axes.size());
  const auto plane = [&](U mask) { return c.data.get() + c.size * mask; };
  const std::size_t step[]{width, std::size_t(width) * axes[0].count, dimensions < 3 ? 0 : std::size_t(width) * axes[0].count * axes[1].count};
  const auto scratch = dimensions == 3 ? std::make_unique_for_overwrite<double[]>(c.size) : nullptr;
  const auto workers = std::min<std::size_t>({12, std::max(1u, std::thread::hardware_concurrency()), 1 + c.size / 65536});
  std::barrier ready{std::ptrdiff_t(workers)};
  const auto stripe = [&](std::size_t id) {
    const std::size_t first = c.size * id / workers, last = c.size * (id + 1) / workers;
    const auto join = [&] { if (workers > 1) ready.arrive_and_wait(); };
    const auto slope = [&](U axis, const double* from, double* to, Write how = Write::First) {
      along(axes[axis], step[axis], from, to, first, last, how);
    };
    for (std::size_t i = first; i < last; ++i) plane(0)[i] = v[i];
    join();
    for (U a = 0; a < dimensions; ++a) slope(a, plane(0), plane(1u << a));
    if (dimensions == 1) return;
    join();
    if (dimensions == 2) {
      slope(1, plane(1), plane(3));
      slope(0, plane(2), plane(3), Write::Mean);
      return;
    }
    // The limiter is nonlinear. Sum the six permutations in common.fbs order, not the three
    // derivatives of the averaged pairs. Reuse one temporary plane for each reversed pair.
    for (U a = 0; a < 3; ++a)
      for (U b = 0; b < 3; ++b) {
        if (a == b) continue;
        double* pair = plane((1u << a) | (1u << b));
        double* ordered = a < b ? pair : scratch.get();
        slope(b, plane(1u << a), ordered);
        join();
        slope(3 - a - b, ordered, plane(7), a == 0 && b == 1 ? Write::First : Write::Add);
        if (b < a)
          for (std::size_t i = first; i < last; ++i) pair[i] = (pair[i] + ordered[i]) * .5;
        join();
      }
    for (std::size_t i = first; i < last; ++i) plane(7)[i] /= 6;
  };
  std::vector<std::jthread> pool;
  for (std::size_t i = 1; i < workers; ++i) pool.emplace_back(stripe, i);
  stripe(0);
}

}  // namespace

std::shared_ptr<const GridField::Curve> GridField::curve(U column, U k) const {
  const std::array key{column, rows_.sampled(column) ? k : 0};
  std::lock_guard hold(kept_->lock);
  auto& all = kept_->curves;
  auto oldest = all.end();
  int count = 0;
  for (auto it = all.begin(); it != all.end(); ++it) {
    if (it->first == key) {
      all.splice(all.begin(), all, it);
      return it->second;
    }
    if (it->first[0] == column) ++count, oldest = it;
  }
  // Current pair and next pair per column, so a still one is never displaced. Recycle the allocation
  // when nobody else is reading it: fresh pages can cost as much as the derivatives themselves.
  std::shared_ptr<Curve> out;
  if (count >= 4) {
    if (oldest->second.use_count() == 1) out = std::move(oldest->second);
    all.erase(oldest);
  }
  if (!out) {
    out = std::make_shared<Curve>();
    out->size = std::size_t(rows_.rows()) * width(column);
    out->data = std::make_unique_for_overwrite<double[]>(out->size << axes());
  }
  prepare(*out, rows_.sample(column, key[1]), axes_, width(column));
  all.emplace_front(key, out);
  return out;
}

}  // namespace palladion::eval
