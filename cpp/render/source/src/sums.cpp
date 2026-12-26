#include "palladion/render/source/sums.h"

#include <algorithm>
#include <stdexcept>

namespace palladion::render::source {

using U = std::uint32_t;

SumsSource::SumsSource(With with) : with_(std::move(with)), first_{0} {
  if (with_.ends.empty()) throw std::invalid_argument("a sum of no parts");
  if (std::uint64_t(with_.has.size()) * with_.ends.size() > UINT32_MAX) throw std::length_error("sums: more parts than a job has positions");
  for (const bool has : with_.has) first_.push_back(first_.back() + (has ? U(with_.ends.size()) : 1));
  const auto whole = of(U(with_.ends.size()) - 1);
  for (U frame = 0; frame < with_.has.size(); ++frame) frames_.push_back(whole->frames(0, frame));
}
std::shared_ptr<loop::JobSource> SumsSource::of(U part) {
  constexpr std::size_t kKept = 4;  // the parts on their way, and the one after them
  std::shared_ptr<loop::JobSource> gone;  // let go outside the lock
  std::lock_guard l(m_);
  if (const auto it = std::ranges::find(kept_, part, [](const auto& k) { return k.first; }); it != kept_.end()) {
    std::rotate(it, it + 1, kept_.end());
    return kept_.back().second;
  }
  if (kept_.size() == kKept) gone = std::move(kept_.front().second), kept_.erase(kept_.begin());
  return kept_.emplace_back(part, with_.of(with_.ends[part])).second;
}
SumsSource::At SumsSource::at(U pos) const {
  const U frame = U(std::ranges::upper_bound(first_, pos) - first_.begin()) - 1, parts = first_.at(frame + 1) - first_[frame], part = pos - first_[frame];
  return {frame, parts == 1 ? U(with_.ends.size()) - 1 : part, part + 1 == parts};
}
U SumsSource::begun(U stream, U frame) {
  if (!with_.standing) return 0;
  {
    std::lock_guard l(m_);
    if (const auto found = begun_.find(frame); found != begun_.end()) return found->second;
  }
  const auto whole = of(U(with_.ends.size()) - 1)->describe(stream, frame);
  const U sums = whole && whole->refusal.empty() ? with_.standing(*whole) : 0;
  const U over = U(std::ranges::upper_bound(with_.ends, sums) - with_.ends.begin());
  std::lock_guard l(m_);
  return begun_.try_emplace(frame, over ? over - 1 : 0).first->second;
}
std::shared_ptr<const loop::Described> SumsSource::describe(U stream, U pos) {
  const At a = at(pos);
  return of(a.last ? a.part : std::max(a.part, begun(stream, a.frame)))->describe(stream, a.frame);
}
U SumsSource::frames(U, U pos) const {
  const At a = at(pos);
  return a.last ? frames_.at(a.frame) : 0;
}

}  // namespace palladion::render::source
