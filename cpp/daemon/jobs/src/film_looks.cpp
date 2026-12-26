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

}  // namespace palladion::daemon::jobs::detail
