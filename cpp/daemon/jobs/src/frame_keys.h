// What the frames of a scene show, by its descriptions (scene/description.h). For chunks.cpp on both paths, and for
// pictures_loop.cpp.
#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "palladion/ir/diagnostics.h"
#include "palladion/ir/hash.h"
#include "palladion/scene/frame_program.h"
#include "render_job.h"

namespace palladion::daemon::jobs::detail {

// The package's scene. On the frame loop's path the last two stay open, each with its package's bytes: a video's plan and
// its chunks, and the pictures of one package, open it once. The present renderer has no other use for it.
// Throws JobError for one that cannot be opened.
std::shared_ptr<const scene::OpenedScene> opened_scene(const dl::PackageFrames&);

struct Shown {
  // The description's digest. Frames share one when their pictures are the same; their snapshots then differ at most in
  // the last place of a product (scene/compose.h).
  ir::Hash key;
  bool has_3d = false;  // it draws in the 3D pass
};
Shown shown_by(const scene::FrameDescription&);

// Each of `frames`, on as many threads as help. Nothing, with the reason, when one has no description.
std::optional<std::vector<Shown>> describe_frames(const std::shared_ptr<const scene::OpenedScene>&,
                                                  std::span<const std::int64_t> frames, const eval::Shutter&, ir::Diagnostics&);

using FrameKeys = std::shared_ptr<const std::vector<ir::Hash>>;
// The keys of a package's every frame, those of the last few packages remembered: they follow from the package and the
// shutter as it is drawn, so a master run again, resumed, or made at another size does not describe a long video twice.
FrameKeys frame_keys(const dl::PackageFrames&, const eval::Shutter&, ir::Diagnostics&);

}  // namespace palladion::daemon::jobs::detail
