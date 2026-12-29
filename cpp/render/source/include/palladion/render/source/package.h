// One stream of package frames, served in arbitrary order by the loop's
// demand pass. A position is an index, not a scene frame number: it stands
// for a run of the frames asked for that the scene proves equal, so the
// job's stream is positions() long and not one for each frame.
#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <vector>

#include "palladion/graph/neighbours.h"
#include "palladion/graph/today.h"
#include "palladion/media/blur_steps.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/loop/residency.h"
#include "palladion/render/regions/context.h"
#include "palladion/scene/frame_program.h"

namespace palladion::render::coverage2d {
class CpuReuse;
class LayerStore;
class OutlineStore;
class PictureHistory;
class PicturesSeen;
class ProcessorTally;
class SoftStore;
namespace bin { class PathStore; }
}  // namespace palladion::render::coverage2d
namespace palladion::render::cuts { class Faced; }
namespace palladion::ir { class Blobs; }
namespace palladion::render::exprnodes { class Package; }
namespace palladion::render::sky { struct KeptViews; }
namespace palladion::render::view3d { class DrawSets; }
namespace palladion::render::package { class Package; }
namespace palladion::render::rows { class Package; }

namespace palladion::render::source {

enum class ViewBounds { Whole, Swept };
// Runs: neighbours the scene proves equal, or whose keys are equal where the
// caller has them, are one position, drawn once.
// Frames: each frame is a position of its own (what a run is checked against).
enum class Positions { Runs, Frames };
// What a scene brings that is drawn by code of its own, made once when it opens: what a registry for its frames is made of
// beside the engine's.
struct Brought {
  std::shared_ptr<const exprnodes::Package> formulas;  // its surfaces given as a formula, lowered; never null once made
  std::shared_ptr<const package::Package> shaders;     // its shaders; null for none
  std::shared_ptr<const rows::Package> rows;           // the formulas of the tables that its copies read; null without copies
  bool world = false;                                  // whether a layer of it may stand in the world (add_world)
  bool finish = false;                                 // whether a frame may have a finish: the engine's own (add_finish)
  bool glows = false;                                  // whether the scene states one, whatever it holds
  bool layers = false;                                 // whether a surface has something over it or its gloss drawn out (add_layers)
  bool measured = false;                               // whether the job measures its frames (add_meter); no scene says so
  std::shared_ptr<const ir::Blobs> blobs;              // where the blobs lie that its frames read; null where nobody said
  bool planes = false;                                 // whether a layer of it may lie on a plane there (add_planes)
};
// With what the scenes of its views bring.
Brought brought_by(const std::shared_ptr<const scene::OpenedScene>& scene);
// Of all of them, each once: for the one registry of a job over several scenes.
Brought join(std::span<const Brought> all);

// What a frame is described under: the shutter, or, `only_3d`, the frame's start alone where nothing lies in the 3D pass
// there and no layer in the world. Then 2D stays sharp but for what lies over 3D that may be blurred. `kept`: of whose scenes
// what stands still in a space that moves is a kept picture (scene::Worker::describe). It is one decision for a scene, by
// which its frames are keyed, described and drawn.
// `size`: the picture's, where engine.shutter may draw it: then a frame that it draws, and one whose 3D stands still, are
// described at two moments only, a quarter and three quarters into the shutter, and the overlay is placed at as many as it
// needs (scene/moments.h). `lit`: so are those whose light is drawn. Which frames these are follows from the frame alone.
// `height`: the picture's, by which a surface that asks for it is cut into triangles no smaller than `cell` pixels
// (render/patches); 0: it keeps an even grid.
// `middle`: such a frame has a third step in the middle of its shutter (scene::with_middle), for one view there.
// `cards`: the preset has what reads cards as pictures, so a card says whether it stands still (scene::Card::still).
enum class Kept : std::uint8_t {
  None,
  Worlds,  // those that may have layers in the world, which are read from such pictures (add_world)
  All,     // as a preset asks that keeps_layers
};
struct Blur {
  eval::Shutter shutter;
  bool only_3d = false;
  Kept kept = Kept::None;
  std::array<std::uint32_t, 2> size{};
  bool lit = false;
  bool middle = false;
  std::uint32_t height = 0;
  double cell = 4;
  bool beside = false;  // a frame may share its light with those beside it (graph/neighbours.h)
  bool cards = false;
  bool all_light = false;  // scene::WorkerOptions'
  bool operator==(const Blur&) const = default;
};
bool has_3d(const scene::FrameDescription&);
// Whether the frame's picture is made from those at graph::kRecordOffsets too. By its description alone, since a frame that
// is, is named by what those show as well: where one is outside the scene, by itself in its place.
bool reads_beside(const scene::FrameDescription&, const Blur&);
// Which those are, of frame `frame` of the scene (graph::frames_beside).
std::array<std::int64_t, graph::kRecordOffsets.size()> frames_beside(const scene::OpenedScene&, std::int64_t frame);
// The set of rays of each frame's record (graph/neighbours.h): the frame's place, modulo graph::kRecordSets, in the item of the
// timeline that it lies in, so that an edit which lengthens a pause or a play changes the pictures of no other item. What lies
// between two items counts on from the end of the one before, and so do items shorter than kCounted: each beginning anew, a row
// of them would show every frame under the same few sets. An edit in such a row reaches the next long one. At thirty frames
// the four at a border, two of which may have one set, are an eighth of an item at most.
class RecordSets final {
 public:
  static constexpr std::int64_t kCounted = 30;  // frames
  explicit RecordSets(const scene::OpenedScene&);
  std::uint32_t at(std::int64_t frame) const;
  // Of a frame and of those at graph::kRecordOffsets from it, in their order.
  std::array<std::uint32_t, 5> around(std::int64_t frame) const;

