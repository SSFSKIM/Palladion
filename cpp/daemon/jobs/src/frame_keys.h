// What the frames of a scene show, by its descriptions (scene/description.h), and what the daemon remembers of a package
// it has planned. For chunks.cpp on both paths, and for pictures_loop.cpp.
#pragma once
#include <functional>
#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "palladion/eval/loose_curves.h"
#include "palladion/eval/watch.h"
#include "palladion/graph/neighbours.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/hash.h"
#include "palladion/media/pictures.h"
#include "palladion/render/exprnodes/package.h"
#include "palladion/render/source/package.h"
#include "palladion/scene/frame_program.h"
#include "palladion/scene/light_scene.h"
#include "render_job.h"

namespace palladion::render::source {
struct Blur;
}
namespace palladion::daemon::jobs::detail {

// The package's scene. On the frame loop's path the last ones stay open, each with its package, within a share of the
// host's memory (frame_keys.cpp, scenes): a video's plan and its chunks, a film's of many shots too, open each once,
// whatever an author builds and draws meanwhile. The present renderer has no other use for it.
// Throws JobError for one that cannot be opened.
std::shared_ptr<const scene::OpenedScene> opened_scene(const dl::PackageFrames&);

// A package by its file, which is opened when its frames are needed.
struct PackageFile {
  std::filesystem::path path;
  ir::Hash hash;
};
// The same from there. JobError too where it is not open and the file is another package's by now.
std::shared_ptr<const scene::OpenedScene> opened_scene(const PackageFile&);

// What such a cache may take of the host's memory: a thirty-second, from half a gigabyte to four.
std::size_t memory_share();
// The scene of a package's file, by a name that its edits keep (loop::Described, sizedAs): the file's path. The package an
// edit's first picture is drawn from, `.<stem>.<process>.frame.pldn` (python/palladion/runner/first.py), is of `<stem>.pldn`.
std::string scene_name(const std::filesystem::path& package);

struct Shown {
  // The description's digest, with the name of the light that it reads from key instants. Frames share one when their pictures are the
  // same; their snapshots then differ at most in the last place of a product (scene/compose.h).
  ir::Hash key;
  bool has_3d = false;  // it draws in the 3D pass
  bool beside = false;  // its picture is made from the frames beside it too, which `key` does not say (render/source's reads_beside)
};
// `lights`: lights_of the scene, for `frame`'s part of the name where it reads its light from key instants.
Shown shown_by(const scene::OpenedScene&, const scene::FrameDescription&, const render::source::Blur&, std::int64_t frame = 0,
               const scene::LightScenes* lights = nullptr);
// What the light of the scene's frames is read from, null where each finds its own. Whoever describes many holds it meanwhile.
std::shared_ptr<const scene::LightScenes> lights_of(const std::shared_ptr<const scene::OpenedScene>&, const render::source::Blur&);
// What a picture is cached and drawn once by: `own` itself, unless it is made from the frames beside it (graph/neighbours.h).
// Then by those too, in the places of graph::kRecordOffsets, one that it may not read (null, graph::frames_beside), or that
// shares nothing, as the frame itself. So the picture of a still stretch has one name, but for the frames at its ends that read
// what moves there. Where they differ the name has the sets of rays of each too (`sets`: render/source's RecordSets, around the
// frame).
using Near = std::array<const Shown*, palladion::graph::kRecordOffsets.size()>;
ir::Hash named(const Shown& own, const Near&, const std::array<std::uint32_t, 5>& sets);

// Each of `frames` under its name, on as many threads as help. Nothing, with the reason, when one has no description. The curves they draw
// unresolved go to `loose`.
std::optional<std::vector<Shown>> describe_frames(const std::shared_ptr<const scene::OpenedScene>&,
                                                  std::span<const std::int64_t> frames, const render::source::Blur&, ir::Diagnostics&,
                                                  eval::LooseCurves& loose);
void add_loose(const scene::FrameDescription&, std::int64_t frame, eval::LooseCurves& to);
// What is said of them, once for each curve (PLOT_APPROXIMATE), over the frames of [first, end).
void report_loose(const dl::PackageFrames&, const eval::LooseCurves&, ir::Diagnostics&, std::int64_t first = 0,
                  std::int64_t end = std::numeric_limits<std::int64_t>::max());
void report_loose(const scene::OpenedScene&, const eval::LooseCurves&, ir::Diagnostics&, std::int64_t first = 0,
                  std::int64_t end = std::numeric_limits<std::int64_t>::max());
// Of a package that may not be open: only one with something to say is opened for it.
void report_loose(const PackageFile&, const eval::LooseCurves&, ir::Diagnostics&, std::int64_t first, std::int64_t end);

// What a video asks of its packages before one of their frames is drawn. A plan leaves it here for the chunks that follow
// it and for the next plan.
struct PackageFacts {
  std::int64_t frames = 0;
  std::array<double, 2> frame_size = {};
  std::array<std::int64_t, 2> rate = {};  // as the package has it (rate_of)
  std::vector<std::int64_t> beats = {};   // the frames where one starts or ends
  std::string loop_only = {};             // what it holds that only the frame loop draws (loop_only below); "": nothing
  std::string casts = {};                 // the first lamp that shows less without shadows (lamp_that_casts below); "": none
  std::string wears = {};                 // the first surface that wears a shader (wears_a_shader below); "": none
  bool sooner_by_present = false;         // the other way round, and only by time (sooner_by_present below)
  bool draws_3d = false;
  bool in_world = false;                  // a layer stands in the world
  std::vector<media::PictureFile> pictures = {};  // the files that it names for its pictures
  std::string unfinished = {};            // the first simulation that isn't worked out to its end, and how far it is; "": none
  std::string draft = {};                 // the first that is a draft (Bake.draft); "": none
  std::string bends = {};                 // the first clear solid that bends light (bends_light below); "": none
  std::vector<std::int64_t> jumps = {};   // eval/watch.h
};
PackageFacts facts_of(const dl::PackageFrames&);
std::optional<PackageFacts> facts_of(const ir::Hash& package);  // one of the last few thousand
// The first thing in a package that the frame loop draws and the present renderer refuses, as "node 3 ('sky') is painted by a
// gradient or a picture, which only the frame loop draws"; "" where there is none. It chooses the renderer where nobody named
// one and refuses nothing: it asks no frame, and the present renderer still draws the frames that show no such thing. What the
// loop refuses of such a package is handed on to the present renderer.
std::string loop_only(const schema::ScenePackage&);
// The first light of a package with a surface to light, which ink is not, that shows less without rays: a lamp that casts
// while a surface does too, as "node 3 ('sun') is
// a lamp that casts shadows", or a sun of a stated width, whose highlight is as wide where shadows are drawn, and a point's
// elsewhere; or a fill, or a sky or an environment that casts or stands beside one, which arrive whole where nothing can be
// asked what it blocks.
std::string lamp_that_casts(const schema::ScenePackage&);
// The first surface whose look a shader of the package gives, or that of its inside, as "node 3 ('vase') wears a shader": it has a plain look where
// the loop's device runs none on a surface (tell_looks).
std::string wears_a_shader(const schema::ScenePackage&);
// The first clear solid that bends light, which a `thin` one doesn't, as "node 3 ('tumbler') is a clear solid": it is a film where the loop's
// device doesn't follow light through it (tell_looks).
std::string bends_light(const schema::ScenePackage&);
// Of what a package is the loop's alone here, "" where it is not. The one place that decides it for shadows, which the loop
// draws only on a device that traces rays, and `traces_rays` is asked only of a package that has some. There the loop draws
// it by default on every platform, and what it refuses of it stops: the present renderer would leave the shadows out. Any
// other device draws the package without its shadows, whoever draws it, and the job says so (tell_shadows).
std::string the_loops_alone(const PackageFacts&, const std::function<bool()>& traces_rays);
// Whether the present renderer draws the package's frames in less time than the loop: where nobody named a renderer it draws
// them then, unless loop_only finds something. By time alone, so a rough answer costs time and never a picture.
// On a Mac, a package with 20 see-through layers in 3D or more, and over 5 of them to 4 surfaces given as formulas. The loop
// spends more on such a layer there, in tile memory too; the present renderer evaluates each formula in a pass of its own at
// every frame, which the loop shares out among a few nodes and keeps. Whole videos on an M2 Pro, with the layers in tile
// memory: past those bounds the loop took 1.2 to 1.5 times as long as the present renderer in five scenes and 0.9 times in a
// sixth, of short grids of 49 layers; at one layer a formula or less 0.2 to 0.6 times.
// It goes, with layers_3d, once the loop is the sooner one in those five too.
bool sooner_by_present(const schema::ScenePackage&);
struct Layers3D {
  std::size_t see_through = 0;  // surfaces that rest at an opacity between 0 and 1, or may (their own or an ancestor's
                                // Opacity is such a constant, changes to or from one, or follows an expression), and
                                // everything drawn on a card. One that only fades in and out is solid otherwise: not counted
  std::size_t formulas = 0;     // surfaces given as a formula
};
Layers3D layers_3d(const schema::ScenePackage&);

// What the frames of a package show, by the shutter that they are drawn under: all of them, or as many as someone has
// described so far (plan_ahead.h describes while others are drawn). A key once known stays. A frame is told by what it shows
// itself, and is known, by its name, once those it is made from are told as well.
class PlannedFrames {
 public:
  PlannedFrames(const std::shared_ptr<const scene::OpenedScene>& scene)
      : brought(render::source::brought_by(scene)), sets_(*scene),
        jumps_(eval::jumps(*scene->container().package()).begin(), eval::jumps(*scene->container().package()).end()), keys_(std::size_t(scene->duration())),
        shown_(keys_.size()), told_(keys_.size()), state_(keys_.size()) {}
  const render::source::Brought brought;  // render/source's brought_by
  // The name of every frame; one that is not known() is not to be read.
  std::span<const ir::Hash> keys() const { return keys_; }
  bool known(std::size_t frame) const { return state_[frame].load(std::memory_order_acquire) == kKnown; }
  bool whole() const { return known_.load(std::memory_order_acquire) == keys_.size(); }
  // From any thread, two of the same frame too: both say the same.
  void tell(std::size_t frame, const Shown&, std::span<const eval::IncompleteDraw> loose = {});
  // It shows what the frame before does, which was told, by this caller or before he looked: another may still be at it.
  void tell_as_before(std::size_t frame, const Shown& before);
  bool told(std::size_t frame) const { return told_[frame].load() == kKnown; }
  const Shown& shown(std::size_t frame) const { return shown_[frame]; }  // one that was told
  // The curves drawn unresolved, of the frames that are known; to be said before their keys are told.
  void add(const eval::LooseCurves&);
  eval::LooseCurves loose() const;

