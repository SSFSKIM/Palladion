#include "film_looks.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <map>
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

std::vector<std::uint32_t> heaviest(std::span<const std::optional<render::loop::Engine::Weight>> weights, std::size_t most) {
  std::map<std::array<std::uint8_t, 32>, std::uint32_t> of;  // each kind's
  for (std::uint32_t pos = 0; pos < weights.size(); ++pos) {
    if (!weights[pos]) continue;
    const auto [at, fresh] = of.emplace(weights[pos]->kinds.bytes, pos);
    if (!fresh && weights[at->second]->bytes < weights[pos]->bytes) at->second = pos;
  }
  std::vector<std::uint32_t> out;
  for (const auto& [_, pos] : of) out.push_back(pos);
  std::ranges::sort(out, [&](std::uint32_t a, std::uint32_t b) {
    return weights[a]->bytes != weights[b]->bytes ? weights[a]->bytes > weights[b]->bytes : a < b;
  });
  out.resize(std::min(out.size(), most));
  std::ranges::sort(out);
  return out;
}

Chosen only(const FilmLooks& of, std::span<const std::uint32_t> positions, const std::function<std::string(std::uint32_t)>& called) {
  Chosen out;
  std::uint32_t pos = 0;
  const auto taken = [&] { return std::ranges::binary_search(positions, pos++); };
  auto passage = of.passages.begin();
  const auto those_before = [&](std::size_t shot) {
    for (; passage != of.passages.end() && passage->before <= shot; ++passage)
      if (taken()) out.looks.passages.push_back(*passage), out.places.push_back("a frame of two pictures");
  };
  for (std::size_t i = 0; i < of.shots.size(); ++i) {
    those_before(i);
    const source::Shot& shot = of.shots[i];
    source::Shot& its = out.looks.shots.emplace_back(shot);
    its.frames.clear(), its.keys.clear();
    for (std::size_t k = 0; k < shot.frames.size(); ++k) {
      if (!taken()) continue;
      its.frames.push_back(shot.frames[k]), its.keys.push_back(shot.keys[k]);
      out.places.push_back("frame " + std::to_string(shot.frames[k]) + " of " + (shot.scene ? called(*shot.scene) : shot.name));
    }
  }
  those_before(of.shots.size());

  // A film takes no shot of which it shows nothing: those of which none was chosen go, and the others move up.
  std::vector<source::Shot>& shots = out.looks.shots;
  std::vector<std::uint32_t> to(shots.size() + 1);  // where each stands then
  for (std::size_t i = 0; i < shots.size(); ++i) to[i + 1] = shots[i].frames.empty() ? 0 : 1;
  const auto sides = [&](const auto& each) {
    for (source::Passage& p : out.looks.passages)
      for (source::Mix& m : p.frames)
        for (std::optional<source::Mix::Frame>* side : {&m.first, &m.second})
          if (*side) each((*side)->shot);
  };
  sides([&](std::uint32_t& shot) { to[shot + 1] = 1; });
  for (std::size_t i = 0; i < shots.size(); ++i) to[i + 1] += to[i];
  sides([&](std::uint32_t& shot) { shot = to[shot]; });
  for (source::Passage& p : out.looks.passages) p.before = to[p.before];
  std::vector<source::Shot> rest;
  for (std::size_t i = 0; i < shots.size(); ++i)
    if (to[i + 1] != to[i]) rest.push_back(std::move(shots[i]));
  shots = std::move(rest);
  return out;
}

}  // namespace palladion::daemon::jobs::detail
