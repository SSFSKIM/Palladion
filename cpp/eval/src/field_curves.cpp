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
  auto workers = std::min<std::size_t>({12, std::max(1u, std::thread::hardware_concurrency()), 1 + c.size / 65536});
  std::barrier ready{std::ptrdiff_t(workers)};
  const auto stripe = [&](std::size_t id) {
    ready.arrive_and_wait();  // only now is the number of threads we could start known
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
  pool.reserve(workers - 1);
  try {
    for (std::size_t i = 1; i < workers; ++i) pool.emplace_back(stripe, i);
  } catch (...) {
    // No participant may be left waiting for a thread that never started. Repartition the work.
    while (workers > pool.size() + 1) ready.arrive_and_drop(), --workers;
  }
  stripe(0);
}

}  // namespace

std::shared_ptr<const GridField::Curve> GridField::curve(U column, U k, Use use) const {
  constexpr std::size_t budget = 128u << 20;
  const std::size_t size = std::size_t(rows_.rows()) * width(column), bytes = (size << axes()) * sizeof(double);
  const std::array key{column, rows_.sampled(column) ? k : 0};
  // A line or box often asks the same few moments thousands of times. Neither a hit nor a repeated
  // miss needs the field lock. Weak references do not pin old films, or give a new one an old pointer.
  struct Probe {
    std::weak_ptr<Kept> owner;
    std::array<U, 2> key{};
    std::weak_ptr<const Curve> last;
    std::uint64_t change = 0;
    std::size_t cells = 0;
  };
  thread_local std::array<Probe, 16> recent;
  auto& probe = recent[(column * 5 + key[1]) % recent.size()];
  if (probe.key != key || probe.owner.owner_before(kept_) || kept_.owner_before(probe.owner))
    probe = Probe{kept_, key, {}};
  if (auto hit = probe.last.lock()) return hit;
  if (use == Use::Cell) {
    // In three dimensions one cell saves far more slope work than on a line. Promote only after
    // sustained reading, and only a moment small enough for two pairs in the cache.
    constexpr std::size_t cells_per_place[]{1, 2, 16, 128};
    const bool promote = bytes <= budget / 4 && ++probe.cells >= 16 + size / cells_per_place[axes()];
    const auto epoch = kept_->change.load(std::memory_order_acquire);
    if (!promote && probe.change == epoch) return {};
    probe.change = epoch;
    if (!promote) {
      std::lock_guard hold(kept_->lock);
      for (const auto& p : kept_->curves)
        if (p->key == key && p->ready) {
          probe.last = p->ready;
          return p->ready;
        }
      return {};
    }
  }
  probe.cells = 0;
  std::shared_ptr<Kept::Pending> pending;
  auto& all = kept_->curves;
  {
    std::lock_guard hold(kept_->lock);
    for (auto it = all.begin(); it != all.end(); ++it)
      if ((*it)->key == key) {
        pending = *it;
        all.splice(all.begin(), all, it);
        break;
      }
    if (!pending) {
      pending = std::make_shared<Kept::Pending>();
      pending->key = key;
      all.push_front(pending);
    }
  }
  std::call_once(pending->once, [&] {
    auto out = std::make_shared<Curve>();
    out->size = size;
    {
      std::lock_guard hold(kept_->lock);
      int count = 0;
      for (const auto& p : all)
        if (p->key[0] == column && p->ready) ++count;
      // Make room for this moment. Recycle storage only once its old Curve is gone: even a
      // concurrent weak lookup either keeps the storage alive or cannot reach it any more.
      for (auto it = all.end(); bytes <= budget && it != all.begin() && (count >= 4 || kept_->bytes + bytes > budget);) {
        const auto& old = *--it;
        if (!old->ready || (count >= 4 && old->key[0] != column)) continue;
        if (old->key[0] == column) --count;
        kept_->bytes -= (old->ready->size << axes()) * sizeof(double);
        auto storage = old->ready->size == size ? old->ready->data : nullptr;
        it = all.erase(it);
        if (storage.use_count() == 1) out->data = std::move(storage);
      }
    }
    if (!out->data) out->data = std::make_shared_for_overwrite<double[]>(size << axes());
    prepare(*out, rows_.sample(column, key[1]), axes_, width(column));
    std::lock_guard hold(kept_->lock);
    // Another column may have filled the cache during this build. Such a moment belongs to its
    // callers alone, as does one larger than the budget; pending requests still share it.
    if (kept_->bytes + bytes > budget) all.remove(pending);
    else kept_->bytes += bytes;
    pending->ready = std::move(out);
    kept_->change.fetch_add(1, std::memory_order_release);
  });
  probe.last = pending->ready;
  return pending->ready;
}

}  // namespace palladion::eval
