// W-3d, the Wave-0 3D workload (Phase 1 S3, gen/w3d_gen.cpp), regenerated as FrameSnapshots for the
// production frame pipeline (C1 K6.b; FD16's rows measure it). Everything is synthetic: S3's
// geometry and motion (a ground grid, three axis bars, an emissive sphere on an orbit, eight
// translucent lit surfaces of 4k to 520k triangles, two coplanar panes), with labels of this tool's
// own words set by the typesetting library (Palladion Text, GUST-licensed: Y6) on in-world cards
// that face an orbiting camera, and a Screen overlay of a panel, a title and a progress bar.
//
// A frame is `steps` shutter steps over `shutter` of the frame interval; the camera, the moving
// draws, the cards and the bar move every step, and static draws collapse to one model matrix
// (snapshot.fbs). Coordinates are view-relative: the world's origin is the camera at the frame's
// first step.
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/ir/hash.h"

namespace palladion::perf::w3d {

struct Options {
  bool freeze = false, renumber = false;
  std::uint32_t frames = 120;  // S3's range: two seconds at 60 frames a second
  std::uint32_t fps = 60;
  std::uint32_t steps = 8;     // shutter steps a frame
  double shutter = 0.5;        // the open fraction of the frame interval
};

struct Summary {
  std::uint32_t draws = 0, translucent_draws = 0, cards = 0, glyphs = 0, overlay_draws = 0;
  std::uint64_t triangles_opaque = 0, triangles_translucent = 0;
  std::uint64_t resource_bytes = 0;
};

class Workload {
 public:
  // Builds the meshes and typesets the text (throws std::runtime_error if the library refuses it).
  explicit Workload(Options options = {});
  ~Workload();
  Workload(const Workload&) = delete;
  Workload& operator=(const Workload&) = delete;

  const Options& options() const { return opt_; }
  const Summary& summary() const { return summary_; }
  // Every resource a snapshot names (meshes, glyph paths), by hash.
  const std::map<ir::Hash, std::vector<std::uint8_t>>& resources() const { return resources_; }
  // Frame `frame`'s FrameSnapshot (root), canonical: per-step vectors collapsed where equal.
  std::vector<std::uint8_t> snapshot(std::uint32_t frame) const;
  // A root Preset for an output of width x height: 4 samples, the workload's shutter steps, sRGB.
  std::vector<std::uint8_t> preset(std::uint32_t width, std::uint32_t height, std::string_view view_transform = "AgX") const;

  struct Scene;  // the draws, cards and overlay template (w3d.cpp)

 private:
  Options opt_;
  Summary summary_;
  std::map<ir::Hash, std::vector<std::uint8_t>> resources_;
  std::unique_ptr<Scene> scene_;
};

}  // namespace palladion::perf::w3d
