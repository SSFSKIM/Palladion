#include "palladion/render/source/sums.h"

#include <stdexcept>

namespace palladion::render::source {

SumsSource::SumsSource(const std::function<std::shared_ptr<loop::JobSource>(std::uint32_t)>& of, const std::vector<std::uint32_t>& ends, std::uint32_t frames)
    : frames_(frames) {
  if (ends.empty()) throw std::invalid_argument("a sum of no parts");
  for (const std::uint32_t n : ends) of_.push_back(of(n));
}
std::shared_ptr<const loop::Described> SumsSource::describe(std::uint32_t stream, std::uint32_t pos) {
  return of_[pos % of_.size()]->describe(stream, pos / std::uint32_t(of_.size()));
}
std::uint32_t SumsSource::frames(std::uint32_t stream, std::uint32_t pos) const {
  return pos % of_.size() + 1 == of_.size() ? of_.back()->frames(stream, pos / std::uint32_t(of_.size())) : 0;
}

}  // namespace palladion::render::source
