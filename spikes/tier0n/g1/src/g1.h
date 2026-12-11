// G1: production Tier 0's strip builder (StripBuilder, hybrid64) on the GPU, computing the same strip buffer
// byte for byte (spikes/tier0n/notes/g1.md). A frame uploads its draw records (path id, device transform, colour,
// rule, entity) and the frame constants, runs the kernels, and leaves production's strip buffer (tiles, commands,
// data, paints, simple and complex lists) in GPU buffers, which production's resolve shader reads as they are.
//
// Geometry: resident (the file's paths uploaded once, draws name them by id) or per frame (each frame packs and
// uploads the paths its draws use, as a per-frame display list would carry them).
//
// Coverage reuse: everything but the paints depends only on the frame's geometry part (per draw: path, device
// transform, fill rule and whether it shows, i.e. alpha != 0 and a non-empty path, the expression production's
// prepare() drops a draw by; plus frame size, mode, wide-tile width and pattern). The host compares that part with
// the frame whose coverage the buffers hold (exactly, on the CPU) and classes the frame: Geometry (the whole
// build runs), Paint (only the paints are rewritten, at the indices the build scanned) or None (nothing changed:
// no GPU work). The coverage is one producer's product: written by one Geometry frame, read by every later frame
// until the next Geometry frame, and invalid from the moment a producer that overflowed or faulted is seen.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/strips.h"
#include "tier0n/gpu.h"

namespace tier0n::g1 {

namespace t0 = palladion::render::tier0;

enum class Regime { Resident, PerFrame };
enum class Class { Geometry, Paint, None };
const char* name(Class c);

// Production: production's binary64 canonical-edge rule (the strip buffer equals StripBuilder's). Fxp: FXP's rule
// (spikes/tier0n/fxp: segments snapped to 2^-8 px, an int64 side test, no binary64; the strip buffer equals
// FxpBuilder's with frac_bits 8 and float_setup), the rule a device without binary64 (Metal) runs.
enum class Rule { Production, Fxp };

struct Options {
  Regime regime = Regime::Resident;
  Rule rule = Rule::Production;
  uint32_t slots = 2;   // frames in flight: each has its own upload buffers (draws, constants, per-frame geometry)
  bool reuse = true;    // class frames (false: every frame is Geometry)
  bool capture = false; // copy each frame's strip buffer to its slot's readback buffer, for read()
};

struct Counts {  // per frame, read back after it completes
  uint32_t items = 0, seg_bound = 0, segs_actual = 0, pairs = 0, bucket = 0, pieces = 0, data = 0, cmds = 0,
           complex = 0, error = 0;
  uint32_t scratch = 0, data_ub = 0, span_ub = 0;
  uint32_t verbs = 0, segs = 0, tiles = 0, blocks = 0;  // flatten's verbs and kept segments, sweep tiles, blocks
  uint32_t big = 0;  // pairs the sweep gave a group of 1024 (more than 1024 keys of a kind)
  uint32_t snapped = 0;  // FXP: segments after the grid (cuts and drops included)
};

struct Frame {
  uint32_t slot = 0;
  Class cls = Class::Geometry;
  uint64_t upload_bytes = 0;  // written into GPU-visible memory for this frame
  double pack_ms = 0, key_ms = 0, upload_ms = 0;  // set_frame's CPU stages: records (and per-frame geometry)
                                                  // packed and validated; classing; buffers sized and written
};

class Builder {
 public:
  // `paths`: the file's paths (path-local float32), uploaded once in the resident regime
  Builder(gpu::Device& dev, const std::vector<palladion::curve::Path>& paths, const Options& o = {});
  ~Builder();

  // Packs one frame (a DisplayList whose draws borrow `paths`) into the next slot and classes it. The slot's
  // previous frame must have completed (slots() frames may be in flight).
  // `anchors` (optional, 4 floats a draw: a.x a.y b.x b.y): the anchor form px = M (p - a) + b (design v3, 4.3 rule 5),
  // b replacing the transform's translation; without it a = 0 and b = (e, f), which is production's apply.
  Frame set_frame(const t0::DisplayList& dl, const t0::Config& cfg, const float* anchors = nullptr);
  // Records the frame into `e` (several frames may share one encoder: a batch, recorded in set_frame order);
  // `stamps` receives (stage, timestamp index) pairs when non-null.
  void record(gpu::Encoder* e, const Frame& f, std::vector<std::pair<std::string, uint32_t>>* stamps = nullptr);
  // After the frame completed, in record order: its counts; true when the frame overflowed (the buffers were
  // grown to the sizes it reported and the coverage invalidated): it and every frame recorded after it must be
  // set and recorded again, after every frame in flight has completed.
  bool finish(const Frame& f, Counts& c);
  // The frame's strip buffer in production's form: from its slot's capture (Options::capture), or, without
  // capture, from the output buffers (valid for the last frame recorded, once it completed).
  void read(const Frame& f, t0::StripBuffer& out);
  // Forgets the coverage the buffers hold, so the next frame is Geometry.
  void invalidate();

  uint32_t slots() const;
  // device bytes held: intermediates (WORK) and the strip buffer's outputs
  uint64_t work_bytes() const;
  uint64_t out_bytes() const;
  std::string error_text(uint32_t error) const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace tier0n::g1
