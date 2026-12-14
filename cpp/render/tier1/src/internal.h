// What Tier 1's sources share inside the library (tier1.h is the contract): the GPU records, a frame's
// prepared draws, the mesh cache, and the one loop that draws a list of a frame's draws.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/render/expr/prepass.h"
#include "palladion/render/regions/regions.h"
#include "palladion/render/tier1/tier1.h"

namespace palladion::render::tier1::detail {

[[noreturn]] void refuse(const ir::DiagnosticCode& code, std::string message);

// The value a half keeps of f (half16.slang's f2h then h2f, nearest even, clamped to 65504).
float round_half(float f);
std::uint16_t half_bits(float f);
double srgb_decode(double e);

// ---- GPU records (match shaders/tier1/tier1_scene.slang) ----------------------------------------

inline constexpr std::uint32_t kMaxLights = 8;
// The shading's light forms (shaders/tier1/tier1_geometry.slang, kLightsSpecialised): form n < kLightForms - 1
// is compiled for n lights (entry points fsOpaqueL<n>, fsBuild[Gated]L<n>; the tile pass's function
// constant n), the last loops over the step's count (no suffix; the tile pass's constant -1). The two
// are bit-identical (FrameGpuTest.LightFormsAreBitIdentical), so the form enters no key.
inline constexpr std::uint32_t kLightsSpecialised = 2;
inline constexpr std::uint32_t kLightForms = kLightsSpecialised + 2;
inline constexpr std::uint32_t kLightsDynamicForm = kLightForms - 1;
inline std::uint32_t light_form(std::uint32_t lights, bool force_dynamic) {
  return !force_dynamic && lights <= kLightsSpecialised ? lights : kLightsDynamicForm;
}
inline std::string light_suffix(std::uint32_t form) { return form == kLightsDynamicForm ? std::string() : "L" + std::to_string(form); }
inline constexpr std::uint32_t kFlagTranslucent = 1, kFlagDisplay = 2;
inline constexpr std::uint64_t kUniformStride = 512;

struct StepUniforms {
  float camPos[4];
  float camBack[4];
  float env[4];
  float lightDir[kMaxLights][4];
  float lightE[kMaxLights][4];
  float background[4];
  std::uint32_t size[4];
  std::uint32_t band[4];
};
static_assert(sizeof(StepUniforms) == 352 && sizeof(StepUniforms) <= kUniformStride);

struct DrawRecord {
  float mvp[16];
  float model[16];
  float normal[12];
  float base[4];
  float emission[4];
  float params[4];
  std::uint32_t meta[4];  // flags, mirrored, first entity slot; a card's: [3] the record of its depth plane
};
static_assert(sizeof(DrawRecord) == 240);

// ---- a card's depth (K6.g; shaders/tier1/tier1_depth.slang, cardPlaneDepth) ------------------------
//
// Every layer of a card lies in the card's plane, so every layer takes its depth from the plane, not
// from its own primitive: the same bits for every layer of the card at a pixel and a sample, whatever
// stage computes them, so that the layers tie exactly and the card's order decides (tier1.h, ties).
// The plane, from the card's clip matrix alone, per step, is held in a record of its own after the
// step's draws (Prepared::records; the card's record names it in meta[3]), in that record's mvp:
//   [0..3]   A1..A4, the depth's slope per pixel in x as four pieces of k significant bits, each the
//            truncation of what the ones before leave of A (to 4 k bits, A's sign)
//   [4..7]   B1..B4, likewise in y
//   [8], [9] the depth at the centre of the anchor pixel (X0, Y0), as a float and the float of what
//            it leaves (hi + lo)
//   [10]     the anchor's bits: X0 | Y0 << 16 (the card's origin projected, clamped to the frame)
//   [11]     0
//   [12],[13] the slopes a sample's offset is taken with: A and B truncated to 22 significant bits
//   [14],[15] 0
// with k = card_piece_bits(width, height). A pixel's centre depth is the compensated sum, with
// dx = px - X0, dy = py - Y0, of hi, lo and the products A1 dx, B1 dy, A2 dx, ..., B4 dy in that order:
// s = hi, e = lo, then for each product t, s' = s + t and its rounding error (TwoSum) added to e;
// z = s + e. Each product is exact (k bits by an integer below 2^(24 - k)), so contraction changes no
// bit; the expression is `precise` (SPIR-V NoContraction, which also forbids reassociation; Metal
// compiles in safe math), so its order is the order written. The sum loses only what e's own roundings
// lose (about 2^-48 of the largest partial sum), so a depth whose terms cancel, x against y or the
// slope against the anchor, keeps its bits. A sample's depth is the centre's plus the sample slopes
// times the sample's offset (odd eighths, at most 2 significant bits: exact products, 22 + 2 bits).
// An exactly edge-on card (the plane holds the view direction) takes slopes 0 and its origin's depth.
inline std::uint32_t card_piece_bits(std::uint32_t width, std::uint32_t height) {
  std::uint32_t m = std::max(width, height), bits = 0;
  while (m >> bits) ++bits;
  return std::min<std::uint32_t>(11, 24 - bits);
}
using CardPlane = std::array<float, 16>;
// The plane of a card whose plane-local -> clip matrix is `mvp` (columns), for a frame of width x height.
CardPlane card_depth_plane(const float mvp[16], std::uint32_t width, std::uint32_t height);
// The centre depth of pixel (px, py) on the plane, by the shader's arithmetic in its order (tests).
float card_centre_depth(const CardPlane& plane, int px, int py);
// The slopes a sample's offset is taken with.
inline std::array<float, 2> card_sample_slopes(const CardPlane& q) { return {q[12], q[13]}; }

// ---- a glyph's pixel map (K6.h; shaders/tier1/tier1_card.slang, cardFootprint) --------------------
//
// A card fragment's coverage is the area of its glyph's path inside the pixel's footprint (tier1_card.slang),
// so it needs the path point at the pixel's centre and how that point moves per pixel. Both come from the
// inverse of the homography from the glyph's path to the framebuffer, written per step and glyph, in
// double, into a record of the glyph's own (its CardGlyph's loc[3]): three rows x, y, w, each a function
// a dX + b dY + c of the pixel's offset (dX, dY) from the card's anchor pixel (card_anchor, the depth
// plane's), in the depth plane's layout (card_depth_plane: four k-bit pieces of a, four of b, c as
// hi + lo, the anchor's bits), with (x w, y w, w) the path point, w > 0 where the plane is in front of
// the camera. The fragment evaluates each row exactly as cardPlaneDepth does (exact products, a
// compensated sum, so no contraction changes a bit) to a value hi + lo, divides with one fma to the
// path point as hi + lo, and the curve test takes a curve point less that point in two steps. The point
// is thus placed to about 2^-44 of itself, the same function in both variants and on both backends,
// and a glyph edge on a pixel boundary leaves the pixel beside it no residue that grows with its distance
// from any origin. A card whose plane holds the eye (edge-on) has no map (all zeros): its fragments
// cover nothing.
using CardGlyphMap = std::array<CardPlane, 3>;
// The map is composed from the card's plane-local -> clip matrix in double, as the frame composes it
// (projection, view and the card's plane), not from the float mvp the quad and the depth plane read:
// that rounding, 2^-24 of each entry, would move an edge the scene puts on the pixel grid by about
// 2^-24 of its distance in pixels from the card's origin (1e-4 of a pixel 1600 pixels out at 4K) and
// leave that sliver in the pixel beside it. The anchor is the depth plane's (card_anchor of the float
// mvp), which the tile variant's depth shares.
CardGlyphMap card_glyph_map(const double mvp[16], const float xf[6], std::uint32_t width, std::uint32_t height,
                            std::array<std::uint32_t, 2> anchor);
// The same from a float mvp, with its own anchor (tests).
CardGlyphMap card_glyph_map(const float mvp[16], const float xf[6], std::uint32_t width, std::uint32_t height);
// The card's anchor pixel (X0, Y0): its origin projected, clamped to the frame (card_depth_plane's).
std::array<std::uint32_t, 2> card_anchor(const float mvp[16], std::uint32_t width, std::uint32_t height);
// The shader's path point (hi + lo) and its derivatives per pixel (d/dX, then d/dY) at pixel (px, py),
// by its arithmetic in its order (tests); ok false behind the camera or edge-on.
struct CardGlyphPoint {
  std::array<float, 2> hi{}, lo{};
  std::array<float, 4> d{};
  bool ok = false;
};
CardGlyphPoint card_glyph_point(const CardGlyphMap& m, int px, int py);
// The three rows x, y, w at pixel (px, py) as hi + lo, by tier1_card_map.slang's cardRow (tests).
using CardGlyphRows = std::array<std::array<float, 2>, 3>;
CardGlyphRows card_glyph_rows(const CardGlyphMap& m, int px, int py);

// One Draw2D of an in-world card (shaders/tier1/tier1_card.slang's CardGlyph).
struct CardGlyph {
  float xf[4];    // a, b, c, d: path-local -> card plane
  float xfe[4];   // e, f; 0, 0
  float box[4];   // the quad, path-local: the curves' bounds, padded for the coverage filter
  float band[4];  // horizontal bands: index = y scale + offset (scale, offset); band j from y0 + j h (y0, h)
  float color[4]; // display-linear colour (DisplayReferred) or base colour (SceneReferred); paint alpha x opacity
  std::uint32_t loc[4];   // first curve, first band word, horizontal bands, its pixel map's record
  std::uint32_t meta[4];  // the card's draw, the sub-element, 1 for even-odd
};
static_assert(sizeof(CardGlyph) == 112);

// ---- meshes ---------------------------------------------------------------------------------

// A cached mesh, shared by the cache and every Prepared that draws it (a pin): its buffers go when
// the last holder lets go (released by the device once the submissions that read them completed).
struct Mesh {
  using Box = regions::Box;
  std::vector<Box> boxes;
  rhi::Device& dev;
  rhi::Buffer* vertices = nullptr;  // position, normal: 24 bytes a vertex
  rhi::Buffer* indices = nullptr;   // uint32
  std::uint32_t index_count = 0;
  std::uint64_t bytes = 0;
  std::uint64_t last_used = 0;
  explicit Mesh(rhi::Device& d) : dev(d) {}
  Mesh(const Mesh&) = delete;
  Mesh& operator=(const Mesh&) = delete;
  ~Mesh();
};

// MeshData resources by hash, verified and uploaded once, kept up to a byte budget past the frames
// that drew them. A mesh that a Prepared still pins never leaves.
class MeshCache {
 public:
  MeshCache(rhi::Device& dev, std::uint64_t budget, std::uint32_t slots) : dev_(dev), budget_(budget), slots_(slots) {}
  // Counts a frame: a mesh unused for more frames than there are slots may be evicted.
  void next_frame() { ++frame_; }
  // The mesh `hash` of draw `draw`, from the cache or verified and uploaded from `resources`. Throws
  // Refused (TIER1_RESOURCE_INVALID) for a mesh missing or malformed.
  std::shared_ptr<const Mesh> get(const ir::Hash& hash, const ResourceFn& resources, std::uint32_t draw);
  // Once the cache holds more than its budget, meshes that no Prepared pins and the last frames did
  // not use leave it.
  void evict();
  bool holds(const ir::Hash& h) const { return meshes_.count(h) != 0; }
  void clear() { meshes_.clear(); }

