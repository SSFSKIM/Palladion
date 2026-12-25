#include "palladion/render/source/sums.h"

#include <algorithm>
#include <stdexcept>

namespace palladion::render::source {

using U = std::uint32_t;

SumsSource::SumsSource(const std::function<std::shared_ptr<loop::JobSource>(U)>& of, std::vector<U> ends, U frames, std::function<U(const loop::Described&)> standing)
    : ends_(std::move(ends)), frames_(frames), standing_(std::move(standing)) {
  if (ends_.empty()) throw std::invalid_argument("a sum of no parts");
  for (const U sums : ends_) of_.push_back(of(sums));
}
U SumsSource::begun(U stream, U frame) {
  if (!standing_) return 0;
  {
    std::lock_guard l(m_);
    if (const auto at = begun_.find(frame); at != begun_.end()) return at->second;
  }
  const auto whole = of_.back()->describe(stream, frame);
  const U sums = whole && whole->refusal.empty() ? standing_(*whole) : 0;
  const U over = U(std::ranges::upper_bound(ends_, sums) - ends_.begin());
  std::lock_guard l(m_);
  return begun_.try_emplace(frame, over ? over - 1 : 0).first->second;
}
std::shared_ptr<const loop::Described> SumsSource::describe(U stream, U pos) {
  const U n = U(ends_.size()), frame = pos / n, part = pos % n;
  return of_[std::max(part, part + 1 < n ? begun(stream, frame) : 0)]->describe(stream, frame);
}
U SumsSource::frames(U stream, U pos) const {
  const U n = U(ends_.size());
  return pos % n + 1 == n ? of_.back()->frames(stream, pos / n) : 0;
}

}  // namespace palladion::render::source