 private:
  void name(std::size_t frame);  // if all of it is told

  enum : std::uint8_t { kUnknown, kTelling, kKnown };
  const render::source::RecordSets sets_;
  const std::vector<std::int64_t> jumps_;
  std::vector<ir::Hash> keys_;
  std::vector<Shown> shown_;
  std::vector<std::atomic<std::uint8_t>> told_, state_;  // of shown_, of keys_
  std::atomic<std::size_t> known_{0};
  mutable std::mutex m_;
  eval::LooseCurves loose_;
};
using PackagePlan = std::shared_ptr<const PlannedFrames>;
// Remembered for some five hours of frames: they follow from the package and the shutter as it is drawn, so a master run
// again, resumed, or made at another size does not describe a long video twice. Nothing where a frame has no description.
PackagePlan plan_of(const dl::PackageFrames&, const render::source::Blur&, ir::Diagnostics&);
PackagePlan plan_of(const PackageFile&, const render::source::Blur&, ir::Diagnostics&);
PackagePlan planned(const ir::Hash& package, const render::source::Blur&);  // where all of it is remembered; else nothing
// The same with whatever is known of it, for who describes the rest: opens the package where nothing is.
std::shared_ptr<PlannedFrames> begun_plan(const PackageFile&, const render::source::Blur&);

}  // namespace palladion::daemon::jobs::detail