 private:
  std::vector<std::int64_t> from_;  // the frames that a count begins at, in order
};
// Whether a preset's frames read kept pictures of what stands still on the overlay, wherever a scene has it; and whether it
// has the nodes for any kept picture, a card's or a layer's in the world.
bool keeps_layers(const graph::ResolvedPreset&);
bool reads_layers(const graph::ResolvedPreset&);
// How a job describes its frames; `two_views`: they may have two.
Blur blur_of(const graph::ResolvedPreset&, const graph::RegistrySnapshot&, bool only_3d, Kept kept, bool two_views);

class MeshSpreads;
// A worker that describes frames so. Which of the two a frame takes follows from the frame alone. A view that the frame shows
// is a frame of its own, and described as one.
class Describer {
 public:
  explicit Describer(std::shared_ptr<const scene::OpenedScene> scene, const scene::WorkerOptions& options = {});
  // `drawn`: the kept pictures that the frame draws itself (scene::Worker::describe).
  std::shared_ptr<const scene::FrameDescription> describe(std::int64_t frame, const Blur&, ir::Diagnostics&, std::span<const ir::Hash> drawn = {});
  // The memory of its descriptions, to count once it is gone too.
  std::shared_ptr<const scene::FrameBlocks> blocks() const { return worker_.blocks(); }
  bool all_light() const { return all_light_; }

