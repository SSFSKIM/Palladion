// A film: frames of several packages as one stream of the loop's, so that neither the GPU nor the encoder stops at a cut
// (docs/doperpowers/specs/2026-12-22-film-of-shots-design.md). The loop knows positions only; here each belongs to a
// shot, and a shot's frames are its package's PackageSource's, under the keys they have alone. Between two shots there may
// be a passage, whose frames are mixed of finished pictures ("Passages between shots" there).
//
// What a film holds doesn't grow with its number of shots: a shot is opened when the loop comes near it, and let go once
// its last position has been described. Frames still being drawn keep what they read.
#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "palladion/graph/today.h"
#include "palladion/ir/hash.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/source/package.h"

namespace palladion::render::source {

// One run of frames of one package. The same package may stand in several shots. Its frames may be none where a passage
// shows one of its scene.
struct Shot {
  std::string name;  // opens what is said about its frames, such as "shot area"; none for a film of one
  std::int64_t duration = 0;  // its scene's
  std::vector<std::int64_t> frames;
  std::vector<ir::Hash> keys;  // one for each frame, equal only where the pictures are: neighbours of one key are drawn once
  // Its scene. Called on any thread, as a rule once, and again only for a frame asked for after the shot was let go. What
  // it throws ends the job, under the shot's name.
  std::function<std::shared_ptr<SceneWorkers>()> open;
  bool draws_3d = false;  // something of its scene may be in 3D (scene::OpenedScene::draws_3d)
  std::optional<std::uint32_t> scene;  // shots of one number are parts of one scene: from the one to the next, none starts
};

// A frame of the film that shows two pictures, or one and a colour, mixed (loop/mix.h). A picture is a shot's whole frame,
// as it is alone.
struct Mix {
  struct Frame {
    std::uint32_t shot = 0;
    std::int64_t frame = 0;  // its scene's, whether or not it is among the shot's own
  };
  std::optional<Frame> first, second;  // none: the colour
  std::array<float, 3> colour = {};    // sRGB-encoded
  std::uint32_t weight = 1, of = 2;    // the second one's: over 0, and 1 at most, which shows it alone and mixes nothing
};
// Frames of the film between two of its shots, or before or after them all.
struct Passage {
  std::uint32_t before = 0;  // the shot it comes before; as many as there are shots: after the last
  std::vector<Mix> frames;
};

class FilmSource final : public loop::JobSource {
 public:
  // What every shot is drawn with, as PackageSource takes it. The registry has what all of them
  // bring (join).
  struct With {
    std::shared_ptr<const graph::RegistrySnapshot> registry;
    std::shared_ptr<const graph::ResolvedPreset> preset;
    std::shared_ptr<const graph::ResolvedPreset> flat = {};  // as PackageSource has it
    std::shared_ptr<loop::ResidentStore> store;
    graph::TodayRoots roots = {{graph::OutputKind::Rgba8}, false, false};
    OverlayStores kept = {};
    Kept whose = Kept::All;  // as PackageSource has it
    std::shared_ptr<InSteps> in_steps = {};  // likewise
    // A shot is opened once a position at most so far before it is described: the job's window and what opening takes.
    std::uint32_t ahead = 64;
    std::uint32_t shots = 4;  // and no more than so many of them ahead: a still one is a single position
    std::shared_ptr<graph::PlanMemo> plans = {};  // the caller's for several films; null: `kept`'s, or its own
  };
  // Throws std::invalid_argument for a passage that is none, as for a shot that is no shot.
  FilmSource(std::vector<Shot> shots, With with, std::vector<Passage> passages = {});
  explicit FilmSource(With with);  // none yet: append() brings them
  ~FilmSource() override;  // waits for a shot that is being opened

  // More of the film behind what it has, while that is drawn: what was given stays as it is. `before` counts from the film's
  // first shot; a passage goes behind the shots that were there, and shows none of them. The positions there are now, which
  // the engine is told of afterwards (Engine::extend). Throws as the constructor does, and leaves the film as it was then.
  std::uint32_t append(std::vector<Shot> shots, std::vector<Passage> passages = {});

  std::shared_ptr<const loop::Described> describe(std::uint32_t stream, std::uint32_t pos) override;
  std::uint32_t frames(std::uint32_t stream, std::uint32_t pos) const override;
  // Each is a run of equal frames of one shot, or one mix.
  std::uint32_t positions() const;
  // The index of the shot that a position shows, of two the first; of a colour alone, the one it leads to.
  std::size_t shot_at(std::uint32_t pos) const;
  // The positions but the first that show a shot in 3D as the one before doesn't (StreamSpec::starts): at a cut, where a
  // passage begins to show it, and where it is a whole frame again, since a picture that is mixed is drawn by other
  // implementations, whose sizes are their own.
  std::vector<std::uint32_t> starts() const;

 private:
  struct Opened {
    std::shared_ptr<PackageSource> own, mixed;  // the shot's frames, and those that a passage shows
  };
  using Opening = std::shared_future<Opened>;
  // What stands one after another in the film: a shot's own frames, or a passage.
  struct Part {
    bool passage = false;
    std::uint32_t index = 0;
  };
  struct At {
    Part part;
    std::uint32_t place = 0;  // of the position in it
  };
  // Under m_, the three:
  At at(std::uint32_t pos) const;
  Opening opening(std::size_t shot);
  void open_ahead(std::uint32_t pos, std::size_t next);  // shots from `next` on that are soon needed
  Opened open(const Shot&, const std::vector<std::int64_t>& asked) const;
  // A frame of a shot, which the shot is let go of after its last.
  std::shared_ptr<loop::Described> frame_of(std::size_t shot, bool mixed, std::uint32_t place, std::uint32_t pos);
  std::shared_ptr<loop::Described> mixed(const Passage&, const std::array<std::uint32_t, 2>& places, std::uint32_t place,
                                         std::uint32_t pos);

  const With with_;
  const std::shared_ptr<graph::PlanMemo> plans_ = with_.plans ? with_.plans : with_.kept.plans ? with_.kept.plans : std::make_shared<graph::PlanMemo>();
  mutable std::mutex m_;  // over all of the rest; what stands in a deque stays there, and may be read without it
  std::deque<Shot> shots_;
  std::deque<Passage> passages_;
  std::vector<Part> parts_;
  std::vector<std::uint32_t> ends_;     // the position after each part's last
  std::vector<std::uint32_t> lengths_;  // of each position's run
  std::deque<std::vector<std::int64_t>> asked_;  // by shot, the frames of it that passages show
  // By passage and frame, where among those its two pictures are.
  std::deque<std::vector<std::array<std::uint32_t, 2>>> places_;
  std::vector<std::uint32_t> starts_;
  std::vector<std::pair<std::uint32_t, bool>> in_3d_;  // the scenes in 3D that the last position shows, each whole or in a mix
  std::vector<std::uint32_t> needed_;   // by shot, the first position that shows it
  std::vector<Opening> open_;        // by shot; none where it is not open
  std::vector<std::uint32_t> left_;  // the positions of each not described yet
};

}  // namespace palladion::render::source
