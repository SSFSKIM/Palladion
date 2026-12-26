#include "film_looks.h"

#include <cstring>
#include <utility>

#include "mixed.h"
#include "palladion/render/loop/pipelines_ahead.h"

namespace palladion::daemon::jobs::detail {

namespace source = palladion::render::source;

FilmLooks film_looks(std::span<const ChunkSupply::Stretch> film, std::int64_t closest,
                     const std::function<source::Shot(std::uint32_t)>& shot_of) {
  FilmLooks out;
  for (const ChunkSupply::Stretch& s : film) {
    if (!s.mixed.empty()) {
      // Shots of its own, for the pictures it shows of theirs.
      const std::size_t before = out.shots.size();
      std::vector<std::uint32_t> its;
      const auto shot = [&](std::uint32_t package) {
        for (std::size_t i = 0; i < its.size(); ++i)
          if (its[i] == package) return std::uint32_t(before + i);
        its.push_back(package);
        out.shots.push_back(shot_of(package));
        return std::uint32_t(out.shots.size() - 1);
      };
      source::Passage passage{std::uint32_t(before), {mix_of(s.mixed[s.mixed.size() / 2], shot)}};
      out.passages.push_back(std::move(passage));
      continue;
    }
    source::Shot& shot = out.shots.emplace_back(shot_of(s.package));
    shot.frames = render::loop::places_to_look(s.count, closest);
    for (std::size_t k = 0; k < shot.frames.size(); ++k) {
      shot.frames[k] += s.first;
      std::memcpy(shot.keys.emplace_back().bytes.data(), &k, sizeof k);
    }
  }
  return out;
}

ir::Hash looked_at(const ChunkSupply::Stretch& s, const ir::Hash& maker, const std::function<ir::Hash(std::uint32_t)>& package) {
  std::vector<std::uint8_t> b(maker.bytes.begin(), maker.bytes.end());
  const auto add = [&](std::uint32_t of, std::int64_t first, std::int64_t count) {
    const ir::Hash h = package(of);
    b.insert(b.end(), h.bytes.begin(), h.bytes.end());
    for (const std::int64_t x : {first, count})
      for (int shift = 0; shift < 64; shift += 8) b.push_back(std::uint8_t(std::uint64_t(x) >> shift));
  };
  if (s.mixed.empty()) add(s.package, s.first, s.count);
  else {  // the pictures that are mixed: by how much, or over which colour, changes nothing of what draws them
    const W::MixedFrame& m = s.mixed[s.mixed.size() / 2];
    if (m.weight_num() < m.weight_den()) add(m.package(), m.frame(), -1);
    if (m.over() == W::Over::Picture) add(m.over_package(), m.over_frame(), -2);
  }
  return ir::blake3(b);
}

}  // namespace palladion::daemon::jobs::detail
