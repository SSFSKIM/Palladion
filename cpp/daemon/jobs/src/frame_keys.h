// What the frames of a scene show, by its descriptions (scene/description.h), and what the daemon remembers of a package
// it has planned. For chunks.cpp on both paths, and for pictures_loop.cpp.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "palladion/eval/loose_curves.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/hash.h"
#include "palladion/render/exprnodes/package.h"
#include "palladion/scene/frame_program.h"
#include "render_job.h"

namespace palladion::daemon::jobs::detail {

// The package's scene. On the frame loop's path the last two stay open, each with its package's bytes: a video's plan and
// its chunks, and the pictures of one package, open it once. The present renderer has no other use for it.
// Throws JobError for one that cannot be opened.
std::shared_ptr<const scene::OpenedScene> opened_scene(const dl::PackageFrames&);

// A package by its file, which is opened when its frames are needed.
struct PackageFile {
  std::filesystem::path path;
  ir::Hash hash;
};
// The same from there. JobError too where the file is another package's by now.
std::shared_ptr<const scene::OpenedScene> opened_scene(const PackageFile&);

struct Shown {
  // The description's digest. Frames share one when their pictures are the same; their snapshots then differ at most in
  // the last place of a product (scene/compose.h).
  ir::Hash key;
  bool has_3d = false;  // it draws in the 3D pass
};
Shown shown_by(const scene::FrameDescription&);

// Each of `frames`, on as many threads as help. Nothing, with the reason, when one has no description. The curves they draw
// unresolved go to `loose`.
std::optional<std::vector<Shown>> describe_frames(const std::shared_ptr<const scene::OpenedScene>&,
                                                  std::span<const std::int64_t> frames, const eval::Shutter&, ir::Diagnostics&,
                                                  eval::LooseCurves& loose);
void add_loose(const scene::FrameDescription&, std::int64_t frame, eval::LooseCurves& to);
// What is said of them, once for each curve (PLOT_APPROXIMATE), over the frames of [first, end).
void report_loose(const dl::PackageFrames&, const eval::LooseCurves&, ir::Diagnostics&, std::int64_t first = 0,
                  std::int64_t end = std::numeric_limits<std::int64_t>::max());

// What a video asks of its packages before one of their frames is drawn. A plan leaves it here, so the chunks that follow
// it, a film's of many packages, open no package but to draw it.
struct PackageFacts {
  std::int64_t frames = 0;
  std::array<double, 2> frame_size = {};
  std::array<std::int64_t, 2> rate = {};  // as the package has it (rate_of)
};
PackageFacts facts_of(const dl::PackageFrames&);
std::optional<PackageFacts> facts_of(const ir::Hash& package);  // one of the last few thousand

struct PlannedFrames {
  std::vector<ir::Hash> keys;  // of every frame (Shown::key)
  eval::LooseCurves loose;     // the curves they draw unresolved
  std::shared_ptr<const render::exprnodes::Package> formulas;  // render/source's formulas_of
};
using PackagePlan = std::shared_ptr<const PlannedFrames>;
// Remembered for some five hours of frames: they follow from the package and the shutter as it is drawn, so a master run
// again, resumed, or made at another size does not describe a long video twice. Nothing where a frame has no description.
PackagePlan plan_of(const dl::PackageFrames&, const eval::Shutter&, ir::Diagnostics&);
PackagePlan plan_of(const PackageFile&, const eval::Shutter&, ir::Diagnostics&);

}  // namespace palladion::daemon::jobs::detail
