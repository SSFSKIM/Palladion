#include "bricks.h"

#include <algorithm>
#include <cstddef>

namespace palladion::sim::gas {

Key key_of(std::uint32_t level, const Place& at) {
  const auto part = [](std::int32_t x) { return Key(std::clamp(x, 1 - kFarthest, kFarthest - 2) + kFarthest); };
  return Key(level) << 60 | part(at[2]) << 40 | part(at[1]) << 20 | part(at[0]);
}
std::uint32_t level_of(Key k) { return std::uint32_t(k >> 60); }
Place place_of(Key k) {
  constexpr Key mask = (1 << 20) - 1;
  return {std::int32_t(k & mask) - kFarthest, std::int32_t(k >> 20 & mask) - kFarthest, std::int32_t(k >> 40 & mask) - kFarthest};
}

namespace {

void once(std::vector<Key>& v) {
  std::ranges::sort(v);
  v.erase(std::ranges::unique(v).begin(), v.end());
}
// Those and what lies beside them on every side.
std::vector<Key> wider(std::vector<Key> v) {
  for (const int shift : {0, 20, 40}) {
    const Key one = Key(1) << shift;
    std::vector<Key> two(2 * v.size()), all(3 * v.size());
    // Both shifted lists are in order, as the keys' order is that of numbers.
    std::vector<Key> less(v.size()), more(v.size());
    for (std::size_t i = 0; i < v.size(); ++i) less[i] = v[i] - one, more[i] = v[i] + one;
    two.resize(std::size_t(std::ranges::set_union(less, more, two.begin()).out - two.begin()));
    all.resize(std::size_t(std::ranges::set_union(v, two, all.begin()).out - all.begin()));
    v = std::move(all);
  }
  return v;
}

}  // namespace

std::vector<Key> bricks_of(std::span<const Key> keys, std::span<const Most> most, std::vector<Place> sources, const Rules& rules) {
  const std::uint32_t coarsest = rules.top == 0 ? 0 : rules.top - 1;
  std::vector<std::size_t> first(rules.top + 2, keys.size());  // where each level begins
  for (std::uint32_t l = 0; l <= rules.top; ++l) first[l] = std::size_t(std::ranges::lower_bound(keys, Key(l) << 60) - keys.begin());
  const auto full = [&](std::size_t i) { return !(most[i][0] <= rules.some); };  // a number that is none counts as full
  std::vector<Key> out, core;
  for (const Place& p : sources) core.push_back(key_of(0, p));
  for (std::uint32_t l = 0; l <= rules.top; ++l) {
    for (std::size_t i = first[l]; i < first[l + 1]; ++i)
      if (full(i) && (l == coarsest || *std::max_element(most[i].begin() + 1, most[i].end()) > rules.rough)) core.push_back(keys[i]);
    if (l < coarsest)
      for (std::size_t i = first[l + 1]; i < first[l + 2]; ++i)
        if (full(i))
          for (int c = 0; c < 8; ++c)
            if (most[i][std::size_t(1 + c)] > 5 * rules.rough) {
              const Place p = place_of(keys[i]);
              core.push_back(key_of(l, {2 * p[0] + (c & 1), 2 * p[1] + (c >> 1 & 1), 2 * p[2] + (c >> 2 & 1)}));
            }
    once(core);
    std::vector<Key> all = wider(std::move(core));
    if (rules.ground) std::erase_if(all, [](Key k) { return place_of(k)[2] < 0; });
    out.insert(out.end(), all.begin(), all.end());
    core.clear();
    for (const Key k : all) {
      const Place p = place_of(k);
      core.push_back(key_of(l + 1, {p[0] >> 1, p[1] >> 1, p[2] >> 1}));
    }
  }
  return out;
}

Beside beside_of(std::span<const Key> keys) {
  Beside out;
  out.beside.resize(keys.size()), out.up.resize(keys.size(), kNone);
  // The keys go up, so what lies at one place beside them does too: a hand for each place walks along once.
  for (std::size_t j = 0; j < 27; ++j) {
    const Key way = (Key(j / 9) << 40) + (Key(j / 3 % 3) << 20) + Key(j % 3), back = (Key(1) << 40) + (Key(1) << 20) + 1;
    std::size_t hand = 0;
    for (std::size_t i = 0; i < keys.size(); ++i) {
      const Key k = keys[i] + way - back;
      while (hand < keys.size() && keys[hand] < k) ++hand;
      out.beside[i][j] = hand < keys.size() && keys[hand] == k ? std::uint32_t(hand) : kNone;
    }
  }
  for (std::size_t i = 0; i < keys.size(); ++i) {
    const Place p = place_of(keys[i]);
    const Key k = key_of(level_of(keys[i]) + 1, {p[0] >> 1, p[1] >> 1, p[2] >> 1});
    // A brick's row of parents is walked again and again, so it is looked for.
    if (const auto at = std::ranges::lower_bound(keys, k); at != keys.end() && *at == k) out.up[i] = std::uint32_t(at - keys.begin());
  }
  return out;
}

}  // namespace palladion::sim::gas
