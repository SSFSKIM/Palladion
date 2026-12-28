// The frames of a film that are looked at before it is drawn (render/loop/pipelines_ahead.h).
#pragma once
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

#include "chunk_path.h"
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

}  // namespace palladion::daemon::jobs::detail
