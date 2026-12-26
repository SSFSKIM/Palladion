#include "palladion/shaderc/passes.h"

#include <algorithm>
#include <bit>
#include <string>
#include <utility>

namespace palladion::shaderc {

std::unique_ptr<PassRule> PassRule::open(std::span<const std::uint32_t> module, std::uint32_t numbers, Given given, Fault& why) {
  auto m = parse(module, why);
  if (!m) return nullptr;
  std::unique_ptr<PassRule> r(new PassRule(std::move(*m)));
  r->numbers_ = numbers;
  r->given_ = std::move(given);
  r->given_.handles_from = kPassesWords + numbers + (numbers & 1);
  r->given_.handles_to = r->given_.handles_from + 2;
  r->runner_ = std::make_unique<Runner>(r->module_, r->given_);
  return r;
}

std::optional<PassExtents> PassRule::run(std::span<const std::uint32_t> numbers, std::uint32_t width, std::uint32_t height, float step, Fault& why, std::uint64_t* left) {
  std::vector<std::uint32_t> push(given_.handles_to);
  push[kPassesWidth] = width, push[kPassesHeight] = height, push[kPassesStep] = std::bit_cast<std::uint32_t>(step);
  std::copy_n(numbers.begin(), std::min<std::size_t>(numbers.size(), numbers_), push.begin() + kPassesWords);
  const std::string at = " at " + std::to_string(width) + " x " + std::to_string(height);
  const auto one = [&](std::uint32_t pass) -> std::optional<std::array<std::uint32_t, 4>> {
    push[kPassesIndex] = pass;
    std::uint64_t own = 1'000'000;
    const Outcome o = runner_->within(left ? *left : own, push, {0, 0, 0}, {});
    if (o.fault) return why = *o.fault, why.what += at, std::nullopt;
    if (!o.stored) return why = {{}, "says nothing of its passes" + at}, std::nullopt;
    return o.bits;
  };
  const auto first = one(0);
  if (!first) return std::nullopt;
  PassExtents out;
  out.sized = (*first)[3];
  const std::int32_t count = std::int32_t((*first)[0]);
  const std::uint32_t most = out.sized ? kMostSizedPasses : kMostPasses;
  if (count < 1 || std::uint32_t(count) > most) {
    why = {{}, "asks for " + std::to_string(count) + " passes" + at + "; it has 1 to " + std::to_string(most) + (out.sized ? ", as they have sizes of their own" : "")};
    return std::nullopt;
  }
  out.each.assign(std::size_t(count), {width, height});
  for (std::uint32_t k = 0; out.sized && k + 1 < std::uint32_t(count); ++k) {
    const auto s = k ? one(k) : first;
    if (!s) return std::nullopt;
    const std::int32_t w = std::int32_t((*s)[1]), h = std::int32_t((*s)[2]);
    if (w < 1 || h < 1 || w > std::int32_t(kLargestExtent) || h > std::int32_t(kLargestExtent)) {
      why = {{}, "gives its pass " + std::to_string(k) + " a size of " + std::to_string(w) + " x " + std::to_string(h) + at + "; a side has 1 to " + std::to_string(kLargestExtent)};
      return std::nullopt;
    }
    out.each[k] = {std::uint32_t(w), std::uint32_t(h)};
  }
  return out;
}

}  // namespace palladion::shaderc
