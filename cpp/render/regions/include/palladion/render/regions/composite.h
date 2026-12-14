// C12 N4: the per-frame data and executable for engine.composite. No cached image or
// previous frame participates. Set InstanceContext::frame to this frame's CompositeFrame.
#pragma once
#include <cstddef>
#include "palladion/render/regions/regions.h"

namespace palladion::graph { class Registry; struct Node; struct RecordContext; }
namespace palladion::gpu { class PassEncoder; }

namespace palladion::render::regions {

// The overlay's four packed half pairs: premultiplied sRGB RG, BA, sample alphas 01 and 23.
// Backdrop is graph::kY10. Both input ID planes use graph::kIds.
inline constexpr char kOverlay[] = "motion.overlay.v1";
inline constexpr char kPicture[] = "motion.display-linear.v1";  // RGBA32Float
inline constexpr char kPicking[] = "motion.picking.v1";         // uint32 Readback

class CompositeFrame {
 public:
  virtual ~CompositeFrame() = default;
  // The same validated description and settings as build_today and the resolved preset.
  // Default: the general full-extent oracle. With restrict, specialize held
  // overlays even if the view changes everywhere. Bounds are optional and
  // only valid for local primary visibility.
  CompositeFrame(const scene::FrameDescription&, const schema::PresetSettingsT&,
                 const Footprint& bounds = {}, bool restrict = false);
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

// One-step pointwise input for output fusions. Include composite_pixel.slang
// after the generated views. PLD_COMPOSITE_FIELDS starts at an 8-byte boundary,
// preceded by pointers/scalars, followed only by handles. Pass the typed
// PLD_COMPOSITE_INPUTS(push) to compositePixel(c, fullFrameXY).
inline constexpr std::size_t kCompositeInputBytes = 64, kCompositeInputAlignment = 8;
std::size_t composite_table_bytes(const CompositeFrame&);
void write_composite_tables(const CompositeFrame&, const graph::Node&, std::span<std::byte>);

// Six consecutive use templates at first_use: tables; Y10 components 0,1,2,4;
// Y5. Keep absent uses. The destination is this recording's push subspan,
// not retained storage. No tile map or IDs. Require one step in the chain.
void write_composite_inputs(const graph::RecordContext&, gpu::PassEncoder&, U first_use, std::span<std::byte>);

// On a registry with register_today_kinds and register_engine_forms. The view and
// overlay producers and output sink are independent registrations.
void register_composite(graph::Registry&);

}  // namespace palladion::render::regions
