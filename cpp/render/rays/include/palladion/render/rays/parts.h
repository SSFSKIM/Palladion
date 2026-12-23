// The passes of shadows and of the sky in parts, where a device holds one dispatch to some milliseconds: a Mac draws the
// screen between them. Such a pass has an estimate there (graph::Cost) and is cut by it, into rows of tiles of 8 x 8 pixels
// or into groups of its list, and each part is a dispatch of its own that is told where it begins. The bytes are the same
// however it is cut. Elsewhere a pass stays whole, and one over a list is as large as the list says.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

#include "palladion/graph/exec.h"

namespace palladion::render::rays::parts {

enum class Over : std::uint8_t { Whole, Rows, List };

/// What things take on a Mac, in picoseconds: provisional, and more than was measured (an M2 Pro).
inline constexpr std::uint64_t kRay = 10'000, kPixel = 2'400, kFiltered = 8'000, kTile = 60'000;

constexpr bool held(gpu::DeviceClass c) { return c == gpu::DeviceClass::AppleTile; }

/// Gives a compute pass its estimate and its axis where the device holds it, from what `count` says under its name.
inline void tell(graph::PassTemplate& p, gpu::DeviceClass c, Over over) {
  if (!held(c)) return;
  p.cost = graph::Cost{graph::Cost::Fs::fs(20'000'000'000), {}, {{p.name + " ps", graph::Cost::Fs::fs(1'000)}}};
  if (over != Over::Whole) p.cut = graph::CutAxis{p.name + " parts", over == Over::List ? 64u : 1u, std::nullopt};
}
/// `many` rows, or groups that the list may come to, of `each_ps` at most; or 1 of a pass that is not cut.
inline void count(graph::Sizes& s, const std::string& pass, std::uint64_t many, std::uint64_t each_ps) {
  if (std::ranges::find(s.counts, pass + " ps", &graph::Count::name) != s.counts.end()) return;  // two passes, one name
  s.counts.push_back({pass + " parts", many, 1});
  s.counts.push_back({pass + " ps", many * each_ps, each_ps});
}

/// What a kernel is told of its part: where it begins, and 1 where it has as many groups as it was given and not as many as
/// its list has.
inline std::array<std::uint32_t, 2> part(const graph::RecordContext& c, Over over) {
  return {std::uint32_t(c.chunk.begin), over == Over::List && c.tmpl.cut ? 1u : 0u};
}
/// Dispatches it. `across`: a row's groups. `sizes`: the use whose slot holds a list's own arguments, at `at`.
inline void dispatch(const graph::RecordContext& c, gpu::PassEncoder& e, gpu::Pipeline* pipeline, const void* push, std::size_t bytes, Over over,
                     std::uint32_t across, std::uint32_t down, std::uint32_t sizes = 0, std::uint64_t at = 0) {
  const auto many = std::uint32_t(c.chunk.end - c.chunk.begin);
  if (over == Over::List && !c.tmpl.cut) e.dispatchIndirect(pipeline, push, bytes, sizes, at);
  else if (over == Over::List) e.dispatch(pipeline, push, bytes, many);
  else e.dispatch(pipeline, push, bytes, across, c.tmpl.cut ? many : down);
}

}  // namespace palladion::render::rays::parts
