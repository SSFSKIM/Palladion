// C12 N4: the per-frame data and executable for engine.composite. No cached image or
// previous frame participates. Set InstanceContext::frame to this frame's CompositeFrame.
#pragma once
#include "palladion/ir/output_transform.h"
#include "palladion/render/regions/regions.h"

namespace palladion::graph { struct Form; class Registry; }

namespace palladion::render::regions {

// engine.composite, its other members and the one-pass outputs read the overlay in either of two forms.
// The overlay's four packed half pairs: premultiplied sRGB RG, BA, sample alphas 01 and 23.
// Backdrop is graph::kStoredView. Both input ID planes use graph::kIds.
inline constexpr char kOverlay[] = "motion.overlay.v1";
// The same values with the empty and the flat tiles named, so that neither is written or read pixel by pixel. Two
// components of 16-byte records:
//   pixels  v1's records, of the stored tiles alone;
//   tiles   one record for each kOverlayTile-square tile, row after row, ceil(width / kOverlayTile) a row, all of them
//           written. Either v1's record of every pixel of the tile (zeros: nothing drawn), or a stored tile's
//           {kOverlayStored, first, 0, 0}: its pixel (x, y) is pixels[first + kOverlayTile * y + x], x and y counted from
//           its corner. Or, where every pixel of the tile is opaque, {kOverlayOpaque, first, 0, 0}: then only RG and BA
//           are held, two pixels in a record, that pixel's from byte 16 first + 8 (kOverlayTile y + x) on. No finite
//           record begins with either word.
// Every other place of `pixels` is undefined (those of a stored tile past the picture's edge too), and the producer may
// put stored tiles in any order at any places: a reader takes no address from anything but the tile's record, and names
// both components. shaders/regions/overlay_record.slang is that read.
inline constexpr char kOverlayTiled[] = "motion.overlay.v2";
inline constexpr U kOverlayTile = 16, kOverlayStored = ~0u, kOverlayOpaque = ~1u;
enum OverlayComponent : U { OverlayPixels, OverlayTiles };
constexpr std::uint64_t overlay_tiles(U width, U height) {
  return (std::uint64_t(width) + kOverlayTile - 1) / kOverlayTile * ((std::uint64_t(height) + kOverlayTile - 1) / kOverlayTile);
}
constexpr std::uint64_t overlay_tile_bytes(U width, U height) { return overlay_tiles(width, height) * 16; }
/// Room for every tile stored.
constexpr std::uint64_t overlay_pixel_bytes(U width, U height) {
  return overlay_tiles(width, height) * kOverlayTile * kOverlayTile * 16;
}
/// The form as register_composite adds it, for a producer that is registered without the composite.
graph::Form overlay_tiled_form();
graph::Form picture_form();
inline constexpr char kPicture[] = "motion.display-linear.v1";  // RGBA32Float
// What a package's effect makes of the picture (cpp/render/package), RGBA16Float: whoever reads the picture reads either.
inline constexpr char kPackagePicture[] = "package.picture.v1";
// And what a frame's layers in the world are laid down in (cpp/render/world2d), the same but for how it is made: in the
// frame's own unit (graph::Form::together), because all the parts that it reads would else need units before its own.
inline constexpr char kWorldPicture[] = "world2d.picture.v1";
/// Both forms, for whoever writes or reads one: once in a registry, whichever of them is registered first.
void add_package_picture(graph::Registry& r);
/// All that a reader of the picture reads.
std::vector<std::string> picture_forms();
// What a shader of the package paints a draw of the overlay with (graph::kPackagePaint): its pixels row after row, two words each,
// premultiplied and encoded, 16 bits a number.
inline constexpr char kShaderPaint[] = "package.paint.v1";
void add_shader_paint(graph::Registry& r);
inline constexpr char kPicking[] = "motion.picking.v1";         // uint32 Readback

// Only a Tier 0 resolve with the same settings across the shutter may
// derive locality from the description. Other producers use the full fold.
enum class OverlaySource { Unknown, Tier0 };

class CompositeFrame {
 public:
  virtual ~CompositeFrame() = default;
  // The same validated description and settings as build_today and the resolved preset.
  // Default: the general full-extent oracle. With restrict, specialize held
  // overlays even if the view changes everywhere. Bounds are optional and
  // only valid for local primary visibility. Opening IDs remain full.
  CompositeFrame(const scene::FrameDescription&, const schema::PresetSettingsT&,
                 const Footprint& bounds = {}, bool restrict = false,
                 OverlaySource source = OverlaySource::Unknown);
  U width() const { return width_; }
  U height() const { return height_; }
  U steps() const { return steps_; }
  U view() const { return view_; }
  // The view transform in a pushed block's flags, and that it sees its light by an exposure (compose_step.slang, EXPOSED).
  U look() const { return view_ | (above_ ? 0x40 : 0) | (view_ && exposed_ ? 0x80 : 0); }
  bool finished() const { return exposed_ || above_; }  // whether it is light that a finish has still to make a picture of
  bool plain() const { return plain_; }  // FrameDescription::plain
  ir::OutputTransform output() const { return output_; }  // the video's, which the output kinds alone read
  bool single_run() const { return single_run_; }
  bool local() const { return !tiles_.empty(); }
  U active() const { return active_; }
  std::uint64_t run_bytes() const;
  std::span<const U> tiles() const { return tiles_; }
  // Whole for a dense fold, otherwise the clipped enclosure of exactly
  // the tiles visited by intermediate passes, including overlay changes.
  // Whoever states this box as what it reads of a view (graph::Executable::input_region) promises to read only the
  // active tiles in it, since the view may leave the others unwritten.
  Rect middle_bounds() const { return local() ? middle_ : Rect{0, 0, width_, height_}; }

 private:
  U width_, height_, steps_, view_, active_ = 0;
  ir::OutputTransform output_ = ir::OutputTransform::Srgb;
  bool single_run_ = false, exposed_ = false, above_ = false, plain_ = false;
  Rect middle_{};
  std::vector<U> tiles_;  // one-based run slots by tile, then compact tile indices
};

// On a registry with register_today_kinds and register_engine_forms. The view and
// overlay producers and output sink are independent registrations.
// A declaration, not permission to discard: graph grants a smaller input
// only to private recyclable producers with this fold as sole reader.
enum class ViewReads { Whole, ActiveTiles };
void register_composite(graph::Registry&, ViewReads = ViewReads::Whole);
// After register_composite: more members of its identity group, motion.composite.views8 and motion.composite.views4,
// which add up to that many steps in each pass. Each pass holds its steps' views at once, where the first member reads
// one after another and so lets them share storage. A shutter of more steps writes the running sums once between two
// passes, and one of no more steps never; writing them after every step is most of the first member's time. The first
// member stays the group's default; a graph::Chooser picks another.
inline constexpr U kViewsPerPass[] = {8, 4};
void register_composite_views(graph::Registry&, ViewReads = ViewReads::Whole);

}  // namespace palladion::render::regions