 private:
  // Null where the frame has to be described at every step.
  std::shared_ptr<const scene::FrameDescription> at_two(std::int64_t frame, const Blur&);
  std::shared_ptr<const scene::FrameDescription> blurred(std::int64_t frame, const Blur&, ir::Diagnostics&);
  std::shared_ptr<const scene::FrameDescription> cut(std::shared_ptr<const scene::FrameDescription>, const Blur&, std::int64_t frame) const;
  bool keeps(const Blur& b) const { return b.kept == Kept::All || (b.kept == Kept::Worlds && scene_->has_world()); }
  std::shared_ptr<const scene::OpenedScene> scene_;
  scene::Worker worker_;
  struct Views;  // that it shows, each with a describer of its own; null for none
  std::shared_ptr<Views> views_;
  std::shared_ptr<MeshSpreads> spreads_;
  std::span<const ir::Hash> drawn_;  // while it describes
  std::map<ir::Hash, std::optional<std::array<float, 4>>> extents_;  // of the paths that moved
  bool all_light_ = false;
  bool flat_ = false;  // the last frame had nothing in the 3D pass: tried first at the next
};

// Share one of these between jobs using the same opened scene. Workers
// are exclusive during N1 evaluation, not tied to an OS thread. At most
// the high-water mark of concurrent evaluations survives for reuse.
class SceneWorkers final {
 public:
  // A frame's description by who made it ahead, or null.
  using Ahead = std::function<std::shared_ptr<const scene::FrameDescription>(std::int64_t frame)>;
  // `made`: brought_by() the same scene, by who has it already. `name`: what its frames are sized as (loop::Described),
  // the same for the scene before an edit and after; none: its bytes' hash. `ahead`: asked before a frame is described
  // here; it has them under the blur that describe() is asked for.
  explicit SceneWorkers(std::shared_ptr<const scene::OpenedScene> opened, Brought made = {}, std::string name = {}, Ahead ahead = {},
                        std::shared_ptr<const ir::PictureSource> footage = {});
  const std::shared_ptr<const scene::OpenedScene> scene;
  // The pictures that it has as files, and those of its videos (package.fbs Footage), where there is a blob store: a frame that
  // shows one else fails by name.
  const std::shared_ptr<const ir::PictureSource> footage;
  const std::string name;
  // brought_by(scene), once.
  const Brought brought;
  const RecordSets sets;
  std::shared_ptr<const scene::FrameDescription> describe(std::int64_t frame, const Blur& blur, ir::Diagnostics& diagnostics, std::span<const ir::Hash> drawn = {});
  // Up to `extra` of those that rest are let go, and one is kept: each may hold tens of megabytes.
  void let_go(std::size_t extra);
  std::size_t resting() const;

 private:
  const Ahead ahead_;
  mutable std::mutex mutex_;
  std::vector<Describer> idle_;
};

// The strokes' outlines, the packed paths, the blurred pictures and what is known of the kept layers that N5's overlay has made, the cut faces of solids, and the plans
// of the graphs' shapes, named by content alone: a program that lives on keeps one set for all its sources, of any package and size, beside each other too, and then an
// edit's first picture makes only what is new in it. Bounded (32, 128 and 256 MB, and 512 MB of images; 640 MB for faces; plans of kPlanNodesKept nodes), what was not used lately
// leaving first. The same bytes with or without them.
inline constexpr std::size_t kPlanNodesKept = 4096;  // of plans together (graph::PlanMemo): a shot has a few shapes, each planned anew for another preset or size
struct OverlayStores {
  std::shared_ptr<coverage2d::OutlineStore> outlines;
  std::shared_ptr<coverage2d::bin::PathStore> paths;
  std::shared_ptr<coverage2d::SoftStore> soft;
  std::shared_ptr<coverage2d::LayerStore> layers;
  std::shared_ptr<cuts::Faced> cuts;
  std::shared_ptr<coverage2d::ProcessorTally> refused = {};  // not kept but told: one job's, or null
  std::shared_ptr<graph::PlanMemo> plans = {};  // null: each source has its own
  std::uint64_t layer_bytes = 0;  // that a frame's overlay may read of kept pictures; 0: coverage2d::most_layer_bytes, less what the world's layers take
  static OverlayStores make();
  std::size_t bytes() const;  // held now
};

// The frames of a job whose shutter is drawn as a picture for each of its steps, where two views would do (view3d/shutter.h),
// and why, in an author's words: such a frame takes several times as long, and what crosses it fast shows as a row of separate
// things. Only frames that are drawn are described: those that a job finds stored aren't among them, and what is stored says it
// of them (media/blur_steps.h). Any thread.
class InSteps final {
 public:
  InSteps() = default;
  // One shot's, whose frames `of` has under its name; both may be nothing.
  InSteps(std::shared_ptr<InSteps> of, std::string shot) : of_(std::move(of)), shot_(std::move(shot)) {}
  // Of the views that frames of `of` show: they count as the frame's own.
  static std::shared_ptr<InSteps> of_views(std::shared_ptr<InSteps> of);