 private:
  rhi::Device& dev_;
  std::uint64_t budget_, bytes_ = 0, frame_ = 0;
  std::uint32_t slots_;
  std::map<ir::Hash, std::shared_ptr<Mesh>> meshes_;
};

// ---- a frame's draws ------------------------------------------------------------------------

// Where a draw's triangles are at one step: a vertex stream (position at 0, normal at 12, stride 24)
// and a uint32 index stream, each at an offset in its buffer.
struct DrawGeometry {
  rhi::Buffer* vertices = nullptr;
  std::uint64_t vertex_offset = 0;
  rhi::Buffer* indices = nullptr;
  std::uint64_t index_offset = 0;
  std::uint32_t index_count = 0;
};

}  // namespace palladion::render::tier1::detail

namespace palladion::render::tier1 {

struct Prepared {
  // Full first step. Later steps rewrite the same (union) rectangle including old footprints.
  struct Rect { uint32_t x, y, w, h; };
  Rect dirty{};
  bool reuse = false;
  Rect rect(uint32_t k) const {
    if(k && reuse)return dirty;
    return {0,0,steps[0].size[0],steps[0].size[1]};
  }
  std::uint32_t draw_count = 0, steps3d = 1;
  std::uint32_t lights = 0;                         // directional lights, the same at every step
  std::vector<detail::StepUniforms> steps;          // per 3D step, band fields filled at begin
  std::uint32_t record_count = 0;                   // records a step: the draws, a depth plane per card, a pixel map per glyph
  std::vector<detail::DrawRecord> records;          // step-major: steps3d x record_count
  std::vector<std::uint32_t> entities;              // the entity table: per mesh draw (slot = draw), then per card
                                                    // Draw2D (slot = the card record's meta[2] + position)
  std::vector<std::shared_ptr<const detail::Mesh>> meshes;  // the meshes drawn; pins them in the cache
  std::vector<detail::DrawGeometry> geometry;       // step-major: steps3d x draw_count
  std::vector<rhi::CullMode> cull;                  // step-major (a model's winding may change per step)
  std::vector<std::uint32_t> opaque, translucent;   // draw indices, in draw order
  std::vector<rhi::Buffer*> vertex_buffers, index_buffers;  // every buffer a draw reads, once (meshes, then the pre-pass's)
  std::size_t mesh_buffers = 0;                     // how many of each list are the meshes'

