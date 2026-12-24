// Tier 1's shared path (C1 FD10, gate K6.a) and its output, contract Y10 (owner K6; C4 and C5 take it
// over through the interface ledger). The frame entry point (palladion/render/frame/frame.h) drives
// it; nothing else needs to.
//
// Per shutter step: opaque geometry at 4x with reversed Z (depth 1 near, 0 far), exact transparency
// and the 3D resolve of root I4 into Y10, by the preset's variant of `tier1.transparency` (FD8):
//   abuf_px_cs  an opaque forward pass; a per-pixel A-buffer, its list resolve fused with the 3D
//               resolve in one compute pass, no count pass; on Metal the build is gated to one sample
//               per fragment. Every backend.
//   tile        Metal 4 tile memory (S3's `tiler`, src/tile_mtl.mm): per band one native pass holds the
//               opaque geometry, per-sample fragment lists in tile memory with an exact overflow list
//               in device memory, and a tile kernel resolving them into Y10; its 4x attachments are
//               memoryless. Its sample and pixel arithmetic is the shared path's own Slang
//               (shaders/tier1/tier1_list.slang), so it writes the same Y10 except where the
//               unresolved-sample store's slots are taken in another order (edge indices and the
//               store's layout differ; what they hold per pixel does not). Measured bit-identical to
//               abuf_px_cs in every frame the tests compare; FD15 asks within one code.
// Both refuse a sample list longer than 4096 fragments (abuf_px_cs counts a pixel's list, tile a
// sample's).
//
// Ties at equal depth (snapshot.fbs: at equal depth as computed the later draw is in front, then the
// sub-element), and exactly where they hold:
//   layers of one card        every layer's depth is the card's plane's, made once per card and step
//                             from its matrix alone (tier1.cpp, card_depth_plane) and evaluated in one
//                             fixed order (tier1_depth.slang): the same bits for each at every sample, on
//                             every device and whatever compiled it: the card's content paints in its
//                             draw order, always (K6.g).
//   cards with one transform  the same plane, the same bits: the later card, always.
//   opaque vs opaque          the rasteriser's depth on both, test GreaterEqual: the later draw where
//                             the two rasterised depths are equal (the same triangles: always).
//   translucent vs translucent  each depth from its own primitive's depth plane (msaa.slang): the later
//                             draw where the two planes come out bit-equal (the same triangles;
//                             surfaces parallel to the image plane). Where coplanar surfaces are tilted
//                             and drawn by different primitives or transforms, the per-sample rounding
//                             of each depth decides, deterministically per device and preset, not
//                             across devices:
//                               - two meshes;
//                               - a mesh and a card;
//                               - two cards whose plane matrices differ.
//   opaque vs translucent     the translucent depth from its plane (a card's from the card's), the opaque
//                             from the rasteriser: the later draw where the two representations agree
//                             (surfaces parallel to the image plane, whose depth is one constant: the
//                             fixtures' quads); elsewhere (tilted coplanar surfaces) the per-sample
//                             rounding of the two decides, deterministically per device. Making them
//                             agree would need the opaque pass to write shader depth, which costs early
//                             Z (S3's mechanism; residue).
//
// Y10, per pixel of the output size (textures single-sample, sampled and storage, copy source):
//   ow      RGBA16Float  O3 (rgb), W3 (a)
//   s       RGBA16Float  S3 (rgb), 0
//   edge    R32Uint      0 when the pixel's 4 samples are equal, else 1 + its index in `store`
//   entity  R32Uint      FD5 at 3D sample 0: the frontmost translucent layer with alpha > 0 there,
//                        else the opaque draw, else 0 (the draw's entity index, a card glyph's own
//                        Draw2D.entity or else its card's; never read for colour)
//   depth   R32Float     the opaque depth at sample 0, reversed (1 at near, 0 far and where nothing is)
//   store   storage buffer, per unresolved pixel 64 bytes: for each sample s = 0..3, four words of two
//           halves each: (O.r | O.g << 16), (O.b | W << 16), (S.r | S.g << 16), (S.b)
// For a sample, in root I4's terms: o_s = O, a_s = 1 - W, (1 - a_s) L_s = S. A pixel whose samples
// are equal holds them in ow and s as they are; one whose samples differ holds their mean there (in
// sample order, rounded once) and its samples in the store. Every value is a half rounded to
// nearest even before it is stored. Units: O is display-linear; S is scene radiance in nits times
// the exposure 1 / (1.2 x 2^EV100) ("pre-exposed"), so the view transform takes S / W as it is.
// Range: every stored value is a finite half, so pre-exposed radiance (and any O or S) above 65504
// is clamped to 65504 when it is stored, before a translucent layer's transmittance attenuates it
// in a later sum (S3's representation; a view transform that needs more headroom needs another).
// The background, display-referred and opaque, is the layer behind all 3D content: a sample adds
// T x dec(background) to O, T its transmittance through the 3D content in front.
//
// Shading (thin, FD10; C5 replaces it with OpenPBR). A material's numbers are held to 0 .. 1 at each point, its
// emission to 0 and up. DisplayReferred draws show base_color.rgb as
// display-linear colour with alpha base_color.a, unlit, emission ignored. A SceneReferred draw's
// radiance is emission + E_env (c_diff (1 - M) + M m) + sum over lights of f(l, v) E_l (n . l), with
// c_diff = base (1 - metalness), f0 = lerp(0.04, base, metalness), alpha = max(roughness^2, 0.002),
// F = f0 + (1 - f0)(1 - v . h)^5, f = (1 - M) c_diff / pi + F D V m, M the share of an even light that
// one bounce mirrors towards v, so that the matte part gets what it leaves of any light, and
// m = 1 + f0 (1 / W - 1) q / (1 - f0 (1 - q)), W being M for f0 = 1 and q its root, what the bounces after
// it multiply that by (shaders/common/palladion/mirrored.slang), D the GGX distribution and V the
// height-correlated Smith visibility with 1 / (4 (n . l)(n . v)) folded in, E_l the light's colour
// times its illuminance in lux, E_env the constant environment's radiance; a translucent draw
// premultiplies that by base_color.a (straight alpha). An opaque draw ignores base_color.a. v points
// to the camera's position (perspective) or along the camera's +Z (orthographic). Back faces are
// culled unless the draw is double-sided, which shades them with the normal flipped.
//
// Cards (FD10, snapshot.fbs InWorldCard): each Draw2D of a card is a quad on the card's plane, both
// faces drawn, after the translucent meshes, riding the transparency pass with key (card's draw
// index, its position in the card), depth the card's plane's at the sample (not the quad's own), and
// alpha = paint alpha x opacity x coverage. The plane's depth at a pixel's centre is correctly rounded
// unless the fragment's depth is smaller than the depth at the card's anchor (its origin on screen) by a
// factor of more than about 5 x 10^5; beyond that its error stays below about 2^-42 of the anchor's
// depth (for frames up to 8191 pixels a side; a larger frame lowers the factor and raises the bound). A
// sample's depth adds its offset times the slopes cut to 22 bits: up to 2^-22 of the slope times 3/8 of
// a pixel more, and a rounding (Tier1CardDepth's tests hold both bounds).
// The layers' tie at a sample rests on their sample depths coming from one compiled site with equal
// inputs (the resolve's readNode, the tile pass's tileSampleDepth). The A-buffer compares the
// last depth of a page with depths recomputed on the next walk: keep the same evaluation site on
// every page. sampleDepthAt's additions are not `precise` and Vulkan may group them differently
// at two sites (issue #2).
// Per-card data reaches a card fragment by variant: abuf_px_cs's build reads the card's records in the
// fragment (tier1_card.slang's cardDepth: the plane record the card's meta.w names); tile takes the
// plane flat from vsTileCard, which reads that record once a vertex (tier1_tile.slang). Both evaluate
// cardPlaneDepth on the same record's bits, so the variants agree bit for bit on a card's centre depth
// and slopes; a sample's depth from them is sampleDepthAt's, whose grouping is per compiled site.
// Coverage (K6.h; tier1_card.slang) is the area of the glyph's path inside the pixel's footprint on the
// card, the cubic segments converted to quadratics within 1/8192 of the path's extent; a fragment of
// alpha 0 adds no layer. The footprint is first-order: the parallelogram the pixel's centre and its
// derivatives span, both from the glyph's pixel map (internal.h, card_glyph_map: the inverse homography,
// composed per step in double and evaluated in the fragment with exact products and compensated sums to
// the path point as hi + lo, about 2^-44 of itself, tier1_card_map.slang), not the rasteriser's
// interpolation, so the variants and the backends evaluate the same function and a glyph edge the scene
// puts on the pixel grid stays on it at any distance from the card's origin. The glyph map and the
// card's quad and depth plane are two roundings of one matrix: the map is composed from the card's
// plane-to-clip matrix in double, the quad and the depth plane read its float copy (so K6.g's ties and
// the tile depth keep their bits). The two place a point apart by an amount of the order of 2^-24 of its
// distance in pixels from the card's origin (an estimate, not a bound; for example 1e-4 of a pixel 1600
// pixels out at 4K), and a map composed from the float copy left that sliver beside grid-aligned edges,
// so they stay separate. On Metal the map's point and derivatives are the CPU mirror's bits (as measured
// on the M2 Pro). On Vulkan, under its stated precision (division within 2.5 ULP) and assuming round to
// nearest, a fused fma and no subnormal intermediate (|P| |w| >= 2^-78), the point is within 36 x 2^-47
// of itself of the CPU's, the bound CardMapGpu (tests/card_depth_gpu_test.cpp) derives and holds; a
// device whose fma rounds its product (the specification allows it) exceeds it by five orders, so that
// test detects one. Coverage
// is continuous in the card's pose (it never switches between two values as a feature crosses a pixel's
// centre) and exact for an affine view. Under perspective it is within about 0.005 of the exact area of
// the true footprint (the pixel's square through the homography) on text more than 10 degrees from
// edge-on; nearer, the parallelogram departs from the true footprint, up to about 0.06 on text
// (measured 1.7 degrees from edge-on) and 0.14 on a one-pixel sliver of a card's backing (K6.h report),
// still continuous in time. Its float32 arithmetic is within about 5e-5 of the same computation in
// double at any coverage (on a footprint 1:3000 thin); where no curve enters the footprint it reaches 0
// or the full area through a compensated sum that cancels to within about 1e-12, and a coverage within
// 2^-14 of 0 or 1 is taken as 0 or 1, so a glyph never claims a pixel it does not reach
// (tier1_card.slang's kCardCoverageSnap gives the bound and what is left). Work: per fragment, the
// curves of the horizontal bands its footprint spans (at most 8), each a few dozen operations, four
// edge integrals for one near the footprint; a band's walk stops at the first curve left of it.
// Limits: non-zero fill takes the footprint's mean winding number, clamped to 1, and even-odd its
// triangle wave, so a pixel where a path's own contours overlap (winding 2), or where two disjoint
// contours of opposite winding meet, is mis-covered, and under even-odd a footprint inside hundreds of
// nested contours can keep its parity's rounding (a coverage of about 2^-14); a glyph whose path units
// make a pixel's derivative along y below 2^-63 of the other is not drawn (issue #2: none is a scene's
// input); the coverage's arithmetic contracts as each compilation chooses on Metal (Slang emits nothing
// for precise there), so two pipelines may differ in a coverage's last bits (issue #2; none is compared
// bit for bit); and two glyphs of a card sharing a pixel composite
// as layers, a + b - ab where the area they cover is a + b, about 7 codes short at 7 pixels an em
// (issue #2), which Tier 0 does not do (it resolves such pixels per sample, strips.h).
// A DisplayReferred card shows its paint as
// display-linear colour (sRGB-decoded); a SceneReferred one is lit as a surface of the paint's colour,
// roughness 1, no metal, the card's +Z its normal. Fills only, solid paints only.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include "palladion/ir/diagnostics.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/schema.h"
#include "palladion/render/expr/prepass.h"
#include "palladion/rhi/preset.h"
#include "palladion/rhi/rhi.h"

