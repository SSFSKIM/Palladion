// C12 N4: the per-frame data and executable for engine.composite. No cached image or
// previous frame participates. Set InstanceContext::frame to this frame's CompositeFrame.
#pragma once
#include "palladion/render/regions/regions.h"

namespace palladion::scene { class PathBounds; }
namespace palladion::graph { class Registry; }

namespace palladion::render::regions {

// The overlay's four packed half pairs: premultiplied sRGB RG, BA, sample alphas 01 and 23.
// Backdrop is graph::kY10. Both input ID planes use graph::kIds.
inline constexpr char kOverlay[] = "motion.overlay.v1";
inline constexpr char kPicture[] = "motion.display-linear.v1";  // RGBA32Float
inline constexpr char kPicking[] = "motion.picking.v1";         // uint32 Readback

// Only a Tier 0 resolve with the same settings across the shutter may
// derive locality from the description. Other producers use the full fold.
// Standard64 additionally promises the standard pattern, 0.05 px tolerance and 64-wide strips.
// WidthNeutral also promises exact 8-wide equivalence for every pose (FD8).
// This allows marking at motion-tile granularity even when dispatching at 64.
enum class OverlaySource { Unknown, Tier0, Tier0Standard64, Tier0WidthNeutral };

class CompositeFrame {
 public:
  virtual ~CompositeFrame() = default;
  // The same validated description and settings as build_today and the resolved preset.
  // Default: the general full-extent oracle. With restrict, specialize held
  // overlays even if the view changes everywhere. Bounds are optional and
  // only valid for local primary visibility. Opening IDs remain full.
  // Optional whole-path bounds are borrowed only during construction.
  // The producer must resolve the description's resource hashes unchanged.
  CompositeFrame(const scene::FrameDescription&, const schema::PresetSettingsT&,
                 const Footprint& bounds = {}, bool restrict = false,
                 OverlaySource source = OverlaySource::Unknown, const scene::PathBounds* paths = nullptr);
  U width() const { return width_; }
  U height() const { return height_; }
  U steps() const { return steps_; }
  U view() const { return view_; }
  bool single_run() const { return single_run_; }
  bool local() const { return !tiles_.empty(); }
  U active() const { return active_; }
  std::uint64_t run_bytes() const;
  std::span<const U> tiles() const { return tiles_; }

 private:
  U width_, height_, steps_, view_, active_ = 0;
  bool single_run_ = false;
  std::vector<U> tiles_;  // one-based run slots by tile, then compact tile indices
};

// On a registry with register_today_kinds and register_engine_forms. The view and
// overlay producers and output sink are independent registrations.
void register_composite(graph::Registry&);

}  // namespace palladion::render::regions
