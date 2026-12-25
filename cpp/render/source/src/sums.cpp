#include "palladion/render/source/sums.h"

#include <algorithm>
#include <stdexcept>

namespace palladion::render::source {

using U = std::uint32_t;

SumsSource::SumsSource(With with) : with_(std::move(with)), first_{0} {
  if (with_.ends.empty()) throw std::invalid_argument("a sum of no parts");
  for (const U sums : with_.ends) of_.push_back(with_.of(sums));
  for (const bool has : with_.has) first_.push_back(first_.back() + (has ? U(of_.size()) : 1));
}
SumsSource::At SumsSource::at(U pos) const {
  const U frame = U(std::ranges::upper_bound(first_, pos) - first_.begin()) - 1, parts = first_.at(frame + 1) - first_[frame], part = pos - first_[frame];
  return {frame, parts == 1 ? U(of_.size()) - 1 : part, part + 1 == parts};
}
U SumsSource::begun(U stream, U frame) {
  if (!with_.standing) return 0;
  {
    std::lock_guard l(m_);
    if (const auto found = begun_.find(frame); found != begun_.end()) return found->second;
  }
  const auto whole = of_.back()->describe(stream, frame);
  const U sums = whole && whole->refusal.empty() ? with_.standing(*whole) : 0;
  const U over = U(std::ranges::upper_bound(with_.ends, sums) - with_.ends.begin());
  std::lock_guard l(m_);
  return begun_.try_emplace(frame, over ? over - 1 : 0).first->second;
}
std::shared_ptr<const loop::Described> SumsSource::describe(U stream, U pos) {
  const At a = at(pos);
  return of_[a.last ? a.part : std::max(a.part, begun(stream, a.frame))]->describe(stream, a.frame);
}
U SumsSource::frames(U stream, U pos) const {
  const At a = at(pos);
  return a.last ? of_.back()->frames(stream, a.frame) : 0;
}

}  // namespace palladion::render::source