namespace palladion::render::tier1 {

inline constexpr std::string_view kTransparencyPass = "tier1.transparency";
inline constexpr std::string_view kAbufPxCs = "abuf_px_cs";
inline constexpr std::string_view kTile = "tile";

// Registers Tier 1's pass variants and the built-in presets' preference lines (rhi/preset.h):
// `tier1.transparency` has `abuf_px_cs` (both backends) and `tile` (Metal with tile memory); Vulkan
// presets list abuf_px_cs, Metal presets tile then abuf_px_cs (FD8).
void registerTier1Variants(rhi::VariantRegistry&);

// The bytes of a resource the snapshot names by hash (a MeshData), or an empty span when absent.
using ResourceFn = std::function<std::span<const std::uint8_t>(const ir::Hash&)>;

// What Tier 1 refuses, as diagnostics (cpp/ir/diagnostics/k6.toml); thrown by prepare.
struct Refused : std::exception {
  explicit Refused(ir::Diagnostics d);
  const char* what() const noexcept override { return message.c_str(); }
  ir::Diagnostics diagnostics;
  std::string message;
};

// Y10 (header). Owned by the Tier1Pass, one set shared by every frame slot: it holds a step from the
// commands record() recorded for it until the next record() of any slot, so a reader records its
// reads right after the step (the frame entry point's capture seam, frame.h), never after finish.
struct Resolved3D {
  rhi::Texture* ow = nullptr;
  rhi::Texture* s = nullptr;
  rhi::Texture* edge = nullptr;
  rhi::Texture* entity = nullptr;
  rhi::Texture* depth = nullptr;
  rhi::Buffer* store = nullptr;
  std::uint32_t width = 0, height = 0;
};

struct Limits {
  std::uint64_t binding_limit = 0;   // bytes one storage binding may hold, below the device's (0: the device's)
  std::uint64_t initial_nodes = 0;   // A-buffer nodes to start with (0: one per pixel)
  std::uint64_t initial_store = 0;   // unresolved-sample store, in pixels, to start with (0: 1/16 of the pixels)
  std::uint64_t mesh_cache_bytes = 512ull << 20;  // meshes kept past their frames up to this (a Prepared pins its own)
  // Tests only (K6.e), for the first frame's recordings (its later ones start at 0): each node
  // allocation counter starts at test_counter_seed, as if that many allocations had been asked for,
  // and the low word of its refusal count at test_refused_seed, as if that many had been refused; a
  // test reaches the counter's 32-bit wrap and the refusal count's carry with seeds near 2^32 and no
  // 4 billion fragments.
  std::uint32_t test_counter_seed = 0;
  std::uint32_t test_refused_seed = 0;
  // Tests only (K6.f): shade every frame through the loop over the step's light count, never a form
  // compiled for the count, so a test can hold the two bit-identical.
  bool test_dynamic_lights = false;
};

// A frame's Tier-1 work after prepare: what record() uploads and draws. Opaque to callers. It pins
// the meshes it draws in the pass's cache until it is destroyed, so keep it until the frame's last
// record (a re-record after an overflow included).
struct Prepared;
struct PreparedDeleter {
  void operator()(Prepared*) const;
};
using PreparedPtr = std::unique_ptr<Prepared, PreparedDeleter>;

// What a recorded frame asked of the pools, read once its submission completed.
struct Usage {
  std::uint64_t nodes = 0;            // the most nodes one band of one step asked for
  std::uint64_t unresolved = 0;       // the most unresolved pixels of one step
  std::uint32_t max_layers = 0;       // the most layers composited at one sample
  std::uint64_t issued = 0;           // the most nodes one node counter issued (from where it started)
  std::uint64_t refused = 0;          // the allocations the node counters refused, summed (as their words read)
  bool overflow = false;              // a pool was too small: the frame is not exact and is recorded again
};

// The passes of a 3D step, for the frame's per-pass GPU times (frame.h, FrameOptions::passes).
// abuf_px_cs records Opaque, then per band Build and Resolve; tile records per band Tile (the opaque
// geometry, the lists and their resolve in tile memory) and TileDepth.
enum class Phase : std::uint8_t { Opaque, Build, Resolve, Tile, TileDepth };
// Called by record around each of those passes, on the recording thread, with the step's encoder
// and no pass open: begin before the pass, end after it. It may write timestamps and nothing else.
class PassTimer {
 public:
  virtual ~PassTimer() = default;
  virtual void begin(rhi::CommandEncoder&, Phase) = 0;
  virtual void end(rhi::CommandEncoder&, Phase) = 0;
};

class Tier1Pass {
 public:
  // Pipelines for `device` and targets for `width` x `height` (the preset's output); `slots` frames
  // in flight. Throws std::runtime_error when the device lacks what the pass needs (4x samples,
  // 32-wide subgroups) or refuses a pipeline; Refused (TIER1_POOL_EXHAUSTED) when one storage binding
  // (Limits::binding_limit, else the device's) holds not even the node pool's sentinel (one node; one
  // per tile stripe) or, for abuf_px_cs, the list heads (4 bytes a pixel).
  // `evaluator`: the expression pre-pass's, from the resolved preset (FD8, FD11), for KernelGeometry.
  Tier1Pass(rhi::Device& device, std::uint32_t width, std::uint32_t height, std::uint32_t slots, Limits = {},
            std::string_view variant = kAbufPxCs, expr::Evaluator evaluator = expr::Evaluator::Tape);
  ~Tier1Pass();
  Tier1Pass(const Tier1Pass&) = delete;
  Tier1Pass& operator=(const Tier1Pass&) = delete;