  // What in the scene causes it: `what` it is to an author, "haze", or empty for the name of its type.
  struct Thing {
    std::string what;
    std::uint32_t entity = 0;
  };
  // Why, and the author's cure, as media::BlurSteps has them.
  struct Why {
    std::string why, cure;
    std::vector<Thing> things;
  };
  void add(const Why&, std::size_t steps, std::int64_t frame);
  // Set where the job is asked for plain steps, or has no other way: before any frame is made.
  void plainly(Why why) { plain_ = std::move(why); }
  const Why& plain() const { return of_ ? of_->plain() : plain_; }
  // The scene whose things those are, while it is there.
  void names(const std::shared_ptr<const scene::OpenedScene>&);
  using Shown = std::pair<std::string, std::int64_t>;  // a shot, "" in a job without names, and its frame
  // Of a picture that was made so far, as the video's frame `at`: the things not named yet.
  std::vector<media::BlurSteps> of(const Shown&, std::int64_t at) const;
  // The views of a scene that may hold more than an sRGB screen shows, in a video that goes brighter than its white.
  void white(const scene::OpenedScene& scene);
  // The things of a frame that traced::held names, and the scene that they are of.
  void held(std::span<const std::uint32_t> entities);
  void scene(std::shared_ptr<const scene::OpenedScene>);
  // A warning for each reason and each such view, once; and of the views and things alone, where the reasons are told of what is stored.
  void tell(ir::Diagnostics&);
  void tell_rest(ir::Diagnostics&);

 private:
  void add(media::BlurSteps, const std::string& shot, std::int64_t frame);
  void white(const scene::OpenedScene& scene, const std::string& shot);
  void held(std::span<const std::uint32_t> entities, const std::string& shot);
  void scene(std::shared_ptr<const scene::OpenedScene>, const std::string& shot);
  const std::shared_ptr<InSteps> of_;
  const std::string shot_;
  Why plain_;
  bool views_ = false;
  std::weak_ptr<const scene::OpenedScene> names_;
  mutable std::mutex mutex_;
  std::map<Shown, std::vector<media::BlurSteps>> frames_;  // each with no frames of its own; a frame may be made more than once
  std::map<std::uint32_t, std::uint64_t> nodes_;           // of names_'s scene: NodeIds by entity
  std::map<std::string, std::weak_ptr<const scene::OpenedScene>> scenes_of_;  // by shot, for tell()
  std::map<std::tuple<std::string, std::string, std::uint32_t, std::uint64_t>, std::string> white_;  // shot, file, line and entity: the node's name
  std::set<std::pair<std::string, std::uint32_t>> held_;  // by shot
  std::map<std::string, std::shared_ptr<const scene::OpenedScene>> scenes_;
};

// From a frame's description to what the loop draws of it: its graph, the plan of that, and what its nodes read on the
// CPU. The one way there, for a package's frames (PackageSource) and for a description that no package gave, such as a
// closed-form fixture's (tests/closedform.cpp). Any thread.
class FrameMaker final {
 public:
  // As PackageSource takes them, `flat` too: what it draws a frame with nothing in the 3D pass by.
  FrameMaker(std::shared_ptr<const graph::RegistrySnapshot> registry, std::shared_ptr<const graph::ResolvedPreset> preset,
             std::shared_ptr<loop::ResidentStore> store, graph::TodayRoots roots, ViewBounds bounds = ViewBounds::Whole,
             OverlayStores kept = {}, std::shared_ptr<graph::PlanMemo> plans = {},
             std::shared_ptr<const graph::ResolvedPreset> flat = {}, Kept whose = Kept::All, std::shared_ptr<InSteps> in_steps = {});

