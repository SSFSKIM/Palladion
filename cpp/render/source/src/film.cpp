#include "palladion/render/source/film.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace palladion::render::source {

FilmSource::FilmSource(std::vector<Shot> shots, With with) : shots_(std::move(shots)), with_(std::move(with)) {
  if (with_.roots.ids) throw std::invalid_argument("a film's source gives no entity ids");
  for (const Shot& s : shots_) {
    if (!s.open || s.frames.empty()) throw std::invalid_argument(s.name + " has no frames, or no way to open it");
    const auto runs = PackageSource::runs_of(s.frames, s.keys, s.duration);
    for (const auto& run : runs) lengths_.push_back(std::uint32_t(run.length));
    ends_.push_back(std::uint32_t(lengths_.size()));
    left_.push_back(std::uint32_t(runs.size()));
  }
  open_.resize(shots_.size());
}

FilmSource::~FilmSource() = default;  // a future of std::async's waits for its thread

std::uint32_t FilmSource::frames(std::uint32_t stream, std::uint32_t pos) const {
  return stream == 0 && pos < lengths_.size() ? lengths_[pos] : 1;
}

std::size_t FilmSource::shot_at(std::uint32_t pos) const {
  return std::size_t(std::ranges::upper_bound(ends_, pos) - ends_.begin());
}

std::shared_ptr<PackageSource> FilmSource::open(std::size_t shot) const {
  const Shot& s = shots_[shot];
  const std::shared_ptr<SceneWorkers> workers = s.open();
  if (!workers || workers->scene->duration() != s.duration)
    throw std::runtime_error("its package is not the one that its " + std::to_string(s.duration) + " frames were planned from");
  return std::make_shared<PackageSource>(workers, s.frames, with_.registry, with_.preset, with_.store, with_.roots,
                                         ViewBounds::Whole, Positions::Runs, s.keys, with_.rows, with_.kept, plans_, with_.flat);
}

FilmSource::Opening FilmSource::opening(std::size_t shot) {
  if (!open_[shot].valid()) open_[shot] = std::async(std::launch::async, [this, shot] { return open(shot); }).share();
  return open_[shot];
}

std::shared_ptr<const loop::Described> FilmSource::describe(std::uint32_t stream, std::uint32_t pos) {
  if (stream != 0 || pos >= positions()) {
    auto none = std::make_shared<loop::Described>();
    none->refusal = "no frame of the film at stream " + std::to_string(stream) + ", position " + std::to_string(pos);
    return none;
  }
  const std::size_t shot = shot_at(pos);
  const std::uint32_t first = shot ? ends_[shot - 1] : 0;
  Opening source;
  {
    std::lock_guard l(m_);
    source = opening(shot);
    // One that is let go already has nothing left to describe.
    const std::size_t end = std::min(shots_.size(), shot + 1 + with_.shots);
    for (std::size_t next = shot + 1; next < end && ends_[next - 1] <= pos + with_.ahead; ++next)
      if (left_[next]) opening(next);
  }
  auto out = std::make_shared<loop::Described>();
  try {
    *out = *source.get()->describe(0, pos - first);
  } catch (const std::exception& e) {
    out->refusal = e.what();
    out->fault = true;  // a package that does not open is nobody's to draw
  }
  if (const std::string& name = shots_[shot].name; !name.empty()) {
    out->name = name + ", " + out->name;
    if (!out->refusal.empty()) out->refusal = name + ": " + out->refusal;
  }
  Opening gone;  // closed outside the lock, and by whoever describes a frame of it last
  std::lock_guard l(m_);
  if (left_[shot] && --left_[shot] == 0) gone = std::exchange(open_[shot], {});
  return out;
}

}  // namespace palladion::render::source
