#include "palladion/render/loop/estimates.h"

#include <algorithm>

namespace palladion::render::loop {

std::uint64_t Estimates::get(const Key& k) const {
  auto it = table_.find(k);
  return it == table_.end() ? tq_ : it->second;
}

void Estimates::learn(const Key& k, std::uint64_t ns) {
  ns = std::max<std::uint64_t>(ns, 1);
  auto [it, fresh] = table_.emplace(k, ns);
  if (fresh) return;
  std::uint64_t& e = it->second;
  // An overshoot past the factor replaces it (S6: an abrupt rise costs one submission's error); anything else moves it
  // a quarter of the way, so a fall, or one fast completion, decays it rather than resetting it below the work's cost.
  if (ns > e * factor_) e = ns;
  else e = (3 * e + ns) / 4;
}

void Estimates::complete(const std::vector<Key>& units, std::uint64_t submitNs, std::uint64_t doneNs) {
  const std::uint64_t from = std::max(submitNs, lastDone_);
  lastDone_ = std::max(lastDone_, doneNs);
  if (units.empty() || doneNs <= from) return;
  const std::uint64_t busy = doneNs - from;
  std::uint64_t total = 0;
  std::vector<std::uint64_t> share;
  for (const Key& k : units) {
    share.push_back(get(k));
    total += share.back();
  }
  for (std::size_t i = 0; i < units.size(); ++i)
    learn(units[i], total ? busy * share[i] / total : busy / units.size());
}

}  // namespace palladion::render::loop
