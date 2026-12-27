// The frames of a film that are looked at before it is drawn (render/loop/pipelines_ahead.h).
#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "chunk_path.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/source/film.h"

namespace palladion::daemon::jobs::detail {

// As a film of their own, for a FilmSource to take whole.
struct FilmLooks {
  std::vector<render::source::Shot> shots;
  std::vector<render::source::Passage> passages;
};

// Of each stretch frames that lie `closest` apart at most, none of which is taken for another, and of a passage its middle
// one. `shot_of`: a shot of a package, with no frame yet.
FilmLooks film_looks(std::span<const ChunkSupply::Stretch> film, std::int64_t closest,
                     const std::function<render::source::Shot(std::uint32_t package)>& shot_of);

// Those of its frames that show how much the whole film needs: by position in a FilmSource of them, the heaviest of each kind of work, the heavier kinds where there are more than `most`. In order. Those with no weight
// are left out.
std::vector<std::uint32_t> heaviest(std::span<const std::optional<render::loop::Engine::Weight>> weights, std::size_t most);
// The film of these positions alone, and where each stands, as "frame 12 of scene.pldn".
struct Chosen {
  FilmLooks looks;
  std::vector<std::string> places;
};
Chosen only(const FilmLooks& of, std::span<const std::uint32_t> positions, const std::function<std::string(std::uint32_t package)>& called);

}  // namespace palladion::daemon::jobs::detail