  // `name`: the frame to a person. `describe` gives its description, or null or an error in the diagnostics; `drawn`: with
  // these of its kept pictures drawn in the frame, for one that would read too much of them (scene::Worker::describe).
  // `resources`: the content that the description names by hash. `brought`: the code of its own that it is drawn by.
  // `alone`: the job draws nothing else, so the frame makes what it reads of kept layers for itself (coverage2d/frame_parts.h).
  // `beside`: how many frames share what the device holds for this one, a view and the frame that shows it among them.
  // `frame`: its number, for InSteps; none: it isn't told of.
  std::shared_ptr<loop::Described> make(
      std::string name, const std::function<std::shared_ptr<const scene::FrameDescription>(ir::Diagnostics&, std::span<const ir::Hash> drawn)>& describe,
      regions::ResourceFn resources, const Brought& brought, bool alone = false, std::uint32_t beside = 1,
      std::optional<std::int64_t> frame = {}) const;

  // Tells whoever asked whose the things of its frames are, and what the views of a scene that it draws leave out (InSteps).
  void tell_of(const std::shared_ptr<const scene::OpenedScene>& scene) const;
  // A frame it made that has a record, with the records of those beside it. `frames`: by graph::kRecordOffsets; null where
  // frames_beside has none. `sets`: RecordSets::around the frame.
  std::shared_ptr<loop::Described> beside(const loop::Described& own, std::span<const std::shared_ptr<const loop::Described>> frames,
                                          const std::array<std::uint32_t, 5>& sets) const;

  const graph::TodayRoots& roots() const { return roots_; }
  const schema::PresetSettingsT& settings() const { return *preset_->table.settings; }
  // How a frame that it makes is described.
  Blur blur() const {
    Blur out = blur_of(*preset_, *registry_, flat_ != nullptr, layers_ ? whose_ : Kept::None, roots_.two_views && !roots_.ids && !roots_.sums);
    if (roots_.sums) out.all_light = true, out.beside = false;
    return out;
  }
  const std::shared_ptr<coverage2d::OutlineStore>& outlines() const { return outlines_; }
  // Another by the same settings and stores, whose frames don't count among this one's as those before (PictureHistory).
  FrameMaker apart() const;

 private:
  const std::shared_ptr<const graph::RegistrySnapshot> registry_;
  const std::shared_ptr<const graph::ResolvedPreset> preset_, flat_;
  const std::shared_ptr<loop::ResidentStore> store_;
  const graph::TodayRoots roots_;
  const ViewBounds bounds_;
  const Kept whose_;
  const std::uint64_t layer_bytes_;
  const std::shared_ptr<InSteps> in_steps_;  // null: nobody asks
  const std::shared_ptr<graph::PlanMemo> plans_;  // the caller's for several sources, or its own
  // The caller's, or made with this, because several workers describe at once. One reuse, since a source is one stream.
  std::shared_ptr<coverage2d::OutlineStore> outlines_;
  std::shared_ptr<coverage2d::CpuReuse> reuse_;
  std::shared_ptr<coverage2d::bin::PathStore> paths_;
  struct Sizes;
  // This, for the frames of that size that a frame shows as its view `nth`: a stream of their own.
  std::shared_ptr<const FrameMaker> sized(std::uint32_t width, std::uint32_t height, std::size_t nth) const;
  std::shared_ptr<Sizes> sizes_;
  std::shared_ptr<sky::KeptViews> key_views_;  // the last ones' data
  std::shared_ptr<view3d::DrawSets> draw_sets_;
  std::shared_ptr<cuts::Faced> cuts_;
  std::shared_ptr<MeshSpreads> spreads_;
  std::shared_ptr<coverage2d::SoftStore> soft_;
  std::shared_ptr<coverage2d::LayerStore> layers_;  // null: the preset's class reads no kept pictures
  std::shared_ptr<coverage2d::PictureHistory> pictures_;
  std::shared_ptr<coverage2d::PicturesSeen> seen_;
  std::shared_ptr<coverage2d::ProcessorTally> refused_;
};

// Supply the same frozen registry and resolved preset as the EngineJob.
// The store is the engine's (loop::Engine::residents), so the engine is made
// first. Describing a frame loads nothing.
// `keys`: one for each of `frames`, equal only where the pictures are, such as
// the descriptions' digests. They join more than the scene can prove: one that
// reads its clock could change at any frame. No key says which entity a pixel
// shows, since two like objects may trade places, so with entity ids asked for
// only the scene's proof joins.
// `flat`: the job's preset with one shutter step. The preset's shutter is then for frames with something in the 3D pass
// alone (Blur::only_3d), and the others are drawn by this one, as in a job of it.
// `whose`: the scenes whose frames read kept layers, where the preset keeps them at all.
// Of one picture, the frames beside it that it shares its light with are described on threads of their own.
class PackageSource final : public loop::JobSource {
 public:
  PackageSource(std::shared_ptr<SceneWorkers> workers, std::vector<std::int64_t> frames,
                std::shared_ptr<const graph::RegistrySnapshot> registry,
                std::shared_ptr<const graph::ResolvedPreset> preset, std::shared_ptr<loop::ResidentStore> store,
                graph::TodayRoots roots = {{graph::OutputKind::Rgba8}, false, false},
                ViewBounds bounds = ViewBounds::Whole, Positions positions = Positions::Runs,
                std::span<const ir::Hash> keys = {}, OverlayStores kept = {},
                std::shared_ptr<graph::PlanMemo> plans = {}, std::shared_ptr<const graph::ResolvedPreset> flat = {},
                Kept whose = Kept::All, std::shared_ptr<InSteps> in_steps = {}, std::uint32_t beside = 1);

