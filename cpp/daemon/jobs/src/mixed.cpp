#include "mixed.h"

#include <algorithm>
#include <numeric>
#include <string_view>
#include <vector>

#include "palladion/render/source/film.h"

namespace palladion::daemon::jobs::detail {

void check_mixed(const std::string& what, std::span<const W::MixedFrame> given, std::uint32_t packages,
                 std::span<const std::int64_t> frames) {
  for (std::size_t i = 0; i < given.size(); ++i) {
    const W::MixedFrame& m = given[i];
    const auto wrong = [&](const std::string& why) { throw JobError(what + ": frame " + std::to_string(i) + " of the mixed ones: " + why); };
    if (m.over() != W::Over::Picture && m.over() != W::Over::Color) wrong("it is over neither a picture nor a colour");
    if (m.weight_den() <= 0 || m.weight_num() <= 0 || m.weight_num() > m.weight_den())
      wrong("its weight, " + std::to_string(m.weight_num()) + "/" + std::to_string(m.weight_den()) + ", is not above 0 and at most 1");
    if (m.over() == W::Over::Color && m.color() > 0xFFFFFF) wrong("its colour is not 0xRRGGBB");
    const auto picture = [&](std::uint32_t package, std::int64_t frame) {
      if (package >= packages) wrong("the request names " + std::to_string(packages) + " packages, and it is of number " + std::to_string(package));
      if (frame < 0 || (package < frames.size() && frame >= frames[package]))
        wrong("its package has no frame " + std::to_string(frame));
    };
    picture(m.package(), m.frame());
    if (m.over() == W::Over::Picture) picture(m.over_package(), m.over_frame());
  }
}

std::pair<std::int64_t, std::int64_t> frames_shown(std::uint32_t package, std::span<const W::MixedFrame> mixed) {
  std::pair<std::int64_t, std::int64_t> out;
  const auto shows = [&](std::uint32_t of, std::int64_t frame) {
    if (of != package) return;
    out = out.second ? std::pair(std::min(out.first, frame), std::max(out.second, frame + 1)) : std::pair(frame, frame + 1);
  };
  for (const W::MixedFrame& m : mixed) {
    shows(m.package(), m.frame());
    if (m.over() == W::Over::Picture) shows(m.over_package(), m.over_frame());
  }
  return out;
}

ir::Hash mixed_key(const W::MixedFrame& m, const ir::Hash& first, const ir::Hash& second) {
  constexpr std::string_view kFormula = "mix/1";  // another formula has another
  std::vector<std::uint8_t> b(kFormula.begin(), kFormula.end());
  b.push_back(0);
  const auto number = [&](std::uint64_t v) {
    for (int i = 0; i < 8; ++i) b.push_back(std::uint8_t(v >> (8 * i)));
  };
  b.insert(b.end(), first.bytes.begin(), first.bytes.end());
  b.push_back(std::uint8_t(m.over()));
  if (m.over() == W::Over::Color) number(m.color());
  else b.insert(b.end(), second.bytes.begin(), second.bytes.end());
  const std::int64_t common = std::gcd(m.weight_num(), m.weight_den());
  number(std::uint64_t(m.weight_num() / common));
  number(std::uint64_t(m.weight_den() / common));
  return ir::blake3(b);
}

render::source::Mix mix_of(const W::MixedFrame& m, const std::function<std::uint32_t(std::uint32_t)>& shot) {
  const auto channel = [&](int shift) { return float(m.color() >> shift & 0xFF) / 255; };
  const std::int64_t common = std::gcd(m.weight_num(), m.weight_den());
  const std::int64_t of = m.weight_den() / common;
  if (of > UINT32_MAX) throw JobError("a mixed frame's weight is out of " + std::to_string(of));
  render::source::Mix out;
  if (m.weight_num() < m.weight_den()) out.first = {shot(m.package()), m.frame()};  // else nothing of it shows
  if (m.over() == W::Over::Picture) out.second = {shot(m.over_package()), m.over_frame()};
  else out.colour = {channel(16), channel(8), channel(0)};
  out.weight = std::uint32_t(m.weight_num() / common), out.of = std::uint32_t(of);
  return out;
}

}  // namespace palladion::daemon::jobs::detail