  // Whether the snapshot's Tier-1 section has content (draws or cards): an empty one runs no 3D pass
  // (FD6), and the caller does not call prepare.
  static bool has_content(const schema::FrameSnapshot&);
  // Whether any draw is SceneReferred: only then does a pixel depend on the view transform.
  static bool reads_view_transform(const schema::FrameSnapshot&);
  // The background as every pass holds it: dec(background) per channel, display-linear, rounded to
  // the nearest half, so a pixel no 3D content touches has the same backdrop with and without a 3D
  // pass (C1 FD9: no pixel changes code on the frame a 3D object appears elsewhere).
  static std::array<float, 3> background_linear(const schema::ViewSection&);

  // The CPU half of a frame: draw records per step, meshes uploaded (cached by hash), each
  // KernelGeometry's surface prepared for the pre-pass (K8, Y7: its ExprGraph resource by hash;
  // under a kernel preset its kernel compiles now, or was compiled for its structure before), lights
  // and exposure; each card's glyph records, with the Slug data of their paths (built once per path
  // hash and cached). `snapshot` has passed validate_snapshot for `shutter_steps`. Throws Refused for
  // what this build does not draw (a card draw it cannot fill, TIER1_CARD_UNSUPPORTED; more than 8
  // lights; more than 65535 draws and cards), for a mesh, path or kernel resource missing or
  // malformed (TIER1_RESOURCE_INVALID) and for a KernelGeometry the pre-pass refuses
  // (TIER1_KERNEL_GEOMETRY_INVALID).
  PreparedPtr prepare(const schema::FrameSnapshot& snapshot, std::uint32_t shutter_steps, const ResourceFn& resources);
  // The number of distinct 3D steps: 1 when every per-step vector of the view and the Tier-1
  // section has length 1 (the 3D result is the same at every step), else the shutter steps.
  static std::uint32_t steps_3d(const Prepared&);

