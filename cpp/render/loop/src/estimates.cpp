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
  if (ns > e * factor_ || ns * factor_ < e) e = ns;  // an abrupt change: replaced, not averaged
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
