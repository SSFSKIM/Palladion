// A film: frames of several packages as one stream of the loop's, so that neither the GPU nor the encoder stops at a cut
// (docs/doperpowers/specs/2026-12-22-film-of-shots-design.md). The loop knows positions only; here each belongs to a
// shot, and a shot's frames are its package's PackageSource's, under the keys they have alone.
//
// What a film holds doesn't grow with its number of shots: a shot is opened when the loop comes near it, and let go once
// its last position has been described. Frames still being drawn keep what they read.
#pragma once
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "palladion/graph/today.h"
#include "palladion/ir/hash.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/source/package.h"

namespace palladion::render::source {

// One run of frames of one package. The same package may stand in several shots.
struct Shot {
  std::string name;  // opens what is said about its frames, such as "shot area"; none for a film of one
  std::int64_t duration = 0;  // its scene's
  std::vector<std::int64_t> frames;
  std::vector<ir::Hash> keys;  // one for each frame, equal only where the pictures are: neighbours of one key are drawn once
  // Its scene. Called on any thread, as a rule once, and again only for a frame asked for after the shot was let go. What
  // it throws ends the job, under the shot's name.
  std::function<std::shared_ptr<SceneWorkers>()> open;
};

class FilmSource final : public loop::JobSource {
 public:
  // What every shot is drawn with, as PackageSource takes it. The registry has the formulas of all of them
  // (exprnodes::Package::join).
  struct With {
    std::shared_ptr<const graph::RegistrySnapshot> registry;
    std::shared_ptr<const graph::ResolvedPreset> preset;
    std::shared_ptr<const graph::ResolvedPreset> flat = {};  // as PackageSource has it
    std::shared_ptr<loop::ResidentStore> store;
    graph::TodayRoots roots = {{graph::OutputKind::Rgba8}, false, false};
    Rows rows = Rows::None;
    OverlayStores kept = {};
    // A shot is opened once a position at most so far before it is described: the job's window and what opening takes.
    std::uint32_t ahead = 64;
    std::uint32_t shots = 4;  // and no more than so many of them ahead: a still one is a single position
  };
  FilmSource(std::vector<Shot> shots, With with);
  ~FilmSource() override;  // waits for a shot that is being opened

  std::shared_ptr<const loop::Described> describe(std::uint32_t stream, std::uint32_t pos) override;
  std::uint32_t frames(std::uint32_t stream, std::uint32_t pos) const override;
  // No position holds frames of two shots.
  std::uint32_t positions() const { return ends_.empty() ? 0 : ends_.back(); }
  // The index of the shot that a position shows.
  std::size_t shot_at(std::uint32_t pos) const;

 private:
  using Opening = std::shared_future<std::shared_ptr<PackageSource>>;
  Opening opening(std::size_t shot);  // under m_
  std::shared_ptr<PackageSource> open(std::size_t shot) const;

  const std::vector<Shot> shots_;
  const With with_;
  const std::shared_ptr<graph::PlanMemo> plans_ = std::make_shared<graph::PlanMemo>();
  std::vector<std::uint32_t> ends_;     // the position after each shot's last
  std::vector<std::uint32_t> lengths_;  // of each position's run
  std::mutex m_;
  std::vector<Opening> open_;        // by shot; none where it is not open
  std::vector<std::uint32_t> left_;  // the positions of each not described yet
};

}  // namespace palladion::render::source