  // Records the pre-pass of the frame's KernelGeometry draws into `encoder` (nothing without one)
  // and points their draws at its streams, which are drawn as given (FD11: a non-finite position's
  // triangles are already degenerate). Once per submission of the frame, before its steps are
  // recorded into that submission: the pre-pass rewrites a surface's streams at every recording.
  // Every job was checked by prepare; throws std::runtime_error, carrying the pre-pass's reason, when
  // the device fails one (a buffer, bind group or pass it does not create).
  void prepass(rhi::CommandEncoder& encoder, Prepared&);
  // Uploads the frame's records into the slot (call before recording any step of it, and again
  // before recording it again after an overflow).
  void begin(std::uint32_t slot, const Prepared&);
  // Records step `step` (< steps_3d) into the open encoder; returns Y10, which holds that step until
  // the next record. Writes the step's pool counters into the slot's readback. `timer`, when given,
  // is called around each pass of the step (Phase).
  const Resolved3D& record(rhi::CommandEncoder&, std::uint32_t slot, const Prepared&, std::uint32_t step,
                           PassTimer* timer = nullptr);
  // After the frame's last submission completed: what it asked of the pools. On an overflow the
  // pools grow (or the A-buffer build splits into more horizontal bands) for the next record, and
  // the capacities carry over to later frames. Throws Refused: TIER1_POOL_EXHAUSTED when the frame
  // cannot be made exact within one storage binding, TIER1_LAYERS_EXCEEDED when a pixel's list is
  // longer than the resolve walks (4096 fragments). Throws std::runtime_error when the device refuses
  // the counters' readback (a failed submission, rhi.h's mapRead).
  Usage check(std::uint32_t slot);