  // KernelGeometry draws (FD11): the pre-pass records their streams once per submission of the
  // frame (Tier1Pass::prepass), which points geometry[] of those draws at them.
  struct KernelDraw {
    std::uint32_t draw = 0;
    std::shared_ptr<expr::Surface> surface;  // this frame's own: one recording per submission
    expr::Grid grid;
    std::vector<float> leaves;               // KernelGeometry.params, copied: the snapshot is read during submit only
  };
  std::vector<KernelDraw> kernels;
  std::vector<expr::Outputs> outputs;        // per kernel draw: its last recording (holds its surface)

  // In-world cards (FD10): draws after the meshes (draw index draw_count - cards.size() + i), each
  // drawn as its glyphs' quads, six vertices a glyph from first_glyph. The Slug data of every path
  // the frame draws is placed once in `curves` and `words`.
  struct Card {
    std::uint32_t draw = 0, first_glyph = 0, glyphs = 0;
  };
  std::vector<Card> cards;
  std::vector<detail::CardGlyph> glyphs;
  std::vector<float> curves;
  std::vector<std::uint32_t> words;

  const detail::DrawGeometry& geom(std::uint32_t step, std::uint32_t draw) const { return geometry[std::size_t(step) * draw_count + draw]; }
  rhi::CullMode cull_of(std::uint32_t step, std::uint32_t draw) const { return cull[std::size_t(step) * draw_count + draw]; }
};

namespace detail {

// Records the draws `list` of step `step` into an open render pass, one instance each with
// firstInstance = the draw's index (the vertex shader reads its record by it). pipelines[c] is the
// pipeline for CullMode c; on a change of pipeline every group of `groups` is set again (setPipeline
// unbinds them, rhi.h).
void draw_list(rhi::RenderPass& pass, const Prepared& p, std::uint32_t step, std::span<const std::uint32_t> list,
               rhi::RenderPipeline* const pipelines[3], std::span<rhi::BindGroup* const> groups);


// ---- the node pool ------------------------------------------------------------------------------

inline constexpr std::uint64_t kNodeBytes = 32;  // an abuf_px_cs node (tier1_abuf.slang): 8 words
// The shaders index a node's words with 32 bits (tier1_abuf.slang, idx * 8; tile_mtl.mm, n * 5), so a
// pool of more words would hand two nodes one storage.
inline constexpr std::uint64_t kMostNodeWords = std::uint64_t(1) << 32;
// The most nodes of `node_bytes` a pool may hold within a storage binding of `limit` bytes: what the
// binding holds, at most kMostNodeWords words; for the tile pool (`tile`) a whole number per stripe (kTileStripes).
std::uint64_t most_nodes(std::uint64_t limit, std::uint64_t node_bytes, bool tile);


// ---- the tile variant (tile_mtl.mm; Metal only) ---------------------------------------------

inline constexpr std::uint32_t kTileStripes = 64;      // allocation stripes of its overflow pool
inline constexpr std::uint64_t kTileNodeBytes = 20;     // an overflow node: next, depth, key, colour rg, ba
inline constexpr std::uint64_t kTileStripeStride = 64;  // bytes between two stripes' counters

// What one band of one step of the tile pass reads and writes.
struct TileBindings {
  std::uint32_t light_form = kLightsDynamicForm;  // the shading's light form (kLightForms)
  rhi::BindGroup* scene = nullptr;  // group 0 of tier1_tile.slang: the step's (and band's) uniforms, the draws
  rhi::Buffer* uniforms = nullptr;  // the buffers behind `scene`, for the native declaration
  rhi::Buffer* draws = nullptr;
  rhi::Buffer* entities = nullptr;  // the entity table (tier1_scene.slang's entitySlot)
  rhi::BindGroup* card = nullptr;   // group 1 of tier1_tile.slang: the frame's cards (gCard), bound always
  rhi::Buffer* glyphs = nullptr;    // the buffers behind `card`
  rhi::Buffer* curves = nullptr;
  rhi::Buffer* words = nullptr;
  rhi::Buffer* stripes = nullptr;   // kTileStripes counters, kTileStripeStride apart: nodes issued, refusals (lo, hi)
  rhi::Buffer* nodes = nullptr;     // the overflow pool
  rhi::Buffer* counters = nullptr;  // [0] unresolved pixels, [1] most layers at a sample, [2] a list cut
  rhi::Buffer* store = nullptr;     // Y10's unresolved-sample store
  const Resolved3D* y10 = nullptr;  // ow, s, edge and entity are written for the band's rows
  rhi::Texture* depth = nullptr;    // Depth32Float, single-sample: sample 0 of the pass's depth (all rows)
  std::uint32_t y0 = 0, y1 = 0;     // the band's rows
};

class TilePass {
 public:
  virtual ~TilePass() = default;
  // Records one band of step `step` as one native pass; a frame with cards needs make_cards first.
  virtual void record(rhi::CommandEncoder&, const Prepared&, std::uint32_t step, const TileBindings&) = 0;
  // Makes the card pipeline if it is not made; true when this call made it. Throws std::runtime_error
  // when the device refuses it.
  virtual bool make_cards() = 0;
};
// The tile pass for a device with Metal 4 tile memory, else null. Throws std::runtime_error when the
// device refuses its pipelines.
std::unique_ptr<TilePass> make_tile_pass(rhi::Device&, std::uint32_t width, std::uint32_t height);

}  // namespace detail

}  // namespace palladion::render::tier1
