// engine.view3d's CPU output. No recording, mesh lookup or device lifetime is involved.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "palladion/render/view3d/resources.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

inline constexpr std::uint32_t kMaxLights = 8;
inline constexpr std::uint32_t kFlagTranslucent = 1, kFlagDisplay = 2;

// Shader records. The band and pool fields not known until recording are zero.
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
static_assert(sizeof(StepUniforms) == 352);

struct DrawRecord {
  float mvp[16];
  float model[16];
  float normal[12];
  float base[4];
  float emission[4];
  float params[4];
  std::uint32_t meta[4];  // flags, mirrored, first entity slot, depth plane record (cards)
};
static_assert(sizeof(DrawRecord) == 240);

struct CardGlyph {
  // The quad: path coordinates and their transform to the plane, or for a small display mark
  // plane coordinates and the identity. Pixels map to the path through loc[3]'s record alone.
  float xf[4];    // a, b, c, d
  float xfe[4];   // e, f, 0, 0
  float box[4];   // padded
  float band[4];  // index scale, offset, first y, band height
  float color[4];
  std::uint32_t loc[4];   // first curve, first word, band count, pixel map record
  std::uint32_t meta[4];  // card draw, original sub-element, even-odd, 0
};
static_assert(sizeof(CardGlyph) == 112);

struct PreparedView {
  std::uint32_t draw_count = 0, steps3d = 1, lights = 0;
  std::vector<StepUniforms> steps;
  // Per step: every mesh and card draw, every card's depth plane, then each visible glyph's map.
  std::uint32_t record_count = 0;
  std::vector<DrawRecord> records;

  // Geometry and entity indices never depend on sorting, batching or skipping empty outlines.
  std::vector<ir::Hash> meshes;                // one per mesh draw, including repeated hashes
  std::vector<std::uint32_t> opaque, translucent;  // original mesh draw indices
  std::vector<std::uint32_t> entities;         // mesh draws, then one slot per card Draw2
  std::vector<std::uint8_t> double_sided;      // per draw, always true for cards
  bool mirrored(std::uint32_t step, std::uint32_t draw) const {
    return records[std::size_t(step) * record_count + draw].meta[1] != 0;
  }

  struct Card {
    std::uint32_t draw, first_glyph, glyphs;
  };
  std::vector<Card> cards;  // drawable cards only; draw = meshes.size() + original card ordinal
  std::vector<CardGlyph> glyphs;
  std::vector<float> curves;
  std::vector<std::uint32_t> words;
};

// A validated N1 description and its preset. Resources are read only for card paths.
// Throws std::invalid_argument on unsupported geometry (including kernels), a bad path,
// or a view exceeding the shader's limits.
PreparedView prepare_view(const scene::FrameDescription&, const schema::PresetSettingsT&, const ResourceFn&);

// Optional, per preparation worker. Remembers decoded outlines by content hash across calls.
// A PreparedView owns its data independently of the cache, description and resource bytes.
class ShapeCache {
 public:
  explicit ShapeCache(std::uint64_t keep_frames = 2);
  ~ShapeCache();

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
  friend PreparedView prepare_view(const scene::FrameDescription&, const schema::PresetSettingsT&, const ResourceFn&, ShapeCache&);
};

PreparedView prepare_view(const scene::FrameDescription&, const schema::PresetSettingsT&, const ResourceFn&, ShapeCache&);

}  // namespace palladion::render::view3d
