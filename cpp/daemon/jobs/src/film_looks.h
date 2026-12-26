// The frames of a film that are looked at before it is drawn (render/loop/pipelines_ahead.h).
#pragma once
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

#include "chunk_path.h"
#include "palladion/ir/hash.h"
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

// What a look at a stretch finds, by name: the same wherever that is, for one `maker` (all else that its frames are drawn
// with). `package`: the hash of each.
ir::Hash looked_at(const ChunkSupply::Stretch&, const ir::Hash& maker, const std::function<ir::Hash(std::uint32_t package)>& package);

}  // namespace palladion::daemon::jobs::detail