  // The positions of `frames` where their keys say which are equal, with nothing opened: `duration` is the scene's.
  static std::vector<scene::OpenedScene::Run> runs_of(std::span<const std::int64_t> frames, std::span<const ir::Hash> keys,
                                                      std::int64_t duration);

  std::shared_ptr<const loop::Described> describe(std::uint32_t stream, std::uint32_t pos) override;
  std::uint32_t frames(std::uint32_t stream, std::uint32_t pos) const override;
  // Frames that don't follow one another in the scene never share a position.
  std::uint32_t positions() const { return std::uint32_t(runs_.size()); }
  // How many of those threads the process has at most, over all its sources: until it is said, one a processor that it may
  // run on. 0: each picture is described on the thread that asks for it. `from`: they start as soon as the
  // picture's own frame says that it reads others, where the scene took that long to walk; otherwise only once it is made,
  // and where that promises to save time: another thread walks the whole scene first, which this one has done.
  static void set_threads_beside(std::uint32_t most, std::chrono::microseconds from = std::chrono::milliseconds(2));
  // The strokes' outlines this source's frames share, the caller's where it gave them. Null unless the preset resolved
  // the overlay to N5's group.
  const std::shared_ptr<coverage2d::OutlineStore>& outlines() const { return maker_.outlines(); }

 private:
  // A frame without those beside it. `reads`: told once it is known that it reads those, before the rest of it is made.
  std::shared_ptr<const loop::Described> own(std::int64_t frame, const std::function<void()>& reads = {});
  // The same, kept for the frames that read it: made once in a job whose frames follow one another.
  std::shared_ptr<const loop::Described> kept(std::int64_t frame, const std::function<void()>& reads = {});

  const std::shared_ptr<SceneWorkers> workers_;
  const FrameMaker maker_, apart_;  // apart_: of a single picture, those beside it, which may be made before it
  const std::uint32_t beside_;  // how many scenes' frames are drawn as one: two of a film in a passage
  std::vector<scene::OpenedScene::Run> runs_;
  std::mutex m_;
  std::deque<std::pair<std::int64_t, std::shared_future<std::shared_ptr<const loop::Described>>>> kept_;  // the last asked for last
};

}  // namespace palladion::render::source