  // Makes the card-only pipelines (abuf_px_cs's card build, the tile variant's card pipeline) if they
  // are not made; prepare() calls it for a snapshot with a card. The constructor makes none: a pass
  // that has seen no card holds no card pipeline. On the L4, the mesh build pass of a frame without a
  // card was 0.10 ms (2.5%) slower while this gate's card build pipeline merely existed, with that
  // pass's shaders byte-identical (K6.h report; the cause inside the driver is unknown, and a scene
  // with cards still pays it). Throws std::runtime_error when the device refuses a pipeline.
  void make_card_pipelines();
  // How many times the card-only pipelines were made: 0 until a card, then 1 (tests).
  std::uint32_t card_pipelines_made() const;

  // The expression pre-pass's counters since the pass was made (all zero until a frame with a
  // KernelGeometry draw made the pre-pass): a frame's evaluations by each evaluator are their change
  // across its prepass() calls.
  expr::PrepassStats prepass_stats() const;

  const Resolved3D& y10() const;
  std::uint32_t bands() const;
  std::uint64_t node_capacity() const;
  std::uint64_t store_capacity() const;
  // Device memory the pass holds now, by its own allocations (textures at their texel size, sample
  // count included; a memoryless attachment holds none): its targets, Y10 and the store, the node
  // pool and the A-buffer's heads. Meshes, per-slot records and pipelines are not counted.
  std::uint64_t device_bytes() const;
  // Whether the mesh cache holds the mesh `hash` (tests: pinning and eviction).
  bool caches_mesh(const ir::Hash& hash) const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace palladion::render::tier1
